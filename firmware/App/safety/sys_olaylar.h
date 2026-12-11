/*
 * sys_olaylar.h - SysEvents olay grubu: sistem bayraklarinin yayini
 *
 * Dokuman, tasarim kurali 1: kuyruk yayin yapmaz; bayrak yayini event group
 * ile yapilir. Bayraklarin sahibi Safety gorevidir (F5). F3'te Safety
 * gorevi yok: E-STOP bitini ModbusSrv kurar (coil ESTOP_ENGAGE) ve
 * robotlari uyandirmak icin otobuse E-STOP mesaji da yazar.
 *
 * Robotlar bu bitleri beklemez, her 50 ms adiminda okur: ESTOP kuruluysa
 * o adimda hareket uygulanmaz (dokuman: "sanal motor surucusu").
 *
 * Bitler (dokuman: ESTOP + YANGIN/SIZINTI/BAKIM x 3 depo):
 *   0      ESTOP
 *   1..9   depo modlari (F5)
 * F3'te kaldirma yok: E-STOP yalnizca kart resetiyle kalkar (F7: guvenli
 * komut).
 */
#ifndef SYS_OLAYLAR_H
#define SYS_OLAYLAR_H

#include "FreeRTOS.h"
#include "event_groups.h"

#define SYS_OLAY_ESTOP      ((EventBits_t)1U << 0U)

/* Zamanlayicidan once, main'den (statik olay grubu). */
void sys_olaylar_init(void);

/* Gorev baglamindan; bitleri kurar. */
void sys_olay_kur(EventBits_t bitler);

/* Bloklamaz; anlik bitler. */
EventBits_t sys_olaylar_oku(void);

#endif /* SYS_OLAYLAR_H */
