/*
 * deadlock.c - Kilitlenme tespit modülünün gerçekleştirimi.
 *
 * Tespit iş parçacığı düzenli aralıklarla (varsayılan 100 ms) şunları yapar:
 *
 *   1. Eleme: Beklemeyen iş parçacıkları ilerleyebilir. Bekleyen biri,
 *      beklediği şeyi ilerleyebilen biri sağlayabiliyorsa o da ilerleyebilir.
 *      Bu kural değişiklik kalmayana kadar uygulanır; geriye kalanlar
 *      kilitlenmiştir.
 *   2. Döngü: Kilitlenen her iş parçacığı yine kilitlenmiş birini bekler
 *      (bekleme grafiği, wait-for graph). Oklar izlenince döngü bulunur.
 *   3. Kurtarma: Döngüden bir kurban seçilir. Kurban kilit tutuyorsa onu
 *      bırakır, öğesi elinde kalır (resource preemption). Döngüde kilit tutan
 *      yoksa tamponların hepsi doludur; kurban yer açmak için öğesinden
 *      vazgeçer.
 */
#include "deadlock.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "common/utils.h"
#include "config.h"

#define MAX_ON_SCREEN 3 /* Ekranda en çok bu kadar rapor; loga hepsi yazılır */

/* Tüm durum bilgisini korur. Tampon kilidi tutulurken alınabilir, ama bu kilit
 * tutulurken başka kilit ALINMAZ. Kilitler hep aynı sırada alındığı için
 * tespit modülünün kendisi kilitlenmeye yol açamaz. */
static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t stop_signal;

static pthread_t detector;
static Buffer *buffers;
static int buffer_count;
static Worker *workers;
static int worker_count;
static long check_interval_ms;
static bool recovery_on;

static bool stopping = false;
static int deadlock_count = 0;
static double total_delay_ms = 0.0; /* Oluşmadan fark edilmeye geçen süreler */

static void lock_state(void)
{
    check_rc(pthread_mutex_lock(&state_lock), "durum kilidi alma");
}

static void unlock_state(void)
{
    check_rc(pthread_mutex_unlock(&state_lock), "durum kilidi bırakma");
}

/* ---- Durum bildirimleri ------------------------------------------------- */

/* w'nin süren bir beklemesi varsa bitirir ve süresini toplamlara ekler. */
static void end_wait(Worker *w)
{
    if (w->state == RUNNING)
        return;

    double ms = elapsed_ms() - w->wait_start;
    w->waits[w->state].count++;
    w->waits[w->state].total_ms += ms;
    if (ms > w->longest_wait_ms)
        w->longest_wait_ms = ms;
    w->state = RUNNING;
}

void track_wait(Worker *w, WaitState reason, Buffer *b)
{
    lock_state();
    w->state = reason;
    w->waiting_on = b;
    w->wait_start = elapsed_ms();
    if (reason != WAIT_LOCK)
        b->holder = NULL; /* Koşul beklenirken kilit bırakılır */
    unlock_state();
}

void track_acquired(Worker *w, Buffer *b)
{
    lock_state();
    end_wait(w);
    b->holder = w;
    unlock_state();
}

void track_released(Buffer *b)
{
    lock_state();
    b->holder = NULL;
    unlock_state();
}

void track_count(Buffer *b, int change)
{
    lock_state();
    double now = elapsed_ms();
    b->level_sum += b->count * (now - b->level_since);
    b->level_since = now;
    b->count += change;
    unlock_state();
}

bool track_must_quit(const Worker *w)
{
    lock_state();
    bool quit = stopping || w->must_give_up;
    unlock_state();
    return quit;
}

void track_gave_up(Worker *w)
{
    lock_state();
    end_wait(w);
    w->must_give_up = false;
    unlock_state();
}

/* ---- 1. Eleme ----------------------------------------------------------- */
/* Buradan sonraki fonksiyonlar state_lock tutulurken çağrılır.
 * can_run[i]: i. iş parçacığı er geç ilerleyebilir. */

