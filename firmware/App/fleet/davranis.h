/*
 * davranis.h - robot davranisi (F3: devriye)
 *
 * F3'te siparis/is sistemi (Dispatcher, F4) yoktur. Hareket edebilen her
 * robot kendi deposunda rastgele bir hucre secer, BFS yoluyla oraya gider,
 * tipine gore isini yapar (catal/asansor kaldirma, drone sayimi), bekler ve
 * yeni hedef secer. F4'te bu devriye Dispatcher'in sayim/devriye islerine
 * donusur; rezervasyon (carpisma onleme) ve sarj da F4'tedir.
 *
 * Kurallar (tasarim dokumani "Hareket modeli"):
 *  - 50 ms'lik adim, trapez profil, a_max 1000 mm/s^2, tipin v_max'i,
 *  - yatay hareket ancak hareket izni (E-STOP yok) VE efektif MOVE
 *    yetenegi varken uygulanir: E-STOP'un "sanal motor surucusu" budur,
 *  - MOVE'u olmayan robot (KONTROL, YUKLEYICI) yatayda hic gitmez;
 *    YUKLEYICI rampada yalnizca asansorunu (z) oynatir.
 *
 * Modul donanimdan bagimsizdir: firmware'de robot gorevi, PC'de
 * simulator ve host testleri ayni kodu calistirir. Rastgelelik robot
 * basina xorshift32 ile; ayni tohum ayni hareketi verir.
 */
#ifndef DAVRANIS_H
#define DAVRANIS_H

#include <stdint.h>
#include "robot.h"
#include "kinematik.h"
#include "yol.h"

#define DV_PROGRAM_AZAMI        6U
#define DV_DUSUK_BATARYA        20U     /* %; altinda yeni devriye baslamaz (sarj F4) */
#define DV_MESAFE_BASINA_YUZDE  400000U /* mm: her 400 m'de batarya %1 duser */

/* Tip parametreleri (dokuman "Robot tipleri"; z hizlari dokumanda yok, F3 secimi). */
typedef struct
{
    uint16_t v_yatay;       /* mm/s  */
    uint16_t v_dikey;       /* mm/s  */
    int32_t  z_azami;       /* mm    */
} dv_tip_t;

/* Program adimi */
typedef struct
{
    uint8_t  tur;           /* DV_OP_* */
    uint8_t  durum;         /* adim surerken robotun durumu (HNG_RDURUM_*) */
    uint8_t  hedef_dugum;   /* DV_OP_YOL */
    uint8_t  rsv;
    int32_t  deger;         /* DV_OP_Z: hedef z, DV_OP_BEKLE: sure (ms) */
    pos_t    hedef;         /* DV_OP_DUZ */
} dv_op_t;

typedef struct
{
    uint32_t    rng;
    dv_op_t     program[DV_PROGRAM_AZAMI];
    uint8_t     op_sayisi;
    uint8_t     op_ind;
    uint8_t     op_basladi;     /* aktif adimin parcasi kuruldu mu */
    uint8_t     yol_boyu;
    uint8_t     yol_ind;        /* simdi bulunulan dugumun yoldaki yeri */
    uint8_t     parca_son;      /* surulen duz parcanin bittigi yol indeksi */
    uint8_t     yol[YOL_DUGUM_SAYISI];
    kin_parca_t parca;
    uint32_t    sure_ms;        /* bekleme/calisma sayaci */
    uint32_t    mesafe_um;      /* batarya icin biriken yol */
} davranis_t;

#define DV_OP_YOL       1U      /* hucre yolu boyunca, z sabit */
#define DV_OP_DUZ       2U      /* duz ucus (drone), z sabit */
#define DV_OP_Z         3U      /* dikey */
#define DV_OP_BEKLE     4U      /* bekle (durum IDLE ya da WORKING) */

/* Tipin parametreleri; gecersiz tipte hepsi 0. */
dv_tip_t davranis_tip(uint8_t tip);

/* Robotun kaydindan baslatir (konum bir dugum merkezinde, z = 0). */
void davranis_baslat(davranis_t *d, const robot_t *r, uint32_t tohum);

/* Bir adim (dt_ms, normalde KIN_ADIM_MS). r->pos, vx/vy/vz, state ve
 * battery_pct guncellenir. hareket_izni 0 ise robot o adimda hic hareket
 * etmez, hizi 0 ve durumu STOPPED olur (FAULT korunur); izin geri gelince
 * kaldigi adimdan sifir hizla devam eder. */
void davranis_adim(davranis_t *d, robot_t *r, uint16_t etkin_yetenek,
                   uint32_t hareket_izni, uint32_t dt_ms);

#endif /* DAVRANIS_H */
