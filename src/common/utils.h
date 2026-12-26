/*
 * utils.h - Tüm modüllerin kullandığı yardımcı fonksiyonlar:
 *           zaman ölçümü, süreli bekleme, loglama ve hata denetimi.
 */
#ifndef UTILS_H
#define UTILS_H

#include <pthread.h>
#include <stdbool.h>

/* Programın başlangıç anını kaydeder. İş parçacıklarından ÖNCE çağrılmalıdır. */
void clock_start(void);

/* clock_start() çağrısından bu yana geçen süre (ms). */
double elapsed_ms(void);

/* Programın tüm iş parçacıklarıyla birlikte kullandığı işlemci süresi (ms). */
double cpu_ms(void);

/* Çağıran iş parçacığını ms milisaniye uyutur. */
void sleep_ms(long ms);

/* Ctrl+C programı öldürmesin, wait_or_interrupt() onu fark etsin diye gerekli
 * hazırlığı yapar. İş parçacıklarından ÖNCE çağrılmalıdır. */
void interrupt_init(void);

/* En fazla ms milisaniye bekler. Bu sırada Ctrl+C'ye basılırsa hemen true
 * döner. Sonrasında basılan bir Ctrl+C programı her zamanki gibi öldürür. */
bool wait_or_interrupt(long ms);

/* Süreli beklemeler CLOCK_MONOTONIC saatine bağlıdır. pthread'in varsayılanı
 * olan duvar saati (CLOCK_REALTIME) internetten ayarlanırken geri alınabilir;
 * o anda 100 ms'lik bir bekleme bir saniyeye kadar uzayabilir. */

/* cond'u, cond_wait_ms() ile kullanılmak üzere hazırlar. */
void cond_init(pthread_cond_t *cond);

/* pthread_cond_wait() gibidir ama en fazla ms milisaniye bekler. */
void cond_wait_ms(pthread_cond_t *cond, pthread_mutex_t *mutex, long ms);

/* Kilidi en fazla ms milisaniye bekler. Alırsa true döner. */
bool mutex_lock_ms(pthread_mutex_t *mutex, long ms);

/* Logların yazılacağı dosyayı açar; açılamazsa false döner. Çağrılmazsa
 * loglar ekrana yazılır. İş parçacıklarından ÖNCE çağrılmalıdır. */
bool log_open(const char *path);

/* Log dosyasını kapatır. Dosyanın tamamı yazılamadıysa false döner. */
bool log_close(void);

/* "[zaman] kimlik | mesaj" biçiminde tek bir log satırı yazar. */
void log_event(const char *who, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/* Çok satırlı hazır bir metni loga yazar. Loglar dosyaya gidiyorsa ve
 * on_screen doğruysa metni ayrıca ekranda gösterir. */
void log_text(const char *text, bool on_screen);

/* pthread fonksiyonları hata kodunu geri döndürür; rc != 0 ise programı bitirir. */
void check_rc(int rc, const char *what);

#endif
