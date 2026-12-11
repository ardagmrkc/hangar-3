/*
 * bus.h - robot otobusu mesajlari ve yonlendirme kurali
 *
 * Tasarim dokumani: robot mesajlari BusQueue'dan BusRouter'a gider;
 * BusRouter mesaji robotlarin Inbox'ina kopyalar ve TxQueue uzerinden UDP
 * 5002'ye aynalar. Kuyruklar 64 baytlik oge tasir (BusQueue 64 x 64 B,
 * Inbox[k] 8 x 64 B); bus_mesaj_t tam 64 bayttir.
 *
 * Teslim kurali (DST alanina gore; dokumanda "FF herkes, FA/FB/FC depo
 * grubu", 10-1F robotlar):
 *   FF        filodaki butun robotlar
 *   FA/FB/FC  A/B/C deposundaki robotlar
 *   10..1F    yalnizca o robot (filodaysa)
 *   00, 01    hicbir robota (PC ve cekirdek); yalnizca aynalanir
 * Her mesaj alicisindan bagimsiz olarak 5002'ye aynalanir.
 *
 * Yuk duzenleri (dokumanda verilmez; docs/icd.md'de sabit):
 *   HEARTBEAT (01), 4 bayt: durum, batarya %, ariza kodu, 0
 *   E-STOP    (7F), 1 bayt: kapsam (00 = global; dokumandaki ornek)
 */
#ifndef BUS_H
#define BUS_H

#include <stddef.h>
#include <stdint.h>
#include "frame.h"
#include "robot.h"

#define BUS_YUK_AZAMI       56U
#define BUS_CERCEVE_AZAMI   (HNG_BASLIK_BOYU + BUS_YUK_AZAMI + HNG_CRC_BOYU)  /* 70 */
#define BUS_HB_YUK_BOYU     4U
#define BUS_ESTOP_YUK_BOYU  1U
#define BUS_ESTOP_GLOBAL    0x00U
#define BUS_HB_PERIYOT_MS   100U    /* dokuman: 100 ms'de bir heartbeat */

typedef struct
{
    uint8_t  tip;           /* HNG_TIP_*                 */
    uint8_t  kaynak;        /* SRC                       */
    uint8_t  hedef;         /* DST                       */
    uint8_t  bayraklar;     /* FLAGS                     */
    uint16_t sira;          /* SEQ (gondericinin sayaci) */
    uint16_t yuk_boyu;
    uint8_t  yuk[BUS_YUK_AZAMI];
} bus_mesaj_t;

_Static_assert(sizeof(bus_mesaj_t) == 64U, "kuyruk ogesi dokumandaki gibi 64 bayt");

/* DST'ye gore alici robotlar: bit k = robot k (0 .. robot_sayisi-1). */
uint32_t bus_alicilar(uint8_t hedef, const uint8_t depolar[HNG_AZAMI_ROBOT],
                      uint8_t robot_sayisi);

/* Mesaji HANGAR cercevesine kodlar (5002 aynasi). */
cerceve_sonuc_t bus_kodla(const bus_mesaj_t *m, uint8_t *cikis, size_t cikis_boyu,
                          size_t *yazilan);

/* Robotun heartbeat'i: SRC robot, DST 01 (cekirdek). */
void bus_hb_hazirla(bus_mesaj_t *m, const robot_t *r, uint16_t sira);

/* Cekirdegin E-STOP yayini: SRC 01, DST FF, yuk 00 (global). */
void bus_estop_hazirla(bus_mesaj_t *m, uint16_t sira);

#endif /* BUS_H */
