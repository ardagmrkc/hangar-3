/*
 * dunya_host.h - PC'de butun filo: robotlar + Dispatcher + otobus
 *
 * Kartta robot gorevleri, Dispatcher gorevi ve BusRouter ayri FreeRTOS
 * gorevleridir. PC'de (host testleri, modbus_sim) ayni sira tek is
 * parcaciginda KIN_ADIM_MS'lik (2 ms) adimlarla calistirilir:
 *   1. her robot davranis_adim,
 *   2. otobus: robota giden mesaj davranis_mesaj'a, digerleri aynaya,
 *   3. dispatcher_adim (ayni anlik robot kopyasiyla), kartta oldugu gibi
 *      DSP_PERIYOT_MS'de (50 ms) bir,
 *   4. otobus tekrar.
 * F5: depo modlari (kartta Safety -> SysEvents) dunya_t.depo_modu'dadir;
 * robotun efektif yetenegi kartta oldugu gibi caps & caps_override &
 * mode_mask ile hesaplanir, modlar davranisa ve Dispatcher'a verilir.
 * Dispatcher'in robot uyarisi (dsp_robot_uyar; kartta task notification)
 * burada robotun davranisina hemen yazilir; robot bir sonraki adiminda
 * gorur (kartta da bir sonraki 50 ms adiminda).
 * F6: Dispatcher kartta oldugu gibi filonun "gorunen" kopyasini alir: COMM
 * arizasindaki robotun kaydi donar (robot filo kaydini yazmaz) ve
 * heartbeat'i kesilir (kartta 100 ms'de bir; burada da).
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
    uint8_t    depo_modu[HNG_DEPO_SAYISI];  /* HNG_MOD_* (F5)      */
    robot_t    gorunen[HNG_AZAMI_ROBOT];    /* F6: Dispatcher'in gordugu (filo tablosu) */
    uint32_t   son_hb_ms[HNG_AZAMI_ROBOT];  /* F6: son heartbeat   */
    uint8_t    hb_sayac;        /* 0 .. HB adimi - 1                    */
    uint8_t    dsp_sayac;       /* 0 .. DSP_PERIYOT_MS / KIN_ADIM_MS - 1 */
} dunya_t;

/* Paylasilan tablolar, filo ve davranislar bastan (ayni tohum, ayni dunya). */
void dunya_kur(dunya_t *w, uint32_t tohum);

/* KIN_ADIM_MS (2 ms). izin: 0 ise robotlar durur (E-STOP). ayna NULL olabilir. */
void dunya_adim(dunya_t *w, uint32_t izin, dunya_ayna_t ayna);

/* F6: robot k'ye ariza (HNG_ARIZA_*) ya da onarim (HNG_ARIZA_YOK). Kartta
 * robot_ariza_iste; burada hemen uygulanir. */
void dunya_ariza(dunya_t *w, uint8_t k, uint8_t kod);

/* Testler: dsp_robot_uyar cagri sayisi ve son uyarilan robot (dunya
 * kurulmadan Dispatcher tek basina calistirildiginda da sayilir). */
uint32_t dunya_uyari_sayisi(void);
uint8_t dunya_son_uyarilan(void);

#endif /* DUNYA_HOST_H */
