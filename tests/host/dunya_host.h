/*
 * dunya_host.h - PC'de butun filo: robotlar + Dispatcher + otobus
 *
 * Kartta robot gorevleri, Dispatcher gorevi ve BusRouter ayri FreeRTOS
 * gorevleridir. PC'de (host testleri, modbus_sim) ayni sira tek is
 * parcaciginda 50 ms'lik adimlarla calistirilir:
 *   1. her robot davranis_adim,
 *   2. otobus: robota giden mesaj davranis_mesaj'a, digerleri aynaya,
 *   3. dispatcher_adim (ayni anlik robot kopyasiyla),
 *   4. otobus tekrar.
 * Dispatcher'in robot uyarisi (dsp_robot_uyar; kartta task notification)
 * burada robotun davranisina hemen yazilir; robot bir sonraki adiminda
 * gorur (kartta da bir sonraki 50 ms adiminda).
 */
#ifndef DUNYA_HOST_H
#define DUNYA_HOST_H

#include <stdint.h>
#include "robot.h"
#include "davranis.h"
#include "bus.h"

typedef void (*dunya_ayna_t)(const bus_mesaj_t *m);

typedef struct
{
    robot_t    robotlar[HNG_AZAMI_ROBOT];
    davranis_t davranis[HNG_AZAMI_ROBOT];
    uint8_t    adet;
    uint32_t   tohum;
    uint32_t   simdi_ms;
    uint32_t   yonlenen;        /* robota dagitilan mesaj */
    uint32_t   aynalanan;       /* aynaya giden mesaj     */
} dunya_t;

/* Paylasilan tablolar, filo ve davranislar bastan (ayni tohum, ayni dunya). */
void dunya_kur(dunya_t *w, uint32_t tohum);

/* 50 ms. izin: 0 ise robotlar durur (E-STOP). ayna NULL olabilir. */
void dunya_adim(dunya_t *w, uint32_t izin, dunya_ayna_t ayna);

/* Testler: dsp_robot_uyar cagri sayisi ve son uyarilan robot (dunya
 * kurulmadan Dispatcher tek basina calistirildiginda da sayilir). */
uint32_t dunya_uyari_sayisi(void);
uint8_t dunya_son_uyarilan(void);

#endif /* DUNYA_HOST_H */
