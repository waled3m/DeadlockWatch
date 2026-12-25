/*
 * consumer.c - Tüketici iş parçacığı: tampondan veri alır ve işler.
 *              Çıktısı varsa (B>C3>A) işlediği veriyi o tampona ekler.
 */
#include "common/utils.h"
#include "worker.h"

/* Vazgeçen iş parçacığı yeniden denemeden önce bu kadar bekler. Beklemeseydi
 * bıraktığı kilidi hemen geri alabilir ve aynı kilitlenme tekrarlanırdı. */
#define RETRY_DELAY_MS 10

/* Girdi tamponundan bir öğe alır. Doğru tasarımda kilit öğe alınınca hemen
 * bırakılır; hold_input açıksa ("tut ve bekle" deneyi) bırakılmaz. */
static bool take_item(Worker *self, int *item)
{
    bool taken = self->hold_input
                     ? buffer_get_and_hold(self->input, item, self)
                     : buffer_get(self->input, item, self);
    if (taken) {
        self->taken_count++;
        self->taken_sum += *item;
    }
    return taken;
}

/* İşlenen öğeyi çıktı tamponuna ekler. Değer değiştirilmez; böylece bir
 * öğenin P3 -> B -> C3 -> A yolu logda aynı sayı aranarak izlenebilir. */
static bool pass_item(Worker *self, int item)
{
    if (!buffer_put(self->output, item, self)) {
        log_event(self->id, "%d öğesinden vazgeçti", item);
        return false;
    }
    self->added_count++;
    self->added_sum += item;
    return true;
}

void *consumer_run(void *arg)
{
    Worker *self = arg;
    int item;

    while (take_item(self, &item)) {
        /* Hesaplamayı simüle et. */
        sleep_ms(self->interval_ms);

        if (self->output == NULL)
            continue; /* Yalnızca tüketici: öğenin yolu burada biter */

        bool passed = pass_item(self, item);
        if (self->hold_input)
            buffer_unlock(self->input, self);
        if (!passed)
            sleep_ms(RETRY_DELAY_MS);
    }

    log_event(self->id, "sonlandı");
    return NULL;
}
