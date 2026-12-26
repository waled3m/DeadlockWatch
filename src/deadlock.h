/*
 * deadlock.h - Kilitlenme (deadlock) tespit modülü.
 *
 * İki bölümden oluşur: buffer.c kilit ve bekleme olaylarını bildirir, tespit
 * iş parçacığı da bu bilgiyi düzenli aralıklarla inceler. Aynı bildirimlerden
 * performans ölçümü için bekleme süreleri de toplanır.
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "worker.h"

/* ---- Tespit iş parçacığı (main.c kullanır) ------------------------------ */

/* Her interval_ms milisaniyede bir denetim yapan iş parçacığını başlatır. Tüm
 * üretici ve tüketiciler başlatıldıktan SONRA çağrılmalıdır. recover yanlışsa
 * kilitlenme yalnızca bildirilir, çözülmez. */
void detector_start(Buffer *buffers, int buffer_count, Worker *workers,
                    int worker_count, long interval_ms, bool recover);

/* Süre doldu: tespiti bitirir ve bekleyen herkesin vazgeçmesini sağlar. */
void detector_stop(void);

/* Bulunan kilitlenme sayısı ve bir kilitlenmenin oluştuktan ortalama ne kadar
 * sonra fark edildiği. detector_stop() sonrasında çağrılmalıdır. */
int detector_count(void);
double detector_average_delay_ms(void);

/* ---- Durum bildirimleri (buffer.c kullanır) ----------------------------- */

/* w, b tamponunda reason nedeniyle beklemeye başlıyor. */
void track_wait(Worker *w, WaitState reason, Buffer *b);

/* w, b tamponunun kilidini aldı; artık beklemiyor. */
void track_acquired(Worker *w, Buffer *b);

/* b tamponunun kilidi bırakılmak üzere. */
void track_released(Buffer *b);

/* b tamponundaki öğe sayısını değiştirir. Sayı hem tampon kilidi hem de
 * state_lock tutulurken yazılır; bu yüzden tespit iş parçacığı onu tampon
 * kilidini almadan (yani kendisi bloke olmadan) okuyabilir. Ortalama doluluk
 * için sayının ne kadar süre geçerli kaldığı da burada toplanır. */
void track_count(Buffer *b, int change);

/* w beklemeyi bırakmalı mı? Süre dolduysa ya da kurban seçildiyse true. */
bool track_must_quit(const Worker *w);

/* w beklemekten vazgeçti. */
void track_gave_up(Worker *w);

#endif
