/*
 * sys_olaylar.h - SysEvents olay grubu: sistem bayraklarinin yayini
 *
 * Dokuman, tasarim kurali 1: kuyruk yayin yapmaz; bayrak yayini event group
 * ile yapilir. Bayraklarin tek yazari Safety gorevidir (F5, safety.c):
 * buton, Modbus E-STOP coil'i ve MODE_SET hep SafetyQueue / semafor
 * uzerinden ona gelir.
 *
 * Robotlar bu bitleri beklemez, her 50 ms adiminda okur: ESTOP kuruluysa
 * o adimda hareket uygulanmaz (dokuman: "sanal motor surucusu").
 *
 * Bitler (dokuman: ESTOP + YANGIN/SIZINTI/BAKIM x 3 depo):
 *   0      ESTOP
 *   1..9   depo modlari: depo d, mod m (1..3) -> bit 1 + 3d + (m - 1)
 *          (modlar.h: mod_bitleri / mod_bitlerinden)
 * E-STOP kaldirma F5'te duz Modbus komutu (TODO(F7): guvenli komut).
 */
#ifndef SYS_OLAYLAR_H
#define SYS_OLAYLAR_H

#include "FreeRTOS.h"
#include "event_groups.h"

#define SYS_OLAY_ESTOP      ((EventBits_t)1U << 0U)

/* Zamanlayicidan once, main'den (statik olay grubu). */
void sys_olaylar_init(void);

/* Gorev baglamindan; bitleri kurar / temizler (yalnizca Safety). */
void sys_olay_kur(EventBits_t bitler);
void sys_olay_temizle(EventBits_t bitler);

/* Bloklamaz; anlik bitler. */
EventBits_t sys_olaylar_oku(void);

#endif /* SYS_OLAYLAR_H */
