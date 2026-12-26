/*
 * config.h - Yapılandırma dosyası ayrıştırıcısı (configuration parser).
 *
 * Dosya biçimi ("//" sonrası açıklamadır, satırların sırası serbesttir):
 *   A[22]     A tamponu en fazla 22 öğe tutar
 *   t:20      program 20 saniye çalışır
 *   P1>A      P1 üreticisi A tamponuna yazar
 *   A>C1      C1 tüketicisi A tamponundan okur
 *   B>C3>A    C3 tüketicisi B'den okur, işlediği öğeyi A'ya yazar
 *   P1:2      P1'in süresi 2 milisaniyedir
 * İsteğe bağlı ayarlar (parantezdeki, yazılmazsa kullanılan değerdir):
 *   tutbekle:1  C3 gibi tüketip üretenler girdi kilidini bırakmadan çıktı
 *               kilidini ister; kilitlenme deneyi (0)
 *   sirali:1    tutbekle:1 iken herkes iki kilidi aynı sırada alır (0)
 *   kurtarma:0  kilitlenme yalnızca bildirilir, çözülmez (1)
 *   tespit:50   kilitlenme denetimi 50 ms'de bir yapılır (100)
 */
#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

#define NAME_SIZE   16   /* En uzun ad 15 karakter + '\0' */
#define MAX_BUFFERS 26
#define MAX_WORKERS 100
#define MIN_WORKERS 3    /* Ödev koşulu: en az 3 iş parçacığı */
#define NONE        (-1) /* "Yok" ya da "henüz verilmedi" */
#define DEFAULT_CHECK_MS 100

typedef struct {
    char name[NAME_SIZE];
    int capacity;
} BufferConfig;

typedef struct {
    char id[NAME_SIZE];
    int input;           /* Okuduğu tamponun sırası; üreticide NONE */
    int output;          /* Yazdığı tamponun sırası; yazmıyorsa NONE */
    long interval_ms;    /* Üretim aralığı veya tüketim süresi */
} WorkerConfig;

typedef struct {
    long duration_s;
    long hold_and_wait;   /* tutbekle: 1 ise iki kilit birden tutulabilir */
    long lock_order;      /* sirali: 1 ise iki kilit hep aynı sırada alınır */
    long recovery;        /* kurtarma: 0 ise kilitlenme çözülmez */
    long check_ms;        /* tespit: kilitlenme denetimleri arasındaki süre */
    BufferConfig buffers[MAX_BUFFERS];
    int buffer_count;
    WorkerConfig workers[MAX_WORKERS];
    int worker_count;
} Config;

/* Dosyayı okuyup cfg'yi doldurur. Hata bulursa satır numarasıyla birlikte
 * stderr'e yazar ve false döner. */
bool config_load(const char *path, Config *cfg);

/* Okunan ayarları ekrana yazar. */
void config_print(const Config *cfg);

#endif
