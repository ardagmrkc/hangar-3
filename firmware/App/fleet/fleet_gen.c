/*
 * fleet_gen.c - acilista rastgele filo uretimi (HNG-F-01)
 *
 * Rastgelelik xorshift32 ile uretilir: kucuk, deterministik ve her
 * platformda ayni sonucu verir. Butun donguler sabit ust sinirlidir.
 */
#include "fleet_gen.h"

#include <stddef.h>
#include <string.h>

#define HUCRE_SAYISI        (HNG_IZGARA_KENAR * HNG_IZGARA_KENAR)   /* 36 */
#define ZORUNLU_ROBOT       11U     /* 3 x (TASIYICI + YUKLEYICI) + 5 tekil tip */
#define BATARYA_ASGARI      60U
#define BATARYA_ARALIK      41U     /* 60 .. 100 */
#define XORSHIFT_SIFIR_YERINE 0x9E3779B9U

/* Tip -> fabrika yetenekleri. Not: dokumanda YUKLEYICI'nin yetenekleri
 * "CARRY, LOAD" (MOVE yok) olarak verilmis; tablo dokumana sadik tutuldu
 * (bkz. README, dokumanla tutarsizliklar). */
static const uint16_t tip_yetenekleri[HNG_ROBOT_TIP_SAYISI] =
{
    (uint16_t)(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_DETECT),                       /* GEZGIN    */
    (uint16_t)(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_CARRY),                        /* TASIYICI  */
    (uint16_t)(HNG_CAP_MOVE | HNG_CAP_CARRY | HNG_CAP_HEAVY),                       /* AGIR      */
    (uint16_t)(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_CARRY | HNG_CAP_HAZMAT |
               HNG_CAP_DETECT),                                                     /* HAZMAT    */
    (uint16_t)(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_COUNT),                        /* SAYIM     */
    (uint16_t)(HNG_CAP_SCAN | HNG_CAP_INSPECT),                                     /* KONTROL   */
    (uint16_t)(HNG_CAP_CARRY | HNG_CAP_LOAD)                                        /* YUKLEYICI */
};

/* Zorunlu tekil tipler: her biri rastgele bir depoya. */
static const uint8_t tekil_tipler[5] =
{
    HNG_ROBOT_GEZGIN, HNG_ROBOT_AGIR, HNG_ROBOT_HAZMAT, HNG_ROBOT_SAYIM, HNG_ROBOT_KONTROL
};

static uint32_t xorshift32(uint32_t *durum)
{
    uint32_t x = *durum;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *durum = x;
    return x;
}

/* 0 .. ust-1 arasinda sayi (ust > 0). Kucuk modulo yanliligi bu amac icin onemsiz. */
static uint32_t rastgele(uint32_t *durum, uint32_t ust)
{
    return xorshift32(durum) % ust;
}

uint16_t filo_tip_yetenekleri(uint8_t tip)
{
    uint16_t sonuc = 0U;

    if (tip < HNG_ROBOT_TIP_SAYISI)
    {
        sonuc = tip_yetenekleri[tip];
    }
    return sonuc;
}

/* Deponun bos bir hucresini secip isaretler; hucre merkezini dondurur.
 * Depoda en fazla 16 robot, 36 hucre oldugu icin bos hucre hep vardir. */
static pos_t hucre_sec(uint32_t *durum, uint8_t depo, uint8_t dolu[HNG_DEPO_SAYISI][HUCRE_SAYISI])
{
    pos_t p;
    uint32_t hucre = rastgele(durum, HUCRE_SAYISI);
    uint32_t deneme;

    for (deneme = 0U; deneme < HUCRE_SAYISI; deneme++)
    {
        if (dolu[depo][hucre] == 0U)
        {
            break;
        }
        hucre = (hucre + 1U) % HUCRE_SAYISI;
    }
    dolu[depo][hucre] = 1U;

    p.x_mm = ((int32_t)depo * HNG_DEPO_ARALIGI_MM) + (HNG_HUCRE_MM / 2) +
             ((int32_t)(hucre % HNG_IZGARA_KENAR) * HNG_HUCRE_MM);
    p.y_mm = (HNG_HUCRE_MM / 2) + ((int32_t)(hucre / HNG_IZGARA_KENAR) * HNG_HUCRE_MM);
    p.z_mm = 0;
    return p;
}

uint8_t filo_uret(uint32_t tohum, robot_t robotlar[HNG_AZAMI_ROBOT])
{
    uint8_t dolu[HNG_DEPO_SAYISI][HUCRE_SAYISI];
    uint32_t durum = (tohum != 0U) ? tohum : XORSHIFT_SIFIR_YERINE;
    uint8_t adet;
    uint8_t i;

    (void)memset(dolu, 0, sizeof(dolu));
    (void)memset(robotlar, 0, sizeof(robot_t) * HNG_AZAMI_ROBOT);

    adet = (uint8_t)(HNG_ASGARI_ROBOT +
                     rastgele(&durum, (HNG_AZAMI_ROBOT - HNG_ASGARI_ROBOT) + 1U));

    for (i = 0U; i < adet; i++)
    {
        robot_t *r = &robotlar[i];

        if (i < (2U * HNG_DEPO_SAYISI))
        {
            /* 0..5: her depoya bir TASIYICI ve bir YUKLEYICI */
            r->depot = (uint8_t)(i / 2U);
            r->type = ((i % 2U) == 0U) ? HNG_ROBOT_TASIYICI : HNG_ROBOT_YUKLEYICI;
        }
        else if (i < ZORUNLU_ROBOT)
        {
            /* 6..10: tekil tipler rastgele depolara */
            r->type = tekil_tipler[i - (2U * HNG_DEPO_SAYISI)];
            r->depot = (uint8_t)rastgele(&durum, HNG_DEPO_SAYISI);
        }
        else
        {
            r->type = (uint8_t)rastgele(&durum, HNG_ROBOT_TIP_SAYISI);
            r->depot = (uint8_t)rastgele(&durum, HNG_DEPO_SAYISI);
        }

        r->id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + i);
        r->state = HNG_RDURUM_IDLE;
        r->caps = filo_tip_yetenekleri(r->type);
        r->caps_override = HNG_CAP_HEPSI;
        r->pos = hucre_sec(&durum, r->depot, dolu);
        r->battery_pct = (uint8_t)(BATARYA_ASGARI + rastgele(&durum, BATARYA_ARALIK));
    }

    return adet;
}
