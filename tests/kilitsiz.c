/*
 * kilitsiz.c - Tampon kilitlerini etkisizleştirir (make kilitsiz, make coffman).
 *
 * Kilitler olmasaydı ne olurdu? Bağlayıcı (-Wl,--wrap), programdaki bazı
 * çağrıları buradaki fonksiyonlara yönlendirir: kilit hiç alınmadan "aldın"
 * denir ve herkes kritik bölgeye aynı anda girebilir. src/ altındaki kaynak
 * kod değişmez.
 */
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>

#include "deadlock.h"

/* Bağlayıcının verdiği adlar: __real_... asıl pthread fonksiyonudur. */
int __real_pthread_mutex_unlock(pthread_mutex_t *mutex);
int __real_pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
                                  const struct timespec *limit);
int __wrap_pthread_mutex_trylock(pthread_mutex_t *mutex);
int __wrap_pthread_mutex_unlock(pthread_mutex_t *mutex);
int __wrap_pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
                                  const struct timespec *limit);
void __real_track_acquired(Worker *w, Buffer *b);
void __wrap_track_acquired(Worker *w, Buffer *b);

/* Bu iş parçacığının tuttuğunu sandığı ama almadığı kilitler. En çok iki tane
 * olabilir: girdi ve çıktı tamponunun kilitleri. */
static _Thread_local pthread_mutex_t *fake_locks[2];

/* mutex'in fake_locks içindeki yeri; orada yoksa NULL. NULL aranırsa boş bir
 * yer bulunur. */
static pthread_mutex_t **find_fake(const pthread_mutex_t *mutex)
{
    for (int i = 0; i < 2; i++)
        if (fake_locks[i] == mutex)
            return &fake_locks[i];
    return NULL;
}

int __wrap_pthread_mutex_trylock(pthread_mutex_t *mutex)
{
    pthread_mutex_t **empty = find_fake(NULL);

    if (empty == NULL)
        abort(); /* Olamaz: aynı anda en çok iki tampon kilidi istenir */
    *empty = mutex;
    return 0;
}

int __wrap_pthread_mutex_unlock(pthread_mutex_t *mutex)
{
    pthread_mutex_t **fake = find_fake(mutex);

    if (fake == NULL)
        return __real_pthread_mutex_unlock(mutex);
    *fake = NULL;
    return 0;
}

/* Alınmamış bir kilidin sahibi de yoktur. Tespit modülü birini sahip sanıp
 * olmayan bir kilitlenme bildirmesin. */
void __wrap_track_acquired(Worker *w, Buffer *b)
{
    __real_track_acquired(w, b);
    track_released(b);
}

int __wrap_pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
                                  const struct timespec *limit)
{
    if (find_fake(mutex) == NULL)
        return __real_pthread_cond_timedwait(cond, mutex, limit);

    /* Koşul değişkeni gerçekten alınmış bir kilit ister; o da yalnızca
     * uyunurken tutulur. */
    pthread_mutex_lock(mutex);
    int rc = __real_pthread_cond_timedwait(cond, mutex, limit);
    __real_pthread_mutex_unlock(mutex);
    return rc;
}
