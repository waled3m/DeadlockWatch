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
    WAIT_ITEM,           /* Boş tampona öğe gelmesini bekliyor */
    WAIT_STATE_COUNT     /* Durum sayısı (dizi boyutu için) */
} WaitState;

/* Aynı türden tüm beklemelerin toplamı. */
typedef struct {
    long count;          /* Kaç kez beklendi */
    double total_ms;     /* Toplam ne kadar beklendi */
} WaitStats;

/* Öğe aktaran bir tüketici (B>C3>A) iki tampon kilidini nasıl kullanır? */
typedef enum {
    ONE_LOCK,            /* Girdi kilidini bırakır, sonra çıktı kilidini ister */
    HOLD_INPUT,          /* Girdi kilidini tutarken ister (tutbekle:1) */
    FIXED_ORDER          /* İkisini baştan, hep aynı sırada alır (sirali:1) */
} LockPlan;

struct Worker {
    const char *id;      /* Yapılandırmadaki kimlik: "P1", "C2" ... */
    int number;          /* Üreticinin dosyadaki sırası (tüketicide 0) */
    long interval_ms;    /* Üretim aralığı veya tüketim süresi */
    Buffer *input;       /* Okuduğu tampon; üreticide NULL */
    Buffer *output;      /* Yazdığı tampon; yazmıyorsa NULL */
    LockPlan plan;       /* Öğe aktarmıyorsa ONE_LOCK */
    pthread_t thread;

    /* Sonuçlar: yalnızca iş parçacığının kendisi yazar, main ise
     * pthread_join() sonrasında okur. Bu yüzden ayrı bir kilit gerekmez. */
    long taken_count;    /* input'tan alınan öğe sayısı */
    long long taken_sum;
    long added_count;    /* output'a eklenen öğe sayısı */
    long long added_sum;
    long lost_count;     /* Kilitlenmeyi çözmek için vazgeçilen öğe sayısı */

    /* Bekleme durumu ve süreleri: deadlock.c içindeki state_lock korur. */
    WaitState state;
    Buffer *waiting_on;  /* Beklediği tampon (yalnızca beklerken anlamlı) */
    double wait_start;   /* Beklemenin başladığı an (ms) */
    bool must_give_up;   /* Kurban seçildi: beklemekten vazgeçmeli */
    int victim_count;    /* Kaç kez kurban seçildiği */
    WaitStats waits[WAIT_STATE_COUNT]; /* Örn. waits[WAIT_LOCK] */
    double longest_wait_ms;
};

/* pthread_create() ile başlatılan fonksiyonlar; arg bir Worker'dır. */
void *producer_run(void *arg);
void *consumer_run(void *arg);

/* Üretim ya da işleme süresi kadar uyur; program sonlanıyorsa erken döner. */
void worker_sleep(const Worker *self, long ms);

#endif
