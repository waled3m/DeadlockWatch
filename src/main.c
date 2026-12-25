/*
 * main.c - Programın giriş noktası.
 *
 * Yapılandırma dosyasını okur, tamponları ve iş parçacıklarını kurar, süre
 * dolunca sistemi durdurur ve sonuçların tutarlı olduğunu denetler.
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

/* Yapılandırmadaki her iş parçacığını tamponlarına bağlayıp başlatır. */
static void start_workers(const Config *cfg, Buffer *buffers, Worker *workers)
{
    int producer_count = 0;

    for (int i = 0; i < cfg->worker_count; i++) {
        const WorkerConfig *wc = &cfg->workers[i];
        Worker *w = &workers[i];
        void *(*run)(void *) = consumer_run;

        *w = (Worker){ .id = wc->id, .interval_ms = wc->interval_ms };
        w->hold_input = cfg->hold_and_wait && wc->input != NONE &&
                        wc->output != NONE;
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

/* Kilitlerde ne kadar çekişme yaşandığını ve bulunan kilitlenmeleri yazar. */
static void print_locking(const Config *cfg, const Buffer *buffers,
                          const Worker *workers)
{
    for (int i = 0; i < cfg->buffer_count; i++) {
        const Buffer *b = &buffers[i];
        double percent = 0.0;
        if (b->lock_count > 0)
            percent = 100.0 * (double)b->contended_count / (double)b->lock_count;
        printf("Kilit %s: %ld kez alındı, %ld kez beklendi (%%%.1f çekişme)\n",
               b->name, b->lock_count, b->contended_count, percent);
    }

    int found = detector_count();
    int sacrificed = 0;
    for (int i = 0; i < cfg->worker_count; i++)
        sacrificed += workers[i].sacrificed;

    if (found == 0)
        printf("Kilitlenme: tespit edilmedi\n");
    else
        printf("Kilitlenme: %d kez (dakikada %.0f), feda edilen öğe: %d\n",
               found, found * 60.0 / (double)cfg->duration_s, sacrificed);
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
    double cpu_start = cpu_time_ms();
    start_workers(&cfg, buffers, workers);
    detector_start(buffers, cfg.buffer_count, workers, cfg.worker_count);

    /* Süre dolunca herkes durdurulur. Bekleyen iş parçacıkları birkaç ms
     * içinde, uyuyanlar ise uykuları bitince sonlanır. */
    sleep_ms(cfg.duration_s * 1000);
    detector_stop();
    for (int i = 0; i < cfg.worker_count; i++)
        check_rc(pthread_join(workers[i].thread, NULL),
                 "iş parçacığı bekleme");
    double run_ms = elapsed_ms();
    double cpu_ms = cpu_time_ms() - cpu_start;

    bool correct = true;
    printf("\n=== SONUÇ ===\n");
    for (int i = 0; i < cfg.buffer_count; i++)
        if (!check_buffer(&buffers[i], workers, cfg.worker_count))
            correct = false;
    printf("Senkronizasyon: %s\n", correct ? "DOĞRU" : "HATALI");
    print_locking(&cfg, buffers, workers);
    stats_print(&cfg, workers, run_ms, cpu_ms);

    for (int i = 0; i < cfg.buffer_count; i++)
        buffer_destroy(&buffers[i]);
    if (!log_close()) {
        fprintf(stderr, "HATA: log dosyasının tamamı yazılamadı\n");
        return EXIT_FAILURE;
    }
    return correct ? EXIT_SUCCESS : EXIT_FAILURE;
}