/* helper, w'nin beklediği olayı gerçekleştirebilir mi? Dolu tamponda yeri
 * oradan okuyanlar açar; boş tampona öğeyi oraya yazanlar getirir. */
static bool can_help(const Worker *helper, const Worker *w)
{
    return w->state == WAIT_SPACE ? helper->input == w->waiting_on
                                  : helper->output == w->waiting_on;
}

/* w'nin ihtiyaç duyduğu kilidi tutan, kendisi de ilerleyemeyen iş parçacığının
 * sırası; yoksa NONE. Yer ya da öğe bekleyen biri de uyanınca tampon kilidini
 * yeniden almak zorunda olduğu için bu denetim her bekleme türünde geçerlidir. */
static int stuck_holder(const Worker *w, const bool *can_run)
{
    const Worker *holder = w->waiting_on->holder;

    if (holder == NULL || can_run[holder - workers])
        return NONE;
    return (int)(holder - workers);
}

static bool can_be_released(const Worker *w, const bool *can_run)
{
    if (stuck_holder(w, can_run) != NONE)
        return false;
    if (w->state == WAIT_LOCK)
        return true; /* Kilit boşta ya da sahibi onu bırakabilecek durumda */

    bool still_blocked = w->state == WAIT_SPACE
                             ? buffer_is_full(w->waiting_on)
                             : buffer_is_empty(w->waiting_on);
    if (!still_blocked)
        return true; /* Beklediği oldu, birazdan uyanacak */

    bool has_helper = false;
    for (int i = 0; i < worker_count; i++) {
        if (!can_help(&workers[i], w))
            continue;
        if (can_run[i])
            return true;
        has_helper = true;
    }

    /* Yardım edebilecek hiç kimse tanımlanmamışsa (örneğin tüketicisi olmayan
     * bir tampon) ortada döngüsel bekleme yoktur; kilitlenme sayılmaz. */
    return !has_helper;
}

/* can_run dizisini doldurur. Kilitlenen varsa true döner. */
static bool find_deadlocked(bool *can_run)
{
    /* Kurban seçilmiş ama henüz tepki vermemiş olan da ilerleyecektir. */
    for (int i = 0; i < worker_count; i++)
        can_run[i] = workers[i].state == RUNNING || workers[i].must_give_up;

    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = 0; i < worker_count; i++)
            if (!can_run[i] && can_be_released(&workers[i], can_run))
                can_run[i] = changed = true;
    }

    for (int i = 0; i < worker_count; i++)
        if (!can_run[i])
            return true;
    return false;
}

/* ---- 2. Döngü ----------------------------------------------------------- */

/* Kilitlenmiş i. iş parçacığı j'yi mi bekliyor? Engel bir kilitse yalnızca onu
 * tutanı, değilse kendisine yardım edebilecek herkesi bekler. */
static bool depends_on(int i, int j, const bool *can_run)
{
    int holder = stuck_holder(&workers[i], can_run);

    if (holder != NONE)
        return j == holder;
    return can_help(&workers[j], &workers[i]);
}

/* Kilitlenmiş i. iş parçacığının beklediklerinden ilki. */
static int waits_for(int i, const bool *can_run)
{
    for (int j = 0; j < worker_count; j++)
        if (depends_on(i, j, can_run))
            return j;
    return NONE; /* Buraya gelinmez: kilitlenmiş olan hep birini bekler */
}

/* start'tan başlayıp okları izler, bulduğu döngüyü cycle dizisine yazar ve
 * uzunluğunu döndürür. Her adım kilitlenmiş birine gittiği için yol hiç
 * bitmez: worker_count adım sonra kesinlikle döngünün içindeyizdir. */
static int find_cycle(int start, const bool *can_run, int *cycle)
{
    int current = start;
    for (int step = 0; step < worker_count; step++)
        current = waits_for(current, can_run);

    int length = 0;
    int first = current;
    do {
        cycle[length++] = current;
        current = waits_for(current, can_run);
    } while (current != first);
    return length;
}

