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

typedef struct {
    const char *name;          /* Loglarda görünen ad, örn. "A" */
    int *items;                /* Dairesel dizi */
    int capacity;              /* En fazla öğe sayısı */
    int count;                 /* Şu anki öğe sayısı */
    int head;                  /* Sıradaki çıkarılacak öğenin konumu */
    int tail;                  /* Sıradaki eklenecek öğenin konumu */
    bool closed;               /* true ise artık ekleme/çıkarma yapılmaz */

    pthread_mutex_t lock;      /* Yukarıdaki alanları korur */
    pthread_cond_t not_full;   /* Üreticiler burada bekler */
    pthread_cond_t not_empty;  /* Tüketiciler burada bekler */
} Buffer;

/* Tamponu hazırlar. Başarılıysa true döner. */
bool buffer_init(Buffer *b, const char *name, int capacity);

/* Kaynakları geri verir. Tamponu kullanan iş parçacığı kalmamış olmalıdır. */
void buffer_destroy(Buffer *b);

/* Öğe ekler; tampon doluysa bekler. Tampon kapandıysa false döner. */
bool buffer_put(Buffer *b, int item, const char *who);

/* Öğe çıkarır; tampon boşsa bekler. Tampon kapandıysa false döner. */
bool buffer_get(Buffer *b, int *item, const char *who);

/* Tamponu kapatır ve bekleyen tüm iş parçacıklarını uyandırır. */
void buffer_close(Buffer *b);

/* Dolu/boş denetimi. Çağıran, b->lock kilidini tutuyor olmalıdır. */
bool buffer_is_full(const Buffer *b);
bool buffer_is_empty(const Buffer *b);

/* İçeride kalan öğelerin sayısını ve toplamını verir. Tamponu kullanan iş
 * parçacığı kalmamış olmalıdır. */
void buffer_remaining(const Buffer *b, long *count, long long *sum);

#endif
