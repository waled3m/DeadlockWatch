/*
 * worker.h - Üretici ve tüketici iş parçacıklarının ortak tanımları.
 */
#ifndef WORKER_H
#define WORKER_H

#include <pthread.h>

#include "buffer.h"

typedef struct {
    const char *id;      /* Yapılandırmadaki kimlik: "P1", "C2" ... */
    int number;          /* Üreticinin dosyadaki sırası (tüketicide 0) */
    long interval_ms;    /* Üretim aralığı veya tüketim süresi */
    Buffer *input;       /* Okuduğu tampon; üreticide NULL */
    Buffer *output;      /* Yazdığı tampon; yazmıyorsa NULL */
    pthread_t thread;

    /* Sonuçlar: yalnızca iş parçacığının kendisi yazar, main ise
     * pthread_join() sonrasında okur. Bu yüzden ayrı bir kilit gerekmez. */
    long taken_count;    /* input'tan alınan öğe sayısı */
    long long taken_sum;
    long added_count;    /* output'a eklenen öğe sayısı */
    long long added_sum;
} Worker;

/* pthread_create() ile başlatılan fonksiyonlar; arg bir Worker'dır. */
void *producer_run(void *arg);
void *consumer_run(void *arg);

#endif
