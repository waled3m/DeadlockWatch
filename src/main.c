/*
 * main.c - Programın giriş noktası.
 *
 * Yapılandırma dosyasını okur, tamponları ve iş parçacıklarını kurar, süre
 * dolunca sistemi durdurur, sonuçların tutarlı olduğunu denetler ve
 * performans ölçümlerini yazdırır.
 *
 * Kullanım: ./pc_sim <yapılandırma dosyası> [log dosyası]
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buffer.h"
#include "common/utils.h"
#include "config.h"
#include "deadlock.h"
#include "stats.h"
#include "worker.h"

/* Öğe aktaran tüketicinin iki kilidi nasıl kullanacağını ayarlar belirler. */
static LockPlan choose_plan(const Config *cfg, const WorkerConfig *wc)
{
    if (!cfg->hold_and_wait || wc->input == NONE || wc->output == NONE)
        return ONE_LOCK;
    if (!cfg->lock_order)
        return HOLD_INPUT;
    /* Öğeyi aldığı tampona geri koyanın sıralayacağı iki kilit yoktur. */
    return wc->input != wc->output ? FIXED_ORDER : ONE_LOCK;
}

/* Yapılandırmadaki her iş parçacığını tamponlarına bağlayıp başlatır. */
static void start_workers(const Config *cfg, Buffer *buffers, Worker *workers)
{
    int producer_count = 0;

    for (int i = 0; i < cfg->worker_count; i++) {
        const WorkerConfig *wc = &cfg->workers[i];
        Worker *w = &workers[i];
        void *(*run)(void *) = consumer_run;

        *w = (Worker){ .id = wc->id, .interval_ms = wc->interval_ms };
        w->plan = choose_plan(cfg, wc);
        if (wc->output != NONE)
            w->output = &buffers[wc->output];
        if (wc->input != NONE) {
            w->input = &buffers[wc->input];
        } else { /* Girdisi olmayan iş parçacığı üreticidir */
            w->number = ++producer_count;
            run = producer_run;
        }

        check_rc(pthread_create(&w->thread, NULL, run, w),
                 "iş parçacığı oluşturma");
    }
}

/* Tampona giren her öğe ya çıkmış ya da hâlâ içeride olmalıdır. Giren ve
 * çıkan sayıları iş parçacıklarının kendi sayaçlarından toplanır; tamponda
 * bir yarış durumu (race condition) yaşanırsa bu eşitlik bozulur. */
static bool check_buffer(const Buffer *b, const Worker *workers, int count)
{
    long in = 0, out = 0, left;
    long long in_sum = 0, out_sum = 0, left_sum;

    for (int i = 0; i < count; i++) {
        const Worker *w = &workers[i];
        if (w->output == b) {
            in += w->added_count;
            in_sum += w->added_sum;
        }
        if (w->input == b) {
            out += w->taken_count;
            out_sum += w->taken_sum;
        }
    }
    buffer_remaining(b, &left, &left_sum);

    bool correct = in == out + left && in_sum == out_sum + left_sum;
    printf("Tampon %s: giren %ld, çıkan %ld, kalan %ld -> %s\n", b->name, in,
           out, left, correct ? "DOĞRU" : "HATALI");
    return correct;
}

int main(int argc, char **argv)
{
    Config cfg;
    Buffer buffers[MAX_BUFFERS];
    Worker workers[MAX_WORKERS];

    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Kullanım: %s <yapılandırma dosyası> [log dosyası]\n",
                argv[0]);
        return EXIT_FAILURE;
    }
    if (!config_load(argv[1], &cfg))
        return EXIT_FAILURE; /* Hatayı config_load() yazdı */
    if (argc == 3 && !log_open(argv[2])) {
        fprintf(stderr, "HATA: %s açılamadı: %s\n", argv[2], strerror(errno));
        return EXIT_FAILURE;
    }
    for (int i = 0; i < cfg.buffer_count; i++) {
        const BufferConfig *bc = &cfg.buffers[i];
        if (!buffer_init(&buffers[i], bc->name, bc->capacity)) {
            fprintf(stderr, "HATA: %s tamponu oluşturulamadı\n", bc->name);
            return EXIT_FAILURE;
        }
    }

    config_print(&cfg);
    printf("\n%ld saniye çalışıyor...\n", cfg.duration_s);
    fflush(stdout); /* Bekleme başlamadan önce ekranda görünsün */

    clock_start();
    interrupt_init();
    start_workers(&cfg, buffers, workers);
    detector_start(buffers, cfg.buffer_count, workers, cfg.worker_count,
                   cfg.check_ms, cfg.recovery);

    /* Süre dolunca (ya da Ctrl+C'ye basılınca) herkes durdurulur. Bekleyenler
     * birkaç ms, uyuyanlar en fazla 100 ms içinde sonlanır. */
    if (wait_or_interrupt(cfg.duration_s * 1000))
        printf("\nDurdurma isteği geldi (Ctrl+C); süre dolmadan bitiriliyor\n");
    double run_ms = elapsed_ms();
    detector_stop();
    for (int i = 0; i < cfg.worker_count; i++)
        check_rc(pthread_join(workers[i].thread, NULL),
                 "iş parçacığı bekleme");

    bool correct = true;
    printf("\n=== SONUÇ ===\n");
    for (int i = 0; i < cfg.buffer_count; i++)
        if (!check_buffer(&buffers[i], workers, cfg.worker_count))
            correct = false;
    printf("Senkronizasyon: %s\n", correct ? "DOĞRU" : "HATALI");
    stats_print(&cfg, buffers, workers, run_ms);

    for (int i = 0; i < cfg.buffer_count; i++)
        buffer_destroy(&buffers[i]);
    if (!log_close()) {
        fprintf(stderr, "HATA: log dosyasının tamamı yazılamadı\n");
        return EXIT_FAILURE;
    }
    return correct ? EXIT_SUCCESS : EXIT_FAILURE;
}
