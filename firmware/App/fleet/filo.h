/*
 * filo.h - robot tablosunun sahibi (firmware)
 *
 * F2: filo acilista fleet_gen ile uretilir ve sabit kalir. F3'te robot
 * gorevleri kendi kayitlarini gunceller; okuyanlar (ModbusSrv, NetTx) her
 * robotun kaydini kisa bir kritik bolumde kopyalar (dokuman, "Robot tablosu
 * okumasi": 26 bayt, < 1 us).
 */
#ifndef FILO_H
#define FILO_H

#include <stdint.h>
#include "robot.h"

/* Zamanlayicidan once, main'den. tohum 0 ise donanim RNG'den tohum alinir
 * (RNG once ag_init ile acilmis olmali). */
void filo_baslat(uint32_t tohum);

/* Filonun anlik kopyasi; robot sayisini dondurur. */
uint8_t filo_kopyala(robot_t hedef[HNG_AZAMI_ROBOT]);

/* Filoyu ureten tohum (tekrar uretmek icin; Live Watch'ta da gorunur). */
uint32_t filo_tohumu(void);

#endif /* FILO_H */
