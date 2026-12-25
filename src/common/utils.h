/*
 * utils.h - Tüm modüllerin kullandığı yardımcı fonksiyonlar:
 *           zaman ölçümü, milisaniyelik uyku, loglama ve hata denetimi.
 */
#ifndef UTILS_H
#define UTILS_H

#include <stdbool.h>

/* Programın başlangıç anını kaydeder. İş parçacıklarından ÖNCE çağrılmalıdır. */
void clock_start(void);

/* clock_start() çağrısından bu yana geçen süre (ms). */
double elapsed_ms(void);

/* Çağıran iş parçacığını ms milisaniye uyutur. */
void sleep_ms(long ms);

/* Logların yazılacağı dosyayı açar; açılamazsa false döner. Çağrılmazsa
 * loglar ekrana yazılır. İş parçacıklarından ÖNCE çağrılmalıdır. */
bool log_open(const char *path);

/* Log dosyasını kapatır. Dosyanın tamamı yazılamadıysa false döner. */
bool log_close(void);

/* "[zaman] kimlik | mesaj" biçiminde tek bir log satırı yazar. */
void log_event(const char *who, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/* pthread fonksiyonları hata kodunu geri döndürür; rc != 0 ise programı bitirir. */
void check_rc(int rc, const char *what);

#endif
