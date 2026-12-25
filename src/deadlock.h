/*
 * deadlock.h - Kilitlenme (deadlock) tespit modülü.
 *
 * İki bölümden oluşur: buffer.c kilit ve bekleme olaylarını bildirir, tespit
 * iş parçacığı da bu bilgiyi düzenli aralıklarla inceler.
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "worker.h"

/* ---- Tespit iş parçacığı (main.c kullanır) ------------------------------ */

/* Tespiti başlatır. Tüm iş parçacıkları başlatıldıktan SONRA çağrılmalıdır. */
void detector_start(const Buffer *buffers, int buffer_count, Worker *workers,
                    int worker_count);

/* Süre doldu: tespiti bitirir ve bekleyen herkesin vazgeçmesini sağlar. */
void detector_stop(void);

/* Bulunan kilitlenme sayısı. detector_stop() sonrasında çağrılmalıdır. */
int detector_count(void);

/* ---- Durum bildirimleri (buffer.c kullanır) ----------------------------- */

/* w, b tamponunda reason nedeniyle beklemeye başlıyor. */
void track_wait(Worker *w, WaitState reason, Buffer *b);

/* w, b tamponunun kilidini aldı; artık beklemiyor. */
void track_acquired(Worker *w, Buffer *b);

/* b tamponunun kilidi bırakılmak üzere. */
void track_released(Buffer *b);

/* b tamponundaki öğe sayısını değiştirir. Sayı hem tampon kilidi hem de
 * state_lock tutulurken yazılır; bu yüzden tespit iş parçacığı onu tampon
 * kilidini almadan (yani kendisi bloke olmadan) okuyabilir. */
void track_count(Buffer *b, int change);

/* w beklemeyi bırakmalı mı? Süre dolduysa ya da kurban seçildiyse true. */
bool track_must_quit(const Worker *w);

/* w beklemekten vazgeçti. */
void track_gave_up(Worker *w);

#endif