static double later(double a, double b)
{
    return a > b ? a : b;
}

/* start'ı da içeren kilitlenme ne kadar süredir var? start'ın doğrudan ya da
 * dolaylı beklediği herkes toplanır. Biri çalışıyor olsaydı kilitlenme olmazdı;
 * yani kilitlenme, sonuncusu da beklemeye başlayınca (ya da beklenen son tampon
 * dolunca/boşalınca) oluşmuştur. */
static double deadlock_age_ms(int start, const bool *can_run)
{
    int involved[MAX_WORKERS] = { start };
    bool added[MAX_WORKERS] = { false };
    int count = 1;
    double formed_at = 0.0;

    added[start] = true;
    for (int i = 0; i < count; i++) { /* count, döngü sürerken büyüyebilir */
        const Worker *w = &workers[involved[i]];

        formed_at = later(formed_at, w->wait_start);
        formed_at = later(formed_at, w->waiting_on->level_since);
        for (int j = 0; j < worker_count; j++) {
            if (!added[j] && depends_on(involved[i], j, can_run)) {
                added[j] = true;
                involved[count++] = j;
            }
        }
    }
    return elapsed_ms() - formed_at;
}

/* ---- 3. Kurtarma -------------------------------------------------------- */

static bool holds_lock(const Worker *w)
{
    for (int i = 0; i < buffer_count; i++)
        if (buffers[i].holder == w)
            return true;
    return false;
}

/* a, kurban olmaya b'den daha mı uygun? Kilit tutan seçilirse öğe kaybolmaz.
 * Eşitlikte daha az seçilmiş olan alınır; yoksa hep aynı iş parçacığı kurban
 * olabilir ve hiç ilerleyemezdi (starvation). */
static bool better_victim(const Worker *a, const Worker *b)
{
    if (holds_lock(a) != holds_lock(b))
        return holds_lock(a);
    return a->victim_count < b->victim_count;
}

/* Döngüdeki en uygun kurbanı seçer. Uygun aday yoksa ya da kurtarma
 * kapalıysa NULL döner. */
static Worker *choose_victim(const int *cycle, int length, const bool *can_run)
{
    Worker *victim = NULL;

    if (!recovery_on)
        return NULL;
    for (int i = 0; i < length; i++) {
        Worker *w = &workers[cycle[i]];

        if (w->state == WAIT_ITEM)
            continue; /* Elinde öğe yok; vazgeçmesi kimseye yaramaz */
        if (w->state == WAIT_SPACE && stuck_holder(w, can_run) != NONE)
            continue; /* Kilidi geri almadan uyanamaz, yani vazgeçemez */
        if (victim == NULL || better_victim(w, victim))
            victim = w;
    }
    return victim;
}

/* ---- Rapor -------------------------------------------------------------- */

/* Örnek: "C1: A kilidini tutuyor, B kilidini bekliyor (75 ms)" */
static void write_wait(FILE *out, const Worker *w)
{
    static const char *const reasons[] = {
        [WAIT_LOCK] = "kilidini",
        [WAIT_SPACE] = "tamponunda yer açılmasını",
        [WAIT_ITEM] = "tamponuna öğe gelmesini",
    };

    fprintf(out, "    %s: ", w->id);
    for (int i = 0; i < buffer_count; i++)
        if (buffers[i].holder == w)
            fprintf(out, "%s kilidini tutuyor, ", buffers[i].name);
    fprintf(out, "%s %s bekliyor (%.0f ms)\n", w->waiting_on->name,
            reasons[w->state], elapsed_ms() - w->wait_start);
}

