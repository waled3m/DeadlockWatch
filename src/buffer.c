/*
 * buffer.c - Sınırlı tamponun gerçekleştirimi.
 */
#include "buffer.h"

#include <stdlib.h>

#include "common/utils.h"

/* ---- Kilit yardımcıları ------------------------------------------------ */

static void lock_buffer(Buffer *b, const char *who)
{
    check_rc(pthread_mutex_lock(&b->lock), "tampon kilidi alma");
    log_event(who, "%s kilidini aldı", b->name);
}

static void unlock_buffer(Buffer *b, const char *who)
{
    /* Log, kilit bırakılmadan önce yazılır. Sonra yazılsaydı başka bir iş
     * parçacığının "aldı" satırı araya girip sırayı yanlış gösterebilirdi. */
    log_event(who, "%s kilidini bıraktı", b->name);
    check_rc(pthread_mutex_unlock(&b->lock), "tampon kilidi bırakma");
}

/* Koşul değişkeninde bekler. pthread_cond_wait() kilidi bırakıp uyur,
 * uyanınca kilidi yeniden almış olarak döner. */
static void wait_on(Buffer *b, pthread_cond_t *cond, const char *who,
                    const char *reason)
{
    log_event(who, "%s %s, bekliyor (kilidi bıraktı)", b->name, reason);
    check_rc(pthread_cond_wait(cond, &b->lock), "koşul bekleme");
    log_event(who, "uyandı, %s kilidini yeniden aldı", b->name);
}

/* ---- Kurulum ve temizlik ----------------------------------------------- */

bool buffer_init(Buffer *b, const char *name, int capacity)
{
    if (capacity <= 0)
        return false;

    b->items = malloc((size_t)capacity * sizeof *b->items);
    if (b->items == NULL)
        return false;

    b->name = name;
    b->capacity = capacity;
    b->count = b->head = b->tail = 0;
    b->closed = false;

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

/* ---- Ekleme ve çıkarma ------------------------------------------------- */

bool buffer_put(Buffer *b, int item, const char *who)
{
    lock_buffer(b, who);

    /* "if" değil "while": uyandıktan sonra koşul yeniden denetlenmelidir.
     * Başka bir üretici açılan yeri bizden önce doldurmuş olabilir. */
    while (buffer_is_full(b) && !b->closed)
        wait_on(b, &b->not_full, who, "dolu");

    if (b->closed) {
        unlock_buffer(b, who);
        return false;
    }

    /* Kritik bölge: aynı anda yalnızca bir iş parçacığı burada olabilir. */
    b->items[b->tail] = item;
    b->tail = (b->tail + 1) % b->capacity;
    b->count++;
    log_event(who, "%d üretti -> %s [%d/%d]", item, b->name, b->count,
              b->capacity);

    /* Bir öğe eklendi: bekleyen bir tüketiciyi uyandır. */
    check_rc(pthread_cond_signal(&b->not_empty), "tüketici uyandırma");
    unlock_buffer(b, who);
    return true;
}

bool buffer_get(Buffer *b, int *item, const char *who)
{
    lock_buffer(b, who);

    while (buffer_is_empty(b) && !b->closed)
        wait_on(b, &b->not_empty, who, "boş");

    /* Süre dolduysa içeride öğe olsa bile durulur; kalanlar sonuçta
     * buffer_remaining() ile sayılır. */
    if (b->closed) {
        unlock_buffer(b, who);
        return false;
    }

    /* Kritik bölge */
    *item = b->items[b->head];
    b->head = (b->head + 1) % b->capacity;
    b->count--;
    log_event(who, "%d tüketti <- %s [%d/%d]", *item, b->name, b->count,
              b->capacity);

    /* Bir yer açıldı: bekleyen bir üreticiyi uyandır. */
    check_rc(pthread_cond_signal(&b->not_full), "üretici uyandırma");
    unlock_buffer(b, who);
    return true;
}

void buffer_close(Buffer *b)
{
    check_rc(pthread_mutex_lock(&b->lock), "tampon kilidi alma");
    b->closed = true;
    /* signal tek kişiyi, broadcast bekleyen herkesi uyandırır. */
    check_rc(pthread_cond_broadcast(&b->not_full), "üreticileri uyandırma");
    check_rc(pthread_cond_broadcast(&b->not_empty), "tüketicileri uyandırma");
    check_rc(pthread_mutex_unlock(&b->lock), "tampon kilidi bırakma");
}

/* ---- Durum denetimi ---------------------------------------------------- */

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
