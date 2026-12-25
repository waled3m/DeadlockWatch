/*
 * worker.h - Üretici ve tüketici iş parçacıklarının ortak tanımları.
 */
#ifndef WORKER_H
#define WORKER_H

#include <pthread.h>
#include <stdbool.h>

#include "buffer.h"

/* İş parçacığının o an neyi beklediği. */
typedef enum {
    RUNNING,             /* Beklemiyor: çalışıyor ya da uyuyor */
    WAIT_LOCK,           /* Tampon kilidinin bırakılmasını bekliyor */
    WAIT_SPACE,          /* Dolu tamponda yer açılmasını bekliyor */
    WAIT_ITEM            /* Boş tampona öğe gelmesini bekliyor */
} WaitState;

struct Worker {
    const char *id;      /* Yapılandırmadaki kimlik: "P1", "C2" ... */
    int number;          /* Üreticinin dosyadaki sırası (tüketicide 0) */
    long interval_ms;    /* Üretim aralığı veya tüketim süresi */
    Buffer *input;       /* Okuduğu tampon; üreticide NULL */
    Buffer *output;      /* Yazdığı tampon; yazmıyorsa NULL */
    bool hold_input;     /* true: girdi kilidini çıktıya yazana kadar tutar */
    pthread_t thread;

    /* Sonuçlar: yalnızca iş parçacığının kendisi yazar, main ise
     * pthread_join() sonrasında okur. Bu yüzden ayrı bir kilit gerekmez. */
    long taken_count;    /* input'tan alınan öğe sayısı */
    long long taken_sum;
    long added_count;    /* output'a eklenen öğe sayısı */
    long long added_sum;

    /* Kilitlenme tespiti: deadlock.c içindeki state_lock korur. */
    WaitState state;
    Buffer *waiting_on;  /* Beklediği tampon (yalnızca beklerken anlamlı) */
    double wait_start;   /* Beklemenin başladığı an (ms) */
    long wait_count;     /* Performans: kaç kez beklediği */
    double lock_wait_ms; /* Performans: kilit beklerken geçen toplam süre */
    double buffer_wait_ms; /* Performans: yer/öğe beklerken geçen süre */
    bool must_give_up;   /* Kurban seçildi: beklemekten vazgeçmeli */
    int sacrificed;      /* Kaç kez kurban seçildiği */
};

/* pthread_create() ile başlatılan fonksiyonlar; arg bir Worker'dır. */
void *producer_run(void *arg);
void *consumer_run(void *arg);

#endif
