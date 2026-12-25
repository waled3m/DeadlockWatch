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

/* Beklemeler en fazla bu uzunlukta dilimlere bölünür. İş parçacığı her
 * dilimin sonunda sürenin dolup dolmadığına ve kurban seçilip seçilmediğine
 * bakar; pthread_mutex_lock() ile bekleseydi bunu yapamazdı. */
#define WAIT_SLICE_MS 20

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
            struct timespec limit = time_after_ms(WAIT_SLICE_MS);
            rc = pthread_mutex_timedlock(&b->lock, &limit);
        } while (rc == ETIMEDOUT);
    }
    check_rc(rc, "tampon kilidi alma");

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
            struct timespec limit = time_after_ms(WAIT_SLICE_MS);
            int rc = pthread_cond_timedwait(cond, &b->lock, &limit);
            if (rc != ETIMEDOUT)
                check_rc(rc, "koşul bekleme");
        }

        track_acquired(self, b);
        log_event(self->id, "uyandı, %s kilidini yeniden aldı", b->name);
    }

    if (track_must_quit(self)) {
        track_gave_up(self);
        return false;
    }
    return true;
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
    check_rc(pthread_cond_init(&b->not_full, NULL), "koşul oluşturma");
    check_rc(pthread_cond_init(&b->not_empty, NULL), "koşul oluşturma");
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

bool buffer_put(Buffer *b, int item, Worker *self)
{
    if (!lock_buffer(b, self))
        return false;
    if (!wait_for(b, WAIT_SPACE, self)) {
        buffer_unlock(b, self);
        return false;
    }

    /* Kritik bölge: aynı anda yalnızca bir iş parçacığı burada olabilir. */
    b->items[b->tail] = item;
    b->tail = (b->tail + 1) % b->capacity;
    track_count(b, +1);
    log_event(self->id, "%d üretti -> %s [%d/%d]", item, b->name, b->count,
              b->capacity);

    /* Bir öğe eklendi: bekleyen bir tüketiciyi uyandır. */
    check_rc(pthread_cond_signal(&b->not_empty), "tüketici uyandırma");
    buffer_unlock(b, self);
    return true;
}

bool buffer_get_and_hold(Buffer *b, int *item, Worker *self)
{
    if (!lock_buffer(b, self))
        return false;
    if (!wait_for(b, WAIT_ITEM, self)) {
        buffer_unlock(b, self);
        return false;
    }

    /* Kritik bölge */
    *item = b->items[b->head];
    b->head = (b->head + 1) % b->capacity;
    track_count(b, -1);
    log_event(self->id, "%d tüketti <- %s [%d/%d]", *item, b->name, b->count,
              b->capacity);

    /* Bir yer açıldı: bekleyen bir üreticiyi uyandır. */
    check_rc(pthread_cond_signal(&b->not_full), "üretici uyandırma");
    return true;
}

bool buffer_get(Buffer *b, int *item, Worker *self)
{
    if (!buffer_get_and_hold(b, item, self))
        return false;
    buffer_unlock(b, self);
    return true;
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
