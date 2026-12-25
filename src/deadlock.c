/*
 * deadlock.c - Kilitlenme tespit modülünün gerçekleştirimi.
 *
 * Tespit iş parçacığı her CHECK_INTERVAL_MS milisaniyede şunları yapar:
 *
 *   1. Eleme: Beklemeyen iş parçacıkları ilerleyebilir. Bekleyen biri,
 *      beklediği şeyi ilerleyebilen biri sağlayabiliyorsa o da ilerleyebilir.
 *      Bu kural değişiklik kalmayana kadar uygulanır; geriye kalanlar
 *      kilitlenmiştir.
 *   2. Döngü: Kilitlenen her iş parçacığı yine kilitlenmiş birini bekler
 *      (bekleme grafiği, wait-for graph). Oklar izlenince döngü bulunur.
 *   3. Kurtarma: Döngüden bir kurban seçilir. Kurban elindeki öğeden
 *      vazgeçip tuttuğu kilidi bırakır ve diğerleri ilerler.
 */
#include "deadlock.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "common/utils.h"
#include "config.h"

#define CHECK_INTERVAL_MS 100
#define MAX_ON_SCREEN     3 /* Ekranda en çok bu kadar rapor; loga hepsi yazılır */

/* Tüm durum bilgisini korur. Tampon kilidi tutulurken alınabilir, ama bu kilit
 * tutulurken başka kilit ALINMAZ. Kilitler hep aynı sırada alındığı için
 * tespit modülünün kendisi kilitlenmeye yol açamaz. */
static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t stop_signal = PTHREAD_COND_INITIALIZER;

static pthread_t detector;
static const Buffer *buffers;
static int buffer_count;
static Worker *workers;
static int worker_count;

static bool stopping = false;
static int deadlock_count = 0;

static void lock_state(void)
{
    check_rc(pthread_mutex_lock(&state_lock), "durum kilidi alma");
}

static void unlock_state(void)
{
    check_rc(pthread_mutex_unlock(&state_lock), "durum kilidi bırakma");
}

/* ---- Durum bildirimleri ------------------------------------------------- */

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

/* Beklemeyi bitirir ve geçen süreyi türüne göre toplama ekler. w beklemiyorsa
 * bir şey yapmaz. state_lock tutulurken çağrılır. */
static void end_wait(Worker *w)
{
    if (w->state == RUNNING)
        return;

    double waited = elapsed_ms() - w->wait_start;
    if (w->state == WAIT_LOCK)
        w->lock_wait_ms += waited;
    else
        w->buffer_wait_ms += waited;
    w->wait_count++;
    w->state = RUNNING;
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

/* Kilitlenmiş i. iş parçacığının beklediği, yine kilitlenmiş iş parçacığı. */
static int waits_for(int i, const bool *can_run)
{
    const Worker *w = &workers[i];
    int next = stuck_holder(w, can_run);

    /* Kilit engel değilse yardım edebilecek herkes kilitlenmiştir; ilki alınır. */
    for (int j = 0; next == NONE && j < worker_count; j++)
        if (can_help(&workers[j], w))
            next = j;
    return next;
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

/* ---- 3. Kurtarma -------------------------------------------------------- */

/* Döngüdeki uygun adaylardan en az feda edilmiş olanı seçer; böylece hep aynı
 * iş parçacığı kurban olmaz (starvation). Uygun aday yoksa NULL döner. */
static Worker *choose_victim(const int *cycle, int length, const bool *can_run)
{
    Worker *victim = NULL;

    for (int i = 0; i < length; i++) {
        Worker *w = &workers[cycle[i]];

        if (w->state == WAIT_ITEM)
            continue; /* Elinde öğe yok; vazgeçmesi kimseye yaramaz */
        if (w->state == WAIT_SPACE && stuck_holder(w, can_run) != NONE)
            continue; /* Kilidi geri almadan uyanamaz, yani vazgeçemez */
        if (victim == NULL || w->sacrificed < victim->sacrificed)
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
    bool found = false;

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

    fprintf(out, "  Bloke olan diğer iş parçacıkları:");
    for (int i = 0; i < worker_count; i++) {
        if (can_run[i] || in_cycle[i])
            continue;
        fprintf(out, " %s", workers[i].id);
        found = true;
    }
    fprintf(out, "%s\n", found ? "" : " yok");

    fprintf(out, "  Kaynak çekişmesi:\n");
    for (int i = 0; i < buffer_count; i++)
        write_contention(out, &buffers[i]);

    if (victim != NULL)
        fprintf(out, "  Kurtarma: %s elindeki öğeden vazgeçecek\n",
                victim->id);
    else
        fprintf(out, "  Kurtarma yok: bu döngüye öğe getiren üretici yok\n");
    if (deadlock_count == MAX_ON_SCREEN)
        fprintf(out, "(Sonraki kilitlenmeler yalnızca loga yazılacak)\n");
}

/* ---- Tespit iş parçacığı ------------------------------------------------ */

/* Kilitlenme varsa raporunu (free edilmelidir) döndürür ve kurbanı seçer;
 * yoksa NULL döner. */
static char *check_deadlock(Worker **victim)
{
    static bool permanent_reported = false;
    bool can_run[MAX_WORKERS];
    int cycle[MAX_WORKERS];
    int length = 0;

    *victim = NULL;
    if (!find_deadlocked(can_run))
        return NULL;

    /* Kurbanı olan ilk döngüyü ara. */
    for (int i = 0; i < worker_count && *victim == NULL; i++) {
        if (can_run[i])
            continue;
        length = find_cycle(i, can_run, cycle);
        *victim = choose_victim(cycle, length, can_run);
    }

    /* Çözülemeyen döngü program sonuna kadar sürer; bir kez bildirilir. */
    if (*victim == NULL) {
        if (permanent_reported)
            return NULL;
        permanent_reported = true;
    }

    char *text = NULL;
    size_t size = 0;
    FILE *out = open_memstream(&text, &size); /* Belleğe yazan bir dosya */
    if (out == NULL)
        check_rc(errno, "rapor oluşturma");

    deadlock_count++;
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

        if (victim != NULL) {
            victim->must_give_up = true;
            victim->sacrificed++;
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
        struct timespec limit = time_after_ms(CHECK_INTERVAL_MS);
        int rc = pthread_cond_timedwait(&stop_signal, &state_lock, &limit);
        if (rc != ETIMEDOUT)
            check_rc(rc, "denetim beklemesi");
        resolve_deadlocks();
    }
    unlock_state();
    return NULL;
}

void detector_start(const Buffer *all_buffers, int all_buffer_count,
                    Worker *all_workers, int all_worker_count)
{
    lock_state();
    buffers = all_buffers;
    buffer_count = all_buffer_count;
    workers = all_workers;
    worker_count = all_worker_count;
    unlock_state();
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
}

int detector_count(void)
{
    return deadlock_count;
}
