/*
 * config.c - Yapılandırma dosyası ayrıştırıcısının gerçekleştirimi.
 *
 * Dosya üç kez taranır: önce tamponlar, sonra bağlantılar, en son değerler
 * okunur. Böylece bir bağlantı işlenirken tamponlar, bir değer işlenirken de
 * iş parçacıkları kesin olarak bilinir; satırların sırası önemli olmaz.
 */
#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CAPACITY    1000000L
#define MAX_DURATION_S  86400L   /* 1 gün */
#define MAX_INTERVAL_MS 3600000L /* 1 saat */

/* Dosyada kalınan yer. */
typedef struct {
    const char *path;
    int line;            /* Satır numarası; hata tek bir satıra ait değilse 0 */
    const char *pos;     /* Satırda sıradaki okunacak karakter */
} Parser;

/* Hatayı "HATA: dosya:satır: mesaj" biçiminde yazar. Çağıranın
 * "return fail(...)" diyebilmesi için her zaman false döner. */
__attribute__((format(printf, 2, 3)))
static bool fail(const Parser *ps, const char *fmt, ...)
{
    va_list args;

    fprintf(stderr, "HATA: %s:", ps->path);
    if (ps->line > 0)
        fprintf(stderr, "%d:", ps->line);
    fputc(' ', stderr);

    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    return false;
}

/* ---- Adla arama: bulunamazsa NONE döner --------------------------------- */

static int find_buffer(const Config *cfg, const char *name)
{
    for (int i = 0; i < cfg->buffer_count; i++)
        if (strcmp(cfg->buffers[i].name, name) == 0)
            return i;
    return NONE;
}

static int find_worker(const Config *cfg, const char *id)
{
    for (int i = 0; i < cfg->worker_count; i++)
        if (strcmp(cfg->workers[i].id, id) == 0)
            return i;
    return NONE;
}

/* ---- Satırdan parça okuma: hepsi baştaki boşlukları atlar --------------- */

static void skip_spaces(Parser *ps)
{
    while (isspace((unsigned char)*ps->pos))
        ps->pos++;
}

static bool at_end(Parser *ps)
{
    skip_spaces(ps);
    return *ps->pos == '\0';
}

static bool expect_end(Parser *ps)
{
    if (!at_end(ps))
        return fail(ps, "satırın sonunda fazladan '%s' var", ps->pos);
    return true;
}

/* Sıradaki karakter symbol ise onu geçer; değilse hiçbir şeyi değiştirmez. */
static bool skip_symbol(Parser *ps, char symbol)
{
    skip_spaces(ps);
    if (*ps->pos != symbol)
        return false;
    ps->pos++;
    return true;
}

/* Harfle başlayan, harf ve rakamlardan oluşan bir ad okur: A, P1, C12 ... */
static bool read_name(Parser *ps, char name[NAME_SIZE])
{
    size_t length = 0;

    skip_spaces(ps);
    if (!isalpha((unsigned char)*ps->pos))
        return fail(ps, "harfle başlayan bir ad bekleniyordu");

    while (isalnum((unsigned char)ps->pos[length]))
        length++;
    if (length >= NAME_SIZE)
        return fail(ps, "ad en fazla %d karakter olabilir", NAME_SIZE - 1);

    memcpy(name, ps->pos, length);
    name[length] = '\0';
    ps->pos += length;
    return true;
}

static bool read_number(Parser *ps, long min, long max, long *value)
{
    char *end = NULL;

    skip_spaces(ps);
    bool valid = isdigit((unsigned char)*ps->pos);
    if (valid) {
        errno = 0; /* strtol() taşmayı yalnızca errno ile bildirir */
        *value = strtol(ps->pos, &end, 10);
        valid = errno == 0 && *value >= min && *value <= max;
    }
    if (!valid)
        return fail(ps, "%ld ile %ld arasında bir tamsayı bekleniyordu", min,
                    max);

    ps->pos = end;
    return true;
}

/* ---- Satır türleri: name, satırın başındaki addır ----------------------- */

/* A[22] */
static bool parse_buffer(Parser *ps, Config *cfg, const char *name)
{
    long capacity;

    if (!read_number(ps, 1, MAX_CAPACITY, &capacity))
        return false;
    if (!skip_symbol(ps, ']'))
        return fail(ps, "']' eksik");
    if (!expect_end(ps))
        return false;

    if (find_buffer(cfg, name) != NONE)
        return fail(ps, "%s tamponu zaten tanımlı", name);
    if (cfg->buffer_count == MAX_BUFFERS)
        return fail(ps, "en fazla %d tampon tanımlanabilir", MAX_BUFFERS);

    BufferConfig *b = &cfg->buffers[cfg->buffer_count++];
    snprintf(b->name, sizeof b->name, "%s", name);
    b->capacity = (int)capacity;
    return true;
}

