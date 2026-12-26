/*
 * worker.c - Üretici ve tüketici iş parçacıklarının ortak işlevi.
 */
#include "worker.h"

#include "common/utils.h"
#include "deadlock.h"

#define SLEEP_SLICE_MS 100

void worker_sleep(const Worker *self, long ms)
{
    /* Uzun bir uyku dilimlere bölünür. Bölünmeseydi program, süre dolduğunda
     * örneğin bir dakikalık uykunun bitmesini beklemek zorunda kalırdı. */
    for (; ms > SLEEP_SLICE_MS; ms -= SLEEP_SLICE_MS) {
        sleep_ms(SLEEP_SLICE_MS);
        if (track_must_quit(self))
            return;
    }
    sleep_ms(ms);
}
