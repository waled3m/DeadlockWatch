/*
 * buffer.h - Sınırlı tampon (bounded buffer).
 *
 * Tampon dairesel bir dizidir. Bir mutex tüm alanları korur; iki koşul
 * değişkeni ise "yer açıldı" ve "veri geldi" haberlerini iletir.
 */
#ifndef BUFFER_H
#define BUFFER_H

#include <pthread.h>
#include <stdbool.h>

typedef struct Worker Worker;  /* Tanımı worker.h dosyasında */

typedef struct {
    const char *name;          /* Loglarda görünen ad, örn. "A" */
    int *items;                /* Dairesel dizi */
    int capacity;              /* En fazla öğe sayısı */
    int count;                 /* Şu anki öğe sayısı (bkz. track_count) */
    int head;                  /* Sıradaki çıkarılacak öğenin konumu */
    int tail;                  /* Sıradaki eklenecek öğenin konumu */

    double level_since;        /* count'un son değiştiği an (ms) */
    double level_sum;          /* Öğe sayısı x süre toplamı: ortalama doluluk */
    long lock_count;           /* Kilit kaç kez alındı */
    long contended_count;      /* Bunların kaçında kilit doluydu (çekişme) */

    pthread_mutex_t lock;      /* Yukarıdaki alanları korur */
    pthread_cond_t not_full;   /* Üreticiler burada bekler */
    pthread_cond_t not_empty;  /* Tüketiciler burada bekler */

    Worker *holder;            /* Kilidi tutan, yoksa NULL. Kilitlenme tespiti
                                * içindir; deadlock.c'deki state_lock korur. */
} Buffer;

/* Tamponu hazırlar. Başarılıysa true döner. */
bool buffer_init(Buffer *b, const char *name, int capacity);

/* Kaynakları geri verir. Tamponu kullanan iş parçacığı kalmamış olmalıdır. */
void buffer_destroy(Buffer *b);

/* Öğe ekler; tampon doluysa bekler. Süre dolduysa ya da iş parçacığı bir
 * kilitlenmeyi çözmek için kurban seçildiyse eklemeden false döner. */
bool buffer_put(Buffer *b, int item, Worker *self);

/* Öğe çıkarır; tampon boşsa bekler. Süre dolduysa çıkarmadan false döner. */
bool buffer_get(Buffer *b, int *item, Worker *self);

/* ---- Kilidi elde tutan işlemler: kilitlenme deneylerinde kullanılır ---- */

/* buffer_get() gibidir ama kilidi BIRAKMADAN döner; çağıran, işi bitince
 * buffer_unlock() çağırmalıdır. */
bool buffer_get_and_hold(Buffer *b, int *item, Worker *self);
void buffer_unlock(Buffer *b, Worker *self);

/* from'dan öğe çıkarır ve İKİ tamponun da kilidini tutarak döner. Kilitler
 * herkes için aynı sırada alınır; bu yüzden döngüsel bekleme oluşamaz. */
bool buffer_get_in_order(Buffer *from, Buffer *to, int *item, Worker *self);

/* buffer_put() gibidir ama b'nin kilidi zaten eldedir. Kilit her durumda
 * bırakılmış olarak döner. */
bool buffer_put_held(Buffer *b, int item, Worker *self);

/* Tamponda yer ya da öğe bekleyen herkesi uyandırır; her biri beklemeyi
 * bırakması gerekip gerekmediğine yeniden bakar. */
void buffer_wake_all(Buffer *b);

/* Dolu/boş denetimi. Çağıran, lock ya da state_lock kilidini tutmalıdır. */
bool buffer_is_full(const Buffer *b);
bool buffer_is_empty(const Buffer *b);

/* İçeride kalan öğelerin sayısını ve toplamını verir. Tamponu kullanan iş
 * parçacığı kalmamış olmalıdır. */
void buffer_remaining(const Buffer *b, long *count, long long *sum);

#endif