/* Örnek: "A [4/5] kilidi tutan: C1, bekleyenler: P1 P2 C3" */
static void write_contention(FILE *out, const Buffer *b)
{
    bool found = false;

    for (int i = 0; i < worker_count; i++) {
        const Worker *w = &workers[i];
        if (w->state == RUNNING || w->waiting_on != b)
            continue;
        if (!found)
            fprintf(out, "    %s [%d/%d] kilidi tutan: %s, bekleyenler:",
                    b->name, b->count, b->capacity,
                    b->holder != NULL ? b->holder->id : "yok");
        fprintf(out, " %s", w->id);
        found = true;
    }
    if (found)
        fputc('\n', out);
}

static void write_report(FILE *out, const int *cycle, int length,
                         const bool *can_run, const Worker *victim)
{
    bool in_cycle[MAX_WORKERS] = { false };
    const char *separator = "";

    fprintf(out, "\n*** KİLİTLENME %d (%.0f ms) ***\n", deadlock_count,
            elapsed_ms());

    fprintf(out, "  Döngüsel bekleme: ");
    for (int i = 0; i < length; i++) {
        in_cycle[cycle[i]] = true;
        fprintf(out, "%s -> ", workers[cycle[i]].id);
    }
    fprintf(out, "%s\n", workers[cycle[0]].id);
    for (int i = 0; i < length; i++)
        write_wait(out, &workers[cycle[i]]);

    /* Döngü ile birlikte bu oklar bekleme grafiğinin tamamını oluşturur. */
    fprintf(out, "  Bloke olan diğer iş parçacıkları ve bekledikleri:\n    ");
    for (int i = 0; i < worker_count; i++) {
        if (can_run[i] || in_cycle[i])
            continue;
        fprintf(out, "%s%s -> %s", separator, workers[i].id,
                workers[waits_for(i, can_run)].id);
        separator = ", ";
    }
    fprintf(out, "%s\n", *separator == '\0' ? "yok" : "");

    fprintf(out, "  Kaynak çekişmesi:\n");
    for (int i = 0; i < buffer_count; i++)
        write_contention(out, &buffers[i]);

    if (victim != NULL)
        fprintf(out, "  Kurtarma: %s %s\n", victim->id,
                holds_lock(victim) ? "tuttuğu kilidi bırakacak"
                                   : "elindeki öğeden vazgeçecek");
    else if (recovery_on)
        fprintf(out, "  Kurtarma yok: bu döngüye öğe getiren üretici yok\n");
    else
        fprintf(out, "  Kurtarma kapalı: kilitlenme olduğu gibi kalacak\n");
    if (deadlock_count == MAX_ON_SCREEN)
        fprintf(out, "(Sonraki kilitlenmeler yalnızca loga yazılacak)\n");
}

/* ---- Tespit iş parçacığı ------------------------------------------------ */

/* Çözülemeyen bir döngü program sonuna kadar sürer ve her denetimde yeniden
 * bulunur. Yalnızca ilkinde bildirilsin diye üyeleri burada işaretlenir. */
static bool permanent[MAX_WORKERS];

static bool is_permanent(const int *cycle, int length)
{
    for (int i = 0; i < length; i++)
        if (permanent[cycle[i]])
            return true;
    return false;
}

/* Bildirilecek döngüyü seçip uzunluğunu döndürür; öyle bir döngü yoksa 0
 * döner. Kurbanı olan önce gelir: o çözülünce diğerleri de açılabilir. */
static int choose_cycle(const bool *can_run, int *cycle, Worker **victim)
{
    int unsolved = NONE; /* Çözülemeyen yeni bir döngüye götüren biri */
    int length;

    for (int i = 0; i < worker_count; i++) {
        if (can_run[i])
            continue;
        length = find_cycle(i, can_run, cycle);
        *victim = choose_victim(cycle, length, can_run);
        if (*victim != NULL)
            return length;
        if (unsolved == NONE && !is_permanent(cycle, length))
            unsolved = i;
    }
    if (unsolved == NONE)
        return 0;

    length = find_cycle(unsolved, can_run, cycle);
    for (int i = 0; i < length; i++)
        permanent[cycle[i]] = true;
    return length;
}

