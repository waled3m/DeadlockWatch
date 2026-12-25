/*
 * producer.c - Üretici iş parçacığı: belirli aralıklarla tamsayı üretir.
 */
#include "common/utils.h"
#include "worker.h"

void *producer_run(void *arg)
{
    Worker *self = arg;

    for (int seq = 1;; seq++) {
        /* Üretim süresi kilit DIŞINDA geçer; diğerleri boşuna beklemez. */
        sleep_ms(self->interval_ms);

        /* Değer, üreticiyi de gösterir: dosyadaki 2. üreticinin 5. öğesi
         * 2000005 olur. */
        int item = self->number * 1000000 + seq;
        if (!buffer_put(self->output, item, self->id))
            break; /* Tampon kapandı: süre doldu */

        self->added_count++;
        self->added_sum += item;
    }

    log_event(self->id, "sonlandı");
    return NULL;
}