/* P1>A (üretici), A>C1 (tüketici) veya B>C3>A (tüketip üreten) */
static bool parse_link(Parser *ps, Config *cfg, const char *first)
{
    char second[NAME_SIZE];
    char third[NAME_SIZE] = "";

    if (!read_name(ps, second))
        return false;
    bool has_third = skip_symbol(ps, '>');
    if (has_third && !read_name(ps, third))
        return false;
    if (!expect_end(ps))
        return false;

    /* Ok yönü veri akışını gösterir: soldaki tampondan okunur, sağdakine
     * yazılır. Hangi adın tampon olduğu iş parçacığının türünü belirler. */
    int input = find_buffer(cfg, first);
    int output = find_buffer(cfg, has_third ? third : second);
    const char *id = (has_third || input != NONE) ? second : first;

    if (has_third && (input == NONE || output == NONE))
        return fail(ps, "%s tamponu tanımlı değil",
                    input == NONE ? first : third);
    if (input == NONE && output == NONE)
        return fail(ps, "ne %s ne de %s tanımlı bir tampon", first, second);
    if (find_buffer(cfg, id) != NONE)
        return fail(ps, "%s bir tampon adı, iş parçacığı adı olamaz", id);
    if (find_worker(cfg, id) != NONE)
        return fail(ps, "%s iş parçacığı zaten tanımlı", id);
    if (cfg->worker_count == MAX_WORKERS)
        return fail(ps, "en fazla %d iş parçacığı tanımlanabilir",
                    MAX_WORKERS);

    WorkerConfig *w = &cfg->workers[cfg->worker_count++];
    snprintf(w->id, sizeof w->id, "%s", id);
    w->input = input;
    w->output = output;
    w->interval_ms = NONE;
    return true;
}

/* name bir ayarsa değerinin yerini ve sınırlarını verir, değilse NULL döner. */
static long *find_setting(Config *cfg, const char *name, long *min, long *max)
{
    *min = 1;
    if (strcmp(name, "t") == 0) {
        *max = MAX_DURATION_S;
        return &cfg->duration_s;
    }
    if (strcmp(name, "tespit") == 0) {
        *max = MAX_INTERVAL_MS;
        return &cfg->check_ms;
    }

    /* Açık (1) ya da kapalı (0) olan ayarlar */
    *min = 0;
    *max = 1;
    if (strcmp(name, "tutbekle") == 0)
        return &cfg->hold_and_wait;
    if (strcmp(name, "sirali") == 0)
        return &cfg->lock_order;
    if (strcmp(name, "kurtarma") == 0)
        return &cfg->recovery;
    return NULL;
}

/* P1:2 (iş parçacığının süresi, ms) ya da bir ayar: t:20, tutbekle:1 ... */
static bool parse_value(Parser *ps, Config *cfg, const char *name)
{
    long min, max;
    long *target = find_setting(cfg, name, &min, &max);

    if (target == NULL) {
        int i = find_worker(cfg, name);
        if (i == NONE)
            return fail(ps, "%s iş parçacığı tanımlı değil", name);
        target = &cfg->workers[i].interval_ms;
        min = 0;
        max = MAX_INTERVAL_MS;
    }

    if (*target != NONE)
        return fail(ps, "%s için değer zaten verilmiş", name);
    return read_number(ps, min, max, target) && expect_end(ps);
}

/* ---- Dosyanın taranması ------------------------------------------------- */

/* Satırın türünü addan sonraki işaret belirler: '[', '>' veya ':'.
 * Yalnızca wanted türündeki satır işlenir, diğerleri başka taramaya kalır. */
static bool parse_line(Parser *ps, Config *cfg, char wanted)
{
    char name[NAME_SIZE];

    if (at_end(ps))
        return true; /* Boş satır veya yalnızca açıklama */
    if (!read_name(ps, name))
        return false;

    if (skip_symbol(ps, '['))
        return wanted != '[' || parse_buffer(ps, cfg, name);
    if (skip_symbol(ps, '>'))
        return wanted != '>' || parse_link(ps, cfg, name);
    if (skip_symbol(ps, ':'))
        return wanted != ':' || parse_value(ps, cfg, name);
    return fail(ps, "%s adından sonra '[', '>' veya ':' bekleniyordu", name);
}

static bool scan_file(FILE *file, Parser *ps, Config *cfg, char wanted)
{
    char *text = NULL; /* getline() satır ne kadar uzunsa o kadar yer ayırır */
    size_t size = 0;
    bool ok = true;

    ps->line = 0;
    if (fseek(file, 0, SEEK_SET) != 0)
        return fail(ps, "okunamadı: %s", strerror(errno));

    while (ok && getline(&text, &size, file) != -1) {
        ps->line++;
        ps->pos = text;

        /* Windows'ta kaydedilen dosyalar görünmez bir işaretle (UTF-8 BOM)
         * başlayabilir; varsa atlanır. */
        if (ps->line == 1 && strncmp(text, "\xEF\xBB\xBF", 3) == 0)
            ps->pos += 3;

        /* Satır sonunu ve açıklamayı kes. */
        text[strcspn(text, "\r\n")] = '\0';
        char *comment = strstr(text, "//");
        if (comment != NULL)
            *comment = '\0';

        ok = parse_line(ps, cfg, wanted);
    }

    if (ok && ferror(file)) {
        ps->line = 0;
        ok = fail(ps, "okunamadı: %s", strerror(errno));
    }
    free(text);
    return ok;
}

