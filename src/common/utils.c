/*
 * utils.c - Yardımcı fonksiyonların gerçekleştirimi.
 */
#include "common/utils.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static struct timespec start_time;

/* Log satırlarının birbirine karışmasını önleyen kilit. */
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

/* NULL ise loglar ekrana (stdout) yazılır. */
static FILE *log_file = NULL;

/* Log, tampon kilitleri tutulurken yazılır; yavaş bir disk herkesi bekletir.
 * Bu alan sayesinde diske her 4 KB yerine her 64 KB'de bir gidilir. */
static char log_buffer[64 * 1024];

void clock_start(void)
{
    /* CLOCK_MONOTONIC, sistem saati değiştirilse bile geri gitmez. */
    clock_gettime(CLOCK_MONOTONIC, &start_time);
}

double elapsed_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - start_time.tv_sec) * 1000.0 +
           (double)(now.tv_nsec - start_time.tv_nsec) / 1e6;
}

double cpu_time_ms(void)
{
    struct timespec used;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &used);
    return (double)used.tv_sec * 1000.0 + (double)used.tv_nsec / 1e6;
}

void sleep_ms(long ms)
{
    /* sleep() yalnızca tam saniye kabul eder; ms için nanosleep() gerekir. */
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };

    /* Uyku bir sinyalle kesilirse kalan süre kadar uyumaya devam et. */
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR)
        ;
}

struct timespec time_after_ms(long ms)
{
    struct timespec ts;

    /* pthread'in süreli beklemeleri varsayılan olarak bu saati kullanır. */
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

void check_rc(int rc, const char *what)
{
    if (rc != 0) {
        fprintf(stderr, "HATA: %s: %s\n", what, strerror(rc));
        exit(EXIT_FAILURE);
    }
}

bool log_open(const char *path)
{
    log_file = fopen(path, "w");
    if (log_file == NULL)
        return false;
    setvbuf(log_file, log_buffer, _IOFBF, sizeof log_buffer);
    return true;
}

bool log_close(void)
{
    if (log_file == NULL)
        return true;

    /* Disk dolarsa hata, yazarken ya da kapatırken ortaya çıkabilir. */
    bool ok = !ferror(log_file);
    if (fclose(log_file) != 0)
        ok = false;
    log_file = NULL;
    return ok;
}

void log_event(const char *who, const char *fmt, ...)
{
    FILE *out = log_file != NULL ? log_file : stdout;
    va_list args;
    va_start(args, fmt);

    check_rc(pthread_mutex_lock(&log_lock), "log kilidi alma");
    fprintf(out, "[%10.3f ms] %-4s | ", elapsed_ms(), who);
    vfprintf(out, fmt, args);
    fputc('\n', out);
    check_rc(pthread_mutex_unlock(&log_lock), "log kilidi bırakma");

    va_end(args);
}

void log_text(const char *text, bool on_screen)
{
    check_rc(pthread_mutex_lock(&log_lock), "log kilidi alma");
    fputs(text, log_file != NULL ? log_file : stdout);
    if (log_file != NULL && on_screen) {
        fputs(text, stdout);
        fflush(stdout);
    }
    check_rc(pthread_mutex_unlock(&log_lock), "log kilidi bırakma");
}
