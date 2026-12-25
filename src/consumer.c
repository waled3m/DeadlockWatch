/*
 * consumer.c - Tüketici iş parçacığı: tampondan veri alır ve işler.
 *              Çıktısı varsa (B>C3>A) işlediği veriyi o tampona ekler.
 */
#include "common/utils.h"
#include "worker.h"

void *consumer_run(void *arg)
{
    Worker *self = arg;
    int item;

    while (buffer_get(self->input, &item, self->id)) {
        self->taken_count++;
        self->taken_sum += item;

        /* Hesaplamayı simüle et. Kilit tutulmadığı için diğer iş
         * parçacıkları bu sırada tamponu kullanabilir. */
        sleep_ms(self->interval_ms);

        if (self->output == NULL)
            continue; /* Yalnızca tüketici: öğenin yolu burada biter */

        /* Değer değiştirilmez; böylece bir öğenin P3 -> B -> C3 -> A yolu
         * logda aynı sayı aranarak izlenebilir. */
        if (!buffer_put(self->output, item, self->id))
            break; /* Süre doldu: eldeki öğe aktarılamadı */

        self->added_count++;
        self->added_sum += item;
    }

    log_event(self->id, "sonlandı");
    return NULL;
}
