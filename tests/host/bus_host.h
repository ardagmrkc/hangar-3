/*
 * bus_host.h - PC tarafinda bus_gonder() (firmware: bus_router.c)
 *
 * Kartta robot gorevleri ve Dispatcher mesajlarini BusQueue'ya yazar,
 * BusRouter dagitir. PC'de (testler, simulator) mesajlar bu FIFO'da birikir;
 * cagiran taraf bus_host_al() ile cekip hedefe kendisi dagitir.
 */
#ifndef BUS_HOST_H
#define BUS_HOST_H

#include <stdint.h>
#include "bus.h"

#define BUS_HOST_KUYRUK     256U

void     bus_host_temizle(void);
uint32_t bus_host_al(bus_mesaj_t *m);     /* 1: mesaj alindi */
uint32_t bus_host_adet(void);
uint32_t bus_host_dusen(void);            /* kuyruk dolu oldugu icin atilan */

#endif /* BUS_HOST_H */