/* Kilitlenme varsa raporunu (free edilmelidir) döndürür ve kurbanı seçer;
 * yoksa NULL döner. */
static char *check_deadlock(Worker **victim)
{
    bool can_run[MAX_WORKERS];
    int cycle[MAX_WORKERS];

    *victim = NULL;
    if (!find_deadlocked(can_run))
        return NULL;
    int length = choose_cycle(can_run, cycle, victim);
    if (length == 0)
        return NULL;

    char *text = NULL;
    size_t size = 0;
    FILE *out = open_memstream(&text, &size); /* Belleğe yazan bir dosya */
    if (out == NULL)
        check_rc(errno, "rapor oluşturma");

    deadlock_count++;
    total_delay_ms += deadlock_age_ms(cycle[0], can_run);
    write_report(out, cycle, length, can_run, *victim);
    if (fclose(out) != 0)
        check_rc(errno, "rapor oluşturma");
    return text;
}

/* Bulunan her kilitlenmeyi raporlar ve kurbanını uyarır. Aynı anda birden
 * fazla döngü olabilir: uyarılan kurban ilerleyebilir sayıldığı için sonraki
 * turda sıradaki döngü bulunur, hiçbiri kalmayınca durulur. */
static void resolve_deadlocks(void)
{
    Worker *victim;
    char *report;

    while (!stopping && (report = check_deadlock(&victim)) != NULL) {
        /* Log kilidi alınacağı için state_lock bırakılır. Kilitlenme
         * kendiliğinden çözülemediğinden arada kurbanın durumu değişmez. */
        unlock_state();
        log_text(report, deadlock_count <= MAX_ON_SCREEN);
        free(report);
        lock_state();

        if (victim == NULL)
            continue;
        victim->must_give_up = true;
        victim->victim_count++;

        /* Kilit bekleyen kurban uyarıyı kendisi görür, yer bekleyen ise uyur
         * ve uyandırılmalıdır. Kilit sırası (önce tampon, sonra state_lock)
         * bozulmasın diye state_lock bu sırada bırakılır. */
        if (victim->state == WAIT_SPACE) {
            Buffer *b = victim->waiting_on;
            unlock_state();
            buffer_wake_all(b);
            lock_state();
        }
    }
}

static void *detector_run(void *arg)
{
    (void)arg;

    lock_state();
    while (!stopping) {
        /* state_lock'u bırakıp uyur. sleep() yerine koşul değişkeni
         * kullanılır, çünkü detector_stop() uykuyu yarıda kesebilmelidir. */
        cond_wait_ms(&stop_signal, &state_lock, check_interval_ms);
        resolve_deadlocks();
    }
    unlock_state();
    return NULL;
}

void detector_start(Buffer *all_buffers, int all_buffer_count,
                    Worker *all_workers, int all_worker_count,
                    long interval_ms, bool recover)
{
    lock_state();
    buffers = all_buffers;
    buffer_count = all_buffer_count;
    workers = all_workers;
    worker_count = all_worker_count;
    check_interval_ms = interval_ms;
    recovery_on = recover;
    unlock_state();

    cond_init(&stop_signal);
    check_rc(pthread_create(&detector, NULL, detector_run, NULL),
             "tespit iş parçacığı oluşturma");
}

void detector_stop(void)
{
    lock_state();
    stopping = true;
    check_rc(pthread_cond_signal(&stop_signal), "tespiti durdurma");
    unlock_state();
    check_rc(pthread_join(detector, NULL), "tespit iş parçacığı bekleme");
    check_rc(pthread_cond_destroy(&stop_signal), "koşul silme");

    for (int i = 0; i < buffer_count; i++)
        buffer_wake_all(&buffers[i]);
}

int detector_count(void)
{
    return deadlock_count;
}

double detector_average_delay_ms(void)
{
    return deadlock_count > 0 ? total_delay_ms / deadlock_count : 0.0;
}
