/*
 * producer.c - Üretici iş parçacığı: belirli aralıklarla tamsayı üretir.
 */
#include "common/utils.h"
#include "worker.h"

#define ITEM_RANGE 1000000

void *producer_run(void *arg)
{
    Worker *self = arg;

    for (long seq = 1;; seq++) {
        /* Üretim süresi kilit DIŞINDA geçer; diğerleri boşuna beklemez. */
        worker_sleep(self, self->interval_ms);

        /* Değer, üreticiyi de gösterir: dosyadaki 2. üreticinin 5. öğesi
         * 2000005 olur. Bir milyon öğeden sonra sıra numarası başa döner. */
        int item = self->number * ITEM_RANGE + (int)(seq % ITEM_RANGE);
        if (!buffer_put(self->output, item, self))
            break; /* Süre doldu */

        self->added_count++;
        self->added_sum += item;
    }

    log_event(self->id, "sonlandı");
    return NULL;
}
