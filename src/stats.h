/*
 * stats.h - Performans ölçümlerinin özeti.
 */
#ifndef STATS_H
#define STATS_H

#include "config.h"
#include "worker.h"

/* Verimi, bekleme ve bloke olma sürelerini ve CPU kullanımını ekrana yazar.
 * run_ms: çalışma süresi, cpu_ms: bu sürede harcanan işlemci zamanı.
 * Tüm iş parçacıkları sonlandıktan SONRA çağrılmalıdır. */
void stats_print(const Config *cfg, const Worker *workers, double run_ms,
                 double cpu_ms);

#endif
