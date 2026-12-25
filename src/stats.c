/*
 * stats.c - Performans ölçümlerinin hesaplanması ve yazılması.
 *
 * Süreleri deadlock.c'deki track_...() fonksiyonları toplar; burada yalnızca
 * özetlenir. İki tür bekleme ayrı gösterilir:
 *   Kilit : kilit başkasındayken geçen süre (kaynak çekişmesi)
 *   Tampon: dolu tamponda yer, boş tamponda öğe beklenen süre
 */
#include "stats.h"

#include <stdio.h>

/* Bölen sıfırsa (örneğin hiç beklenmemişse) sonuç 0 kabul edilir. */
static double divide(double total, double count)
{
    return count > 0 ? total / count : 0.0;
}

/* Saniyede işlenen öğe sayıları. */
static void print_throughput(const Config *cfg, const Worker *workers,
                             double run_ms)
{
    long produced = 0; /* Üreticilerin sisteme kattığı öğeler */
    long consumed = 0; /* Tamponlardan yapılan tüm okumalar */
    long finished = 0; /* Yolu biten, yani sistemden çıkan öğeler */
    double seconds = run_ms / 1000.0;

    for (int i = 0; i < cfg->worker_count; i++) {
        const Worker *w = &workers[i];
        if (w->input == NULL)
            produced += w->added_count;
        consumed += w->taken_count;
        if (w->output == NULL)
            finished += w->taken_count;
    }

    printf("Verim: üretim %.1f öğe/sn, tüketim %.1f öğe/sn, "
           "sistemden çıkan %.1f öğe/sn\n",
           divide((double)produced, seconds), divide((double)consumed, seconds),
           divide((double)finished, seconds));
}

/* İş parçacığı başına bekleme tablosu ve genel ortalamalar. */
static void print_waits(const Config *cfg, const Worker *workers,
                        double run_ms)
{
    double total_ms = 0.0;
    long total_count = 0;

    printf("\nKimlik  Bekleme  Kilit(ms)  Tampon(ms)  Ort.(ms)  Bloke(%%)\n");
    for (int i = 0; i < cfg->worker_count; i++) {
        const Worker *w = &workers[i];
        double blocked_ms = w->lock_wait_ms + w->buffer_wait_ms;

        printf("%-6s  %7ld  %9.1f  %10.1f  %8.2f  %8.1f\n", w->id,
               w->wait_count, w->lock_wait_ms, w->buffer_wait_ms,
               divide(blocked_ms, (double)w->wait_count),
               100.0 * divide(blocked_ms, run_ms));
        total_ms += blocked_ms;
        total_count += w->wait_count;
    }

    printf("Ortalama bekleme süresi: %.2f ms (%ld bekleme)\n",
           divide(total_ms, (double)total_count), total_count);
    printf("İş parçacığı başına ortalama bloke olma süresi: %.1f ms (%%%.1f)\n",
           divide(total_ms, cfg->worker_count),
           100.0 * divide(total_ms, cfg->worker_count * run_ms));
}

void stats_print(const Config *cfg, const Worker *workers, double run_ms,
                 double cpu_ms)
{
    printf("\n=== PERFORMANS (%.1f sn) ===\n", run_ms / 1000.0);
    print_throughput(cfg, workers, run_ms);
    /* %100, tek bir çekirdeğin tamamen dolu olması demektir. */
    printf("CPU kullanımı: %%%.1f\n", 100.0 * divide(cpu_ms, run_ms));
    print_waits(cfg, workers, run_ms);
}
