/*
 * robot.h - robot kaydi ve dunya modeli sabitleri
 *
 * Kaynak: tasarim dokumani "Dunya modeli: depolar, konum, robotlar, modlar".
 * Her konum tek global cercevede, milimetre cinsinden int32 x, y, z'dir.
 * Float kullanilmaz: tamsayi aritmetigi deterministiktir ve Modbus
 * register'larina dogrudan sigar.
 */
#ifndef ROBOT_H
#define ROBOT_H

#include <stdint.h>
#include "hangar_types.h"

#define HNG_AZAMI_ROBOT         16U     /* dugum 0x10 .. 0x1F */
#define HNG_ASGARI_ROBOT        12U     /* HNG-F-01: 12-16 robotluk filo */
/* F6: filonun son uc kimligi servis robotlaridir (depo basina bir, kendi
 * park yerinde); isletme robotu en fazla 16 - 3 = 13 (README, F6). */
#define HNG_SERVIS_ROBOT_SAYISI 3U

/* Depo yerlesimi (F4): uc bitisik 25 m x 25 m depo, hucre 2500 mm;
 * bkz. harita.h. */

typedef struct
{
    int32_t x_mm;
    int32_t y_mm;
    int32_t z_mm;
} pos_t;

/* Dokumandaki robot kaydi (alan adlari dokumanla ayni). */
typedef struct
{
    uint8_t  id;            /* 0x10..0x1F                                   */
    uint8_t  type;          /* HNG_ROBOT_*                                  */
    uint8_t  depot;         /* HNG_DEPO_*                                   */
    uint8_t  state;         /* HNG_RDURUM_*                                 */
    uint16_t caps;          /* fabrika yetenekleri (HNG_CAP_*)              */
    uint16_t caps_override; /* arayuz maskesi, varsayilan 0xFFFF            */
    pos_t    pos;
    int16_t  vx, vy, vz;    /* mm/s                                         */
    uint8_t  battery_pct;
    uint8_t  fault_code;
    uint16_t job_id;        /* 0 = bosta                                    */
    uint16_t job_epoch;     /* fencing token (ariza devri)                  */
    uint16_t pkg_id;        /* tasinan urun (0 yok); F4                     */
    uint16_t hedef_dugum;   /* gidilen hucre (0xFFFF yok); F4, GUI icin     */
    uint32_t last_hb_us;
} robot_t;

#endif /* ROBOT_H */
