/*
 * stats.c - Performans ölçümlerinin hesaplanması ve yazdırılması.
 *
 * Ham veriler çalışma sırasında toplanır: öğe sayılarını iş parçacıklarının
 * kendisi, bekleme sürelerini deadlock.c, kilit sayılarını buffer.c tutar.
 */
#include "stats.h"

#include <stdio.h>

#include "common/utils.h"
#include "deadlock.h"

/* Bir ya da daha fazla iş parçacığının toplam değerleri. */
typedef struct {
    int threads;
    long items;                        /* Ürettiği ya da tükettiği öğe */
    WaitStats waits[WAIT_STATE_COUNT];
    double longest_wait_ms;
} Summary;

static void add_worker(Summary *s, const Worker *w)
{
    s->threads++;
    s->items += w->input != NULL ? w->taken_count : w->added_count;
    for (int k = WAIT_LOCK; k < WAIT_STATE_COUNT; k++) {
        s->waits[k].count += w->waits[k].count;
        s->waits[k].total_ms += w->waits[k].total_ms;
    }
    if (w->longest_wait_ms > s->longest_wait_ms)
        s->longest_wait_ms = w->longest_wait_ms;
}

/* Satırın kimlikten sonraki bölümünü yazar. Öğe, bekleme sayısı ve bloke
 * süresi iş parçacığı başına, "ort" ise bekleme başına ortalamadır. */
static void print_row(const Summary *s, double run_ms)
{
    double blocked_ms = 0.0;

    printf("%8.1f", (double)s->items / s->threads / run_ms * 1000.0);
    for (int k = WAIT_LOCK; k < WAIT_STATE_COUNT; k++) {
        const WaitStats *waits = &s->waits[k];
        double average = 0.0;
        if (waits->count > 0)
            average = waits->total_ms / (double)waits->count;
        printf(" %7.0f %8.2f", (double)waits->count / s->threads, average);
        blocked_ms += waits->total_ms / s->threads;
    }
    printf(" %9.1f %8.0f %6.1f\n", s->longest_wait_ms, blocked_ms,
           100.0 * blocked_ms / run_ms);
}

/* Verim: sisteme giren (üretilen) ve yolu bir tüketicide biten (tamamlanan)
 * öğeler. Öğeyi başka tampona aktaran tüketici, öğeyi tamamlamış sayılmaz. */
static void print_throughput(const Config *cfg, const Worker *workers,
                             double run_ms)
{
    long produced = 0, finished = 0;

    for (int i = 0; i < cfg->worker_count; i++) {
        const Worker *w = &workers[i];
        if (w->input == NULL)
            produced += w->added_count;
        else if (w->output == NULL)
            finished += w->taken_count;
    }
    printf("Verim: %.1f öğe/sn üretildi, %.1f öğe/sn tamamlandı\n",
           (double)produced / run_ms * 1000.0,
           (double)finished / run_ms * 1000.0);
}

/* Tamponların ortalama olarak ne kadar dolu olduğunu yazar. Hep boşa yakınsa
 * üreticiler, hep doluya yakınsa tüketiciler yavaş kalıyordur (darboğaz). */
static void print_levels(const Config *cfg, const Buffer *buffers,
                         double run_ms)
{
    for (int i = 0; i < cfg->buffer_count; i++) {
        const Buffer *b = &buffers[i];
        double last = b->count * (run_ms - b->level_since);
        double average = (b->level_sum + last) / run_ms;
        printf("Doluluk %s: ortalama %.2f/%d (%%%.0f)\n", b->name, average,
               b->capacity, 100.0 * average / b->capacity);
    }
}

/* Kilitlerde ne kadar çekişme yaşandığını ve bulunan kilitlenmeleri yazar. */
static void print_locking(const Config *cfg, const Buffer *buffers,
                          const Worker *workers, double run_ms)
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
    long lost = 0;
    for (int i = 0; i < cfg->worker_count; i++)
        lost += workers[i].lost_count;

    if (found == 0) {
        printf("Kilitlenme: tespit edilmedi\n");
        return;
    }
    printf("Kilitlenme: %d kez (dakikada %.0f), kaybolan öğe: %ld\n", found,
           found * 60000.0 / run_ms, lost);
    printf("Fark edilme süresi: ortalama %.0f ms\n",
           detector_average_delay_ms());
}

/* Her iş parçacığı için bir satır, sonra iki grubun ortalamaları. */
static void print_waits(const Config *cfg, const Worker *workers, double run_ms)
{
    Summary producers = { 0 }, consumers = { 0 };

    printf("\n"
           "                              Kilit      Dolu tampon"
           "       Boş tampon   En uzun           Bloke\n"
           "Kimlik      Öğe/sn     kez  ort(ms)     kez  ort(ms)"
           "     kez  ort(ms)      (ms)     (ms)      %%\n");

    for (int i = 0; i < cfg->worker_count; i++) {
        const Worker *w = &workers[i];
        Summary one = { 0 };

        add_worker(&one, w);
        add_worker(w->input == NULL ? &producers : &consumers, w);
        printf("%-10s", w->id);
        print_row(&one, run_ms);
    }

    printf("Ortalama\n");
    if (producers.threads > 0) {
        printf("  Üretici "); /* %-10s, Türkçe harfleri yanlış hizalar */
        print_row(&producers, run_ms);
    }
    if (consumers.threads > 0) {
        printf("  Tüketici");
        print_row(&consumers, run_ms);
    }
}

void stats_print(const Config *cfg, const Buffer *buffers,
                 const Worker *workers, double run_ms)
{
    printf("\n=== PERFORMANS ===\n");
    printf("Süre: %.2f sn, CPU kullanımı: %%%.1f (100 = bir çekirdek)\n",
           run_ms / 1000.0, 100.0 * cpu_ms() / run_ms);
    print_throughput(cfg, workers, run_ms);
    print_levels(cfg, buffers, run_ms);
    print_locking(cfg, buffers, workers, run_ms);
    print_waits(cfg, workers, run_ms);
}
