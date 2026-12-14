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
 * F6 dinleyiciler (CAN'daki kabul filtresi gibi): otobus ortak hattir;
 * SERVIS tipindeki robotlar DST'den bagimsiz olarak HEARTBEAT,
 * FAULT_REPORT ve SERVIS mesajlarinin hepsini alir (bus_dinleyenler).
 * Boylece hangi robotun bozuldugunu (FAULT_REPORT, heartbeat'teki ariza
 * kodu) ya da sustugunu (heartbeat gelmiyor) hatti dinleyerek anlarlar.
 *
 * Yuk duzenleri (dokumanda verilmez; docs/icd.md'de sabit):
 *   HEARTBEAT (01), 6 bayt: durum, batarya %, ariza kodu, 0, dugum u16
 *                (F6: dugum, dinleyen servis robotu sessiz robotun yerini
 *                bilsin diye)
 *   E-STOP    (7F), 1 bayt: kapsam (00 = global; dokumandaki ornek)
 * F4 is mesajlari (16 bit alanlar big-endian):
 *   TASK_ASSIGN  (20) 01 -> robot, 22 bayt: is, epoch, tur, oncelik, urun,
 *                kaynak dugum, hedef dugum, kaynak z, hedef z, siparis,
 *                req_caps, km
 *   TASK_ACK     (21) robot -> 01, 6 bayt: is, epoch, kabul (1/0), neden
 *   TASK_DONE    (22) robot -> 01, 7 bayt: is, epoch, sonuc, urun
 *   PROGRESS     (23) robot -> 01, 9 bayt: is, epoch, adim, islem, dugum,
 *                batarya
 *   MOVE_PKG     (30) robot -> 01, 7 bayt: urun, eylem (1 al, 2 birak),
 *                dugum, z
 *   INVENTORY    (60) -> 01, 5 bayt: urun, olay, dugum
 *   ORDER_STATUS (11) 01 -> 00, 11 bayt: siparis, durum, adim, neden,
 *                kargo, urun, is, sku
 *   ORDER_NEW    (10) ModbusSrv -> Dispatcher (CmdQueue, kabloya cikmaz),
 *                4 bayt: komut, sku, km
 */
#ifndef BUS_H
#define BUS_H

#include <stddef.h>
#include <stdint.h>
#include "frame.h"
#include "robot.h"

#define BUS_YUK_AZAMI       56U
#define BUS_CERCEVE_AZAMI   (HNG_BASLIK_BOYU + BUS_YUK_AZAMI + HNG_CRC_BOYU)  /* 70 */
#define BUS_HB_YUK_BOYU     6U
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

/* F6: dinleyici servis robotlarinin kabul filtresi. tip HEARTBEAT,
 * FAULT_REPORT ya da SERVIS ise tipi HNG_ROBOT_SERVIS olan robotlar
 * (gonderen haric) alir; bit k = robot k. */
uint32_t bus_dinleyenler(uint8_t tip, uint8_t kaynak, const uint8_t tipler[HNG_AZAMI_ROBOT],
                         uint8_t robot_sayisi);

/* Mesaji HANGAR cercevesine kodlar (5002 aynasi). */
cerceve_sonuc_t bus_kodla(const bus_mesaj_t *m, uint8_t *cikis, size_t cikis_boyu,
                          size_t *yazilan);

/* Robotun heartbeat'i: SRC robot, DST 01 (cekirdek); dugum robotun hucresi. */
void bus_hb_hazirla(bus_mesaj_t *m, const robot_t *r, uint16_t dugum, uint16_t sira);

/* Cekirdegin E-STOP yayini: SRC 01, DST FF, yuk 00 (global). */
void bus_estop_hazirla(bus_mesaj_t *m, uint16_t sira);

/* ---- F4: is mesajlari --------------------------------------------------- */

#define BUS_GOREV_YUK_BOYU      22U
/* F6 FAULT_REPORT (robot -> 01): kod u8 (HNG_ARIZA_*, 0: onarildi),
 * batarya u8, is u16, epoch u16, urun u16, dugum u16. */
#define BUS_ARIZA_YUK_BOYU      10U
/* F6 SERVIS (servis robotu -> arizali robot; dinleyiciler de alir): islem
 * u8 (HNG_SERVIS_*), robot u8 (arizali), kod u8 (HNG_ARIZA_*), rsv u8,
 * dugum u16 (servis robotunun hucresi). */
#define BUS_SERVIS_YUK_BOYU     6U

#define BUS_MOVE_AL             1U
#define BUS_MOVE_BIRAK          2U

#define BUS_ENV_BOZUK_BILDIRIM  1U  /* tarayan robot bozuk urun gordu  */
#define BUS_ENV_GIRIS           2U  /* kapiya urun geldi               */
#define BUS_ENV_SEVK_ARDA       3U
#define BUS_ENV_SEVK_BASKA      4U
#define BUS_ENV_IADE            5U
#define BUS_ENV_KONTROL_BOZUK   6U  /* kontrol istasyonu bozuk buldu   */

typedef struct
{
    uint16_t is_id;
    uint16_t epoch;
    uint8_t  tur;
    uint8_t  oncelik;
    uint16_t urun;
    uint16_t kaynak;        /* dugum */
    uint16_t hedef;         /* dugum */
    int16_t  kaynak_z;
    int16_t  hedef_z;
    uint16_t siparis;
    uint16_t req_caps;
    uint16_t km;
} bus_gorev_t;

/* Bos mesaj: tip, SRC, DST, SEQ; yuk sonradan bus_ekle8/16 ile eklenir. */
void bus_mesaj_baslat(bus_mesaj_t *m, uint8_t tip, uint8_t kaynak, uint8_t hedef,
                      uint16_t sira);

/* Yukun sonuna ekler; BUS_YUK_AZAMI asilirsa eklemez. */
void bus_ekle8(bus_mesaj_t *m, uint8_t deger);
void bus_ekle16(bus_mesaj_t *m, uint16_t deger);

/* Yukten okur; ofset yukun disindaysa 0. */
uint8_t  bus_oku8(const bus_mesaj_t *m, uint16_t ofs);
uint16_t bus_oku16(const bus_mesaj_t *m, uint16_t ofs);

/* TASK_ASSIGN: SRC 01, DST robot. */
void bus_gorev_kodla(bus_mesaj_t *m, uint8_t robot, uint16_t sira, const bus_gorev_t *g);

/* 1: m gecerli bir TASK_ASSIGN (tip ve yuk boyu dogru). */
uint32_t bus_gorev_coz(const bus_mesaj_t *m, bus_gorev_t *g);

#endif /* BUS_H */
