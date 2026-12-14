/*
 * modlar.h - Depo modlari, yetenek maskeleri ve Safety komutlari (F5)
 *
 * Kaynak: tasarim dokumani "Dunya modeli" (mod tablosu, eff_caps) ve
 * "Yetenek bagimliliklari" (HNG-F-05).
 *
 *   eff_caps = robot.caps & robot.caps_override & mode_mask[depot_mode[robot.depot]]
 *
 *   Mod      Izin verilen yetenekler           Davranis
 *   NORMAL   hepsi                             -
 *   YANGIN   MOVE, SCAN, DETECT                tasiyicilar paketi bulundugu
 *                                              hucreye birakip cikisa gider
 *   SIZINTI  yalnizca HAZMAT robotlarinda hepsi digerleri yerinde durur
 *   BAKIM    hicbiri                           depoya gorev atanmaz, robotlar
 *                                              baska depoya gecemez
 *   E-STOP   global                            hareket yok (motion_enable = 0)
 *
 * Yetenek bagimliliklari: CARRY -> MOVE, HEAVY -> CARRY, HAZMAT -> CARRY.
 * Bu kurali bozan CAPS_OVERRIDE maskesi reddedilir (NACK) ve loglanir.
 * Kural maskeye uygulanir: fabrika yetenekleri dokumandaki tip tablosundan
 * gelir (YUKLEYICI CARRY | LOAD, MOVE'suz: rampadaki sabit istasyon; ICD'deki
 * "dokuman tutarsizligi" notu boylece kapandi).
 *
 * SysEvents bitleri (9 bit): depo d (A 0, B 1, C 2) icin mod m (1..3):
 * bit 1 + 3d + (m - 1). Bit 0 ESTOP'tur (sys_olaylar.h). NORMAL bit kurmaz.
 *
 * Modul saf C'dir (PC'de test edilir); Safety gorevi safety.c'de.
 */
#ifndef MODLAR_H
#define MODLAR_H

#include <stdbool.h>
#include <stdint.h>
#include "hangar_types.h"
#include "robot.h"

#define MOD_SAYISI              4U
#define MOD_BIT_ILK             1U
#define MOD_BIT_MASKE           (0x1FFUL << MOD_BIT_ILK)   /* bit 1..9 */

/* Dokumandaki kural (kullanicinin yazdigi gibi). */
bool caps_valid(uint16_t c);

/* Modun yetenek maskesi. SIZINTI'da HAZMAT yetenekli robota 0xFFFF,
 * digerlerine 0. Gecersiz mod NORMAL sayilmaz: 0 (guvenli taraf). */
uint16_t mod_maskesi(uint8_t mod, uint16_t caps);

/* eff_caps; depo gecersizse 0. */
uint16_t etkin_yetenek_hesapla(const robot_t *r, const uint8_t depo_modu[HNG_DEPO_SAYISI]);

/* Depo modlarindan SysEvents bitleri ve tersi. */
uint32_t mod_bitleri(const uint8_t depo_modu[HNG_DEPO_SAYISI]);
void mod_bitlerinden(uint32_t bitler, uint8_t depo_modu[HNG_DEPO_SAYISI]);

/* ---- Safety komutlari (SafetyQueue ogesi) -------------------------------
 * Kaynak: Modbus (ModbusSrv), buton (ISR -> semafor; kuyruga girmez). */
#define SAFETY_ESTOP            1U      /* a: ESTOP_SRC_*                     */
#define SAFETY_ESTOP_KALDIR     2U      /* TODO(F7): kimlik dogrulama         */
#define SAFETY_MOD              3U      /* a: depo, b: mod                    */
#define SAFETY_CAPS             4U      /* a: robot slotu k, b: maske         */

#define ESTOP_SRC_YOK           0U
#define ESTOP_SRC_BUTON         1U
#define ESTOP_SRC_MODBUS        2U

typedef struct
{
    uint8_t  tur;               /* SAFETY_*                                */
    uint8_t  a;
    uint16_t b;
} safety_msg_t;

/* Safety gorevinin durumu (tek sahibi Safety). */
typedef struct
{
    uint8_t  estop;                         /* 1: E-STOP kurulu            */
    uint8_t  estop_kaynak;                  /* ESTOP_SRC_*                 */
    uint8_t  depo_modu[HNG_DEPO_SAYISI];    /* HNG_MOD_*                   */
    uint16_t caps_override[HNG_AZAMI_ROBOT];
    uint32_t estop_sayisi;
    uint32_t caps_red;                      /* NACK edilen maske           */
} safety_durum_t;

#define SAFETY_TAMAM            1U      /* durum degisti, yan etkiler uygulanmali */
#define SAFETY_DEGISMEDI        2U      /* gecerli ama zaten oyle (ornegin E-STOP kurulu) */
#define SAFETY_RED              3U      /* gecersiz: NACK + log                   */

void safety_durum_baslat(safety_durum_t *d);

/* Komutu dogrular ve durumu gunceller. Dondurur: SAFETY_TAMAM / DEGISMEDI / RED.
 * Yan etkileri (motion_enable, SysEvents, otobus, log) cagiran uygular. */
uint8_t safety_isle(safety_durum_t *d, const safety_msg_t *m);

#endif /* MODLAR_H */
