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

/* Depo izgarasi: 6 x 6 hucre, hucre 4000 mm, depo 24 m x 24 m.
 * Depo orijinleri A (0, 0), B (40 000, 0), C (80 000, 0) mm. */
#define HNG_IZGARA_KENAR        6U
#define HNG_HUCRE_MM            4000
#define HNG_DEPO_ARALIGI_MM     40000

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
    uint32_t last_hb_us;
} robot_t;

#endif /* ROBOT_H */