/* Dosya bittikten sonra eksik kalan ayarları arar. */
static bool check_complete(Parser *ps, const Config *cfg)
{
    ps->line = 0;

    if (cfg->duration_s == NONE)
        return fail(ps, "çalışma süresi verilmemiş (örnek: t:20)");
    if (cfg->worker_count < MIN_WORKERS)
        return fail(ps, "en az %d iş parçacığı gerekli, %d tane var",
                    MIN_WORKERS, cfg->worker_count);
    for (int i = 0; i < cfg->worker_count; i++)
        if (cfg->workers[i].interval_ms == NONE)
            return fail(ps, "%s için süre verilmemiş (örnek: %s:10)",
                        cfg->workers[i].id, cfg->workers[i].id);
    return true;
}

/* Yazılmamış isteğe bağlı ayara varsayılan değerini verir. */
static void set_default(long *setting, long value)
{
    if (*setting == NONE)
        *setting = value;
}

/* Yazanı ya da okuyanı olmayan tamponları bildirir. Bu bir hata değildir:
 * program çalışır, ama karşı taraftaki iş parçacıkları sonunda hep bekler. */
static void warn_one_sided(const Config *cfg)
{
    for (int b = 0; b < cfg->buffer_count; b++) {
        const char *name = cfg->buffers[b].name;
        bool written = false, read = false;

        for (int i = 0; i < cfg->worker_count; i++) {
            written = written || cfg->workers[i].output == b;
            read = read || cfg->workers[i].input == b;
        }
        if (!written && !read)
            fprintf(stderr, "UYARI: %s tamponu kullanılmıyor\n", name);
        else if (!written)
            fprintf(stderr, "UYARI: %s tamponuna yazan yok; ondan okuyanlar "
                            "hep bekleyecek\n", name);
        else if (!read)
            fprintf(stderr, "UYARI: %s tamponundan okuyan yok; dolunca ona "
                            "yazanlar hep bekleyecek\n", name);
    }
}

bool config_load(const char *path, Config *cfg)
{
    Parser ps = { .path = path };
    *cfg = (Config){ .duration_s = NONE, .hold_and_wait = NONE,
                     .lock_order = NONE, .recovery = NONE, .check_ms = NONE };

    FILE *file = fopen(path, "r");
    if (file == NULL)
        return fail(&ps, "açılamadı: %s", strerror(errno));

    bool ok = scan_file(file, &ps, cfg, '[') &&
              scan_file(file, &ps, cfg, '>') &&
              scan_file(file, &ps, cfg, ':') && check_complete(&ps, cfg);
    fclose(file);
    if (!ok)
        return false;

    set_default(&cfg->hold_and_wait, 0);
    set_default(&cfg->lock_order, 0);
    set_default(&cfg->recovery, 1);
    set_default(&cfg->check_ms, DEFAULT_CHECK_MS);

    warn_one_sided(cfg);
    if (cfg->lock_order && !cfg->hold_and_wait)
        fprintf(stderr, "UYARI: sirali:1 yalnızca tutbekle:1 ile etkilidir\n");
    return true;
}

/* ---- Ekrana yazma ------------------------------------------------------- */

static const char *buffer_name(const Config *cfg, int index)
{
    return index == NONE ? "-" : cfg->buffers[index].name;
}

void config_print(const Config *cfg)
{
    printf("=== YAPILANDIRMA ===\n");
    printf("Süre     : %ld sn\n", cfg->duration_s);
    printf("Tamponlar:");
    for (int i = 0; i < cfg->buffer_count; i++)
        printf(" %s[%d]", cfg->buffers[i].name, cfg->buffers[i].capacity);

    const char *hold = "kapalı";
    if (cfg->hold_and_wait)
        hold = cfg->lock_order ? "açık, kilitler hep aynı sırada"
                               : "açık (kilitlenme oluşabilir)";
    printf("\nTut-bekle: %s\n", hold);
    printf("Tespit   : %ld ms'de bir%s\n", cfg->check_ms,
           cfg->recovery ? "" : ", kurtarma kapalı");

    printf("\nKimlik  Girdi  Çıktı  Süre\n");
    for (int i = 0; i < cfg->worker_count; i++) {
        const WorkerConfig *w = &cfg->workers[i];
        printf("%-6s  %-5s  %-5s  %ld ms\n", w->id, buffer_name(cfg, w->input),
               buffer_name(cfg, w->output), w->interval_ms);
    }
}
