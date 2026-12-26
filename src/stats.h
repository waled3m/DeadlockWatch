/*
 * stats.h - Performans ölçümleri: verim, bekleme ve bloke olma süreleri,
 *           CPU kullanımı, kilit çekişmesi ve kilitlenme sıklığı.
 */
#ifndef STATS_H
#define STATS_H

#include "buffer.h"
#include "config.h"
#include "worker.h"

/* Tüm ölçümleri ekrana yazar. run_ms, ölçümün yapıldığı süredir. İş
 * parçacıkları sonlandıktan (pthread_join) sonra çağrılmalıdır. */
void stats_print(const Config *cfg, const Buffer *buffers,
                 const Worker *workers, double run_ms);

#endif
