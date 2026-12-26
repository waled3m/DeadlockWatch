/*
 * buffer.c - Sınırlı tamponun gerçekleştirimi.
 *
 * Her kilit ve bekleme olayı track_...() fonksiyonlarıyla kilitlenme tespit
 * modülüne (deadlock.c) bildirilir.
 */
#include "buffer.h"

#include <errno.h>
#include <stdlib.h>

#include "common/utils.h"
#include "deadlock.h"
#include "worker.h"

/* Bekleyen bir iş parçacığı, süre dolduğunda ya da kurban seçildiğinde
 * beklemeyi bırakabilmelidir:
 *
 * - Kilit bekleyen uyandırılamaz. Bu yüzden kilidi kısa dilimlerle bekler ve
 *   her dilimin sonunda bırakması gerekip gerekmediğine bakar.
 * - Yer ya da öğe bekleyeni buffer_wake_all() uyandırır. Uzun sınır yalnızca
 *   bu haberin kaçtığı ender durum içindir. Kısa olsaydı, her dilimden sonra
 *   sıranın sonuna geçilir ve öğeler tüketicilere adaletsiz dağılırdı. */
#define LOCK_SLICE_MS 20
#define WAIT_LIMIT_MS 1000

/* ---- Kilit ve bekleme --------------------------------------------------- */

/* Tampon kilidini alır. Vazgeçmesi gerekirse kilidi almadan false döner. */
static bool lock_buffer(Buffer *b, Worker *self)
{
    /* Önce beklemeden dene. Kilit başkasındaysa (EBUSY) kaynak çekişmesi
     * vardır ve beklemek gerekir. */
    int rc = pthread_mutex_trylock(&b->lock);
    bool contended = rc == EBUSY;

    if (contended) {
        log_event(self->id, "%s kilidini bekliyor", b->name);
        track_wait(self, WAIT_LOCK, b);
        do {
            if (track_must_quit(self)) {
                track_gave_up(self);
                return false;
            }
        } while (!mutex_lock_ms(&b->lock, LOCK_SLICE_MS));
    } else {
        check_rc(rc, "tampon kilidi alma");
    }

    track_acquired(self, b);
    log_event(self->id, "%s kilidini aldı", b->name);
    b->lock_count++;
    if (contended)
        b->contended_count++;
    return true;
}

void buffer_unlock(Buffer *b, Worker *self)
{
    /* Log, kilit bırakılmadan önce yazılır. Sonra yazılsaydı başka bir iş
     * parçacığının "aldı" satırı araya girip sırayı yanlış gösterebilirdi. */
    log_event(self->id, "%s kilidini bıraktı", b->name);
    track_released(b);
    check_rc(pthread_mutex_unlock(&b->lock), "tampon kilidi bırakma");
}

/* reason: WAIT_SPACE (yer bekleniyor) ya da WAIT_ITEM (öğe bekleniyor) */
static bool must_wait(const Buffer *b, WaitState reason)
{
    return reason == WAIT_SPACE ? buffer_is_full(b) : buffer_is_empty(b);
}

/* Yer açılana ya da öğe gelene kadar bekler. Kilit tutulurken çağrılır ve
 * kilit tutulurken döner. Vazgeçmesi gerekirse false döner. */
static bool wait_for(Buffer *b, WaitState reason, Worker *self)
{
    pthread_cond_t *cond = reason == WAIT_SPACE ? &b->not_full : &b->not_empty;

    if (must_wait(b, reason)) {
        log_event(self->id, "%s %s, bekliyor (kilidi bıraktı)", b->name,
                  reason == WAIT_SPACE ? "dolu" : "boş");
        track_wait(self, reason, b);

        /* "if" değil "while": uyandıktan sonra koşul yeniden denetlenmelidir.
         * Açılan yeri ya da gelen öğeyi başkası bizden önce almış olabilir. */
        while (must_wait(b, reason) && !track_must_quit(self)) {
            /* Kilidi bırakıp uyur, kilidi yeniden almış olarak döner. */
            cond_wait_ms(cond, &b->lock, WAIT_LIMIT_MS);
        }

        track_acquired(self, b);
        log_event(self->id, "uyandı, %s kilidini yeniden aldı", b->name);
    }

    if (track_must_quit(self)) {
        track_gave_up(self);
        /* Bizi uyandıran "yer açıldı" ya da "veri geldi" haberi olabilir. Onu
         * kullanmadığımız için bekleyen bir başkasına aktarırız. */
        check_rc(pthread_cond_signal(cond), "haberi aktarma");
        return false;
    }
    return true;
}

void buffer_wake_all(Buffer *b)
{
    /* Haber kilit tutulurken verilir; yoksa koşuluna bakmış ama henüz uyumamış
     * biri onu kaçırabilirdi. Kilit en fazla kısa bir süre beklenir: onu tutan
     * iş parçacığı kilitlenmişse uyandıran da onunla birlikte takılırdı. */
    bool locked = mutex_lock_ms(&b->lock, LOCK_SLICE_MS);

    check_rc(pthread_cond_broadcast(&b->not_full), "herkesi uyandırma");
    check_rc(pthread_cond_broadcast(&b->not_empty), "herkesi uyandırma");
    if (locked)
        check_rc(pthread_mutex_unlock(&b->lock), "uyandırma kilidi bırakma");
}

