/*
 * utils.c - Yardımcı fonksiyonların gerçekleştirimi.
 */
#define _GNU_SOURCE /* pthread_mutex_clocklock() için */
#include "common/utils.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Bir kilidi CLOCK_MONOTONIC saatine göre süreli bekleyebilen fonksiyon glibc
 * 2.30 ile geldi. ThreadSanitizer (make tsan) onu tanımaz ve olmayan hatalar
 * bildirir. Eski sistemlerde ve o derlemede eski fonksiyon kullanılır. */
#if defined(__GLIBC__) && !defined(__SANITIZE_THREAD__)
#if __GLIBC_PREREQ(2, 30)
#define HAVE_CLOCKLOCK
#endif
#endif

static struct timespec start_time;
static sigset_t stop_signals;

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

double cpu_ms(void)
{
    /* Bu saat yalnızca program işlemcide çalışırken ilerler. */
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

void interrupt_init(void)
{
    /* Engellenen sinyal kaybolmaz, sigtimedwait() onu alana kadar bekler.
     * Engel, sonradan başlatılan iş parçacıklarına da geçer. */
    sigemptyset(&stop_signals);
    sigaddset(&stop_signals, SIGINT);  /* Ctrl+C */
    sigaddset(&stop_signals, SIGTERM); /* kill, timeout */
    check_rc(pthread_sigmask(SIG_BLOCK, &stop_signals, NULL),
             "sinyal engelleme");
}

bool wait_or_interrupt(long ms)
{
    double end = elapsed_ms() + (double)ms;
    bool interrupted = false;

    while (!interrupted && elapsed_ms() < end) {
        long left = (long)(end - elapsed_ms()) + 1;
        struct timespec ts = { left / 1000, (left % 1000) * 1000000L };
        interrupted = sigtimedwait(&stop_signals, NULL, &ts) > 0;
    }
    check_rc(pthread_sigmask(SIG_UNBLOCK, &stop_signals, NULL),
             "sinyal engelini kaldırma");
    return interrupted;
}

/* Verilen saate göre şu andan ms milisaniye sonrası. */
static struct timespec time_after_ms(clockid_t clock, long ms)
{
    struct timespec ts;

    clock_gettime(clock, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

void cond_init(pthread_cond_t *cond)
{
    pthread_condattr_t attr;

    check_rc(pthread_condattr_init(&attr), "koşul özelliği oluşturma");
    check_rc(pthread_condattr_setclock(&attr, CLOCK_MONOTONIC), "saat seçme");
    check_rc(pthread_cond_init(cond, &attr), "koşul oluşturma");
    check_rc(pthread_condattr_destroy(&attr), "koşul özelliği silme");
}

void cond_wait_ms(pthread_cond_t *cond, pthread_mutex_t *mutex, long ms)
{
    struct timespec limit = time_after_ms(CLOCK_MONOTONIC, ms);
    int rc = pthread_cond_timedwait(cond, mutex, &limit);
    if (rc != ETIMEDOUT)
        check_rc(rc, "koşul bekleme");
}

bool mutex_lock_ms(pthread_mutex_t *mutex, long ms)
{
#ifdef HAVE_CLOCKLOCK
    struct timespec limit = time_after_ms(CLOCK_MONOTONIC, ms);
    int rc = pthread_mutex_clocklock(mutex, CLOCK_MONOTONIC, &limit);
#else
    struct timespec limit = time_after_ms(CLOCK_REALTIME, ms);
    int rc = pthread_mutex_timedlock(mutex, &limit);
#endif
    if (rc == ETIMEDOUT)
        return false;
    check_rc(rc, "süreli kilit alma");
    return true;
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
