/*
 * bus_router.h - BusRouter gorevi: robot otobusu (oncelik 7, yigin 384)
 *
 * Robotlar ve cekirdek otobus mesajlarini BusQueue'ya (64 x 64 B)
 * bloklamadan yazar (bus_gonder). BusRouter her mesaji:
 *  - DST'ye gore alici robotlarin inbox'larina kopyalar (bus_alicilar):
 *    FF butun robotlar, FA/FB/FC o depodakiler, 10..1F o robot, 00/01
 *    hicbir robot. Dokuman "her mesaji tum inbox'lara" der; robotlarin
 *    10 Hz heartbeat'leri (DST 01) 16 inbox'u doldurup her robotu saniyede
 *    160 kez uyandirmasin diye teslim DST'ye gore yapilir (docs/icd.md).
 *  - HEARTBEAT (DST 01) ise gonderen robotun heartbeat zamanini kaydeder
 *    (HB_AGE register'i; F6'da HbTimer zaman asimi tespiti),
 *  - cerceveye kodlayip TxQueue uzerinden UDP 5002 yayinina aynalar.
 */
#ifndef BUS_ROUTER_H
#define BUS_ROUTER_H

#include <stdint.h>
#include "bus.h"

#define BUS_KUYRUK_DERINLIGI    64U

/* Debugger'da (Live Watch) izlemek icin. Yalnizca BusRouter yazar. */
typedef struct
{
    uint32_t alinan;        /* BusQueue'dan alinan mesaj               */
    uint32_t heartbeat;     /* kaydedilen robot heartbeat'i            */
    uint32_t teslim;        /* inbox'a konan kopya                     */
    uint32_t inbox_dolu;    /* inbox dolu: kopya atildi                */
    uint32_t ayna_dusen;    /* TxQueue dolu: 5002 aynasi atildi        */
    uint32_t en_az_yigin;   /* kelime                                  */
} bus_durumu_t;

extern bus_durumu_t g_bus;

/* Gorevi ve BusQueue'yu statik olusturur; main'den, zamanlayicidan once. */
void bus_router_init(void);

/* Bloklamaz; her gorevden cagrilabilir. Dondurur: 1 kuyruga kondu, 0 kuyruk
 * dolu (cagiran sayar). */
uint32_t bus_gonder(const bus_mesaj_t *m);

#endif /* BUS_ROUTER_H */
