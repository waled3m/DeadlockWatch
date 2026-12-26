/*
 * consumer.c - Tüketici iş parçacığı: tampondan veri alır ve işler.
 *              Çıktısı varsa (B>C3>A) işlediği veriyi o tampona ekler.
 */
#include "common/utils.h"
#include "deadlock.h"
#include "worker.h"

/* Girdi tamponundan bir öğe alır. Doğru tasarımda kilit öğe alınınca hemen
 * bırakılır (ONE_LOCK). Kilitlenme deneylerinde ise öğe işlenirken de
 * tutulur: HOLD_INPUT'ta yalnızca girdinin, FIXED_ORDER'da ikisinin kilidi. */
static bool take_item(Worker *self, int *item)
{
    bool taken = false;

    switch (self->plan) {
    case ONE_LOCK:
        taken = buffer_get(self->input, item, self);
        break;
    case HOLD_INPUT:
        taken = buffer_get_and_hold(self->input, item, self);
        break;
    case FIXED_ORDER:
        taken = buffer_get_in_order(self->input, self->output, item, self);
        break;
    }
    if (taken) {
        self->taken_count++;
        self->taken_sum += *item;
    }
    return taken;
}

/* İşlenen öğeyi çıktı tamponuna ekler. Değer değiştirilmez; böylece bir
 * öğenin P3 -> B -> C3 -> A yolu logda aynı sayı aranarak izlenebilir. */
static void pass_item(Worker *self, int item)
{
    bool passed = false;

    switch (self->plan) {
    case ONE_LOCK:
        passed = buffer_put(self->output, item, self);
        break;
    case HOLD_INPUT:
        passed = buffer_put(self->output, item, self);
        buffer_unlock(self->input, self);

        /* Kilitlenmeyi çözmek için kurban seçildiyse girdi kilidini bırakması
         * yeterlidir. Öğe hâlâ elindedir; bu kez kilit tutmadan yeniden dener
         * ve hiçbir şey kaybolmaz. */
        if (!passed)
            passed = buffer_put(self->output, item, self);
        break;
    case FIXED_ORDER:
        /* Çıktı doluysa yer beklenecek. Girdi kilidi önce bırakılır; yoksa
         * yeri açacak olan onu bekler ve döngü geri gelirdi. */
        buffer_unlock(self->input, self);
        passed = buffer_put_held(self->output, item, self);
        break;
    }

    if (passed) {
        self->added_count++;
        self->added_sum += item;
    } else {
        log_event(self->id, "%d öğesinden vazgeçti", item);
        if (!track_must_quit(self))
            self->lost_count++; /* Süre dolduğu için değil, kurban olduğu için */
    }
}

void *consumer_run(void *arg)
{
    Worker *self = arg;
    int item;

    while (take_item(self, &item)) {
        /* Hesaplamayı simüle et. */
        worker_sleep(self, self->interval_ms);

        /* Çıktısı olmayan tüketicide öğenin yolu burada biter. */
        if (self->output != NULL)
            pass_item(self, item);
    }

    log_event(self->id, "sonlandı");
    return NULL;
}