/* ---- Kurulum ve temizlik ------------------------------------------------ */

bool buffer_init(Buffer *b, const char *name, int capacity)
{
    if (capacity <= 0)
        return false;

    *b = (Buffer){ .name = name, .capacity = capacity }; /* Gerisi sıfırlanır */
    b->items = malloc((size_t)capacity * sizeof *b->items);
    if (b->items == NULL)
        return false;

    check_rc(pthread_mutex_init(&b->lock, NULL), "mutex oluşturma");
    cond_init(&b->not_full);
    cond_init(&b->not_empty);
    return true;
}

void buffer_destroy(Buffer *b)
{
    check_rc(pthread_cond_destroy(&b->not_empty), "koşul silme");
    check_rc(pthread_cond_destroy(&b->not_full), "koşul silme");
    check_rc(pthread_mutex_destroy(&b->lock), "mutex silme");
    free(b->items);
    b->items = NULL;
}

/* ---- Ekleme ve çıkarma -------------------------------------------------- */

/* Kritik bölge: aynı anda yalnızca bir iş parçacığı burada olabilir. Kilit
 * tutulurken ve tampon dolu değilken çağrılır. */
static void insert_item(Buffer *b, int item, const Worker *self)
{
    b->items[b->tail] = item;
    b->tail = (b->tail + 1) % b->capacity;
    track_count(b, +1);
    log_event(self->id, "%d üretti -> %s [%d/%d]", item, b->name, b->count,
              b->capacity);

    /* Bir öğe eklendi: bekleyen bir tüketiciyi uyandır. */
    check_rc(pthread_cond_signal(&b->not_empty), "tüketici uyandırma");
}

/* Kritik bölge. Kilit tutulurken ve tampon boş değilken çağrılır. */
static int remove_item(Buffer *b, const Worker *self)
{
    int item = b->items[b->head];
    b->head = (b->head + 1) % b->capacity;
    track_count(b, -1);
    log_event(self->id, "%d tüketti <- %s [%d/%d]", item, b->name, b->count,
              b->capacity);

    /* Bir yer açıldı: bekleyen bir üreticiyi uyandır. */
    check_rc(pthread_cond_signal(&b->not_full), "üretici uyandırma");
    return item;
}

bool buffer_put_held(Buffer *b, int item, Worker *self)
{
    bool ready = wait_for(b, WAIT_SPACE, self);
    if (ready)
        insert_item(b, item, self);
    buffer_unlock(b, self);
    return ready;
}

bool buffer_put(Buffer *b, int item, Worker *self)
{
    return lock_buffer(b, self) && buffer_put_held(b, item, self);
}

bool buffer_get_and_hold(Buffer *b, int *item, Worker *self)
{
    if (!lock_buffer(b, self))
        return false;
    if (!wait_for(b, WAIT_ITEM, self)) {
        buffer_unlock(b, self);
        return false;
    }
    *item = remove_item(b, self);
    return true;
}

bool buffer_get(Buffer *b, int *item, Worker *self)
{
    if (!buffer_get_and_hold(b, item, self))
        return false;
    buffer_unlock(b, self);
    return true;
}

bool buffer_get_in_order(Buffer *from, Buffer *to, int *item, Worker *self)
{
    /* Ortak sıra: yapılandırmada önce tanımlanan tampon önce kilitlenir.
     * (Tamponlar tek bir dizide durduğu için adresleri karşılaştırılabilir.) */
    Buffer *first = from < to ? from : to;
    Buffer *second = from < to ? to : from;

    while (!track_must_quit(self)) {
        if (!lock_buffer(first, self))
            continue; /* Süre doldu; döngü koşulu da bunu görür */
        if (!lock_buffer(second, self)) {
            buffer_unlock(first, self);
            continue;
        }
        if (!buffer_is_empty(from)) {
            *item = remove_item(from, self);
            return true;
        }

        /* Öğe yok. Çıktı kilidi tutularak beklenmez: öğeyi getirecek olan,
         * bu kilide ihtiyaç duyabilir. Öğe gelince baştan başlanır. */
        buffer_unlock(to, self);
        wait_for(from, WAIT_ITEM, self);
        buffer_unlock(from, self);
    }
    return false;
}

/* ---- Durum denetimi ----------------------------------------------------- */

bool buffer_is_full(const Buffer *b)
{
    return b->count == b->capacity;
}

bool buffer_is_empty(const Buffer *b)
{
    return b->count == 0;
}

void buffer_remaining(const Buffer *b, long *count, long long *sum)
{
    *count = b->count;
    *sum = 0;
    for (int i = 0; i < b->count; i++)
        *sum += b->items[(b->head + i) % b->capacity];
}
