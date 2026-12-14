/*
 * fleet_gen.c - acilista rastgele filo uretimi (HNG-F-01)
 *
 * Rastgelelik xorshift32 ile uretilir: kucuk, deterministik ve her
 * platformda ayni sonucu verir. Butun donguler sabit ust sinirlidir.
 */
#include "fleet_gen.h"
#include "harita.h"

#include <stddef.h>
#include <string.h>

#define ZORUNLU_ROBOT       10U     /* 3 TASIYICI, 2 YUKLEYICI, KONTROL + 4 tekil */
#define TASIYICI_SAYISI     3U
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
    (uint16_t)(HNG_CAP_CARRY | HNG_CAP_LOAD),                                       /* YUKLEYICI */
    (uint16_t)(HNG_CAP_MOVE | HNG_CAP_SERVIS)                                       /* SERVIS (F6) */
};

/* Ek robotlarin tipi bu tablodan esit olasilikla secilir: tasiyici iki kat
 * agirlikli (siparisleri tasiyan tiptir; gezgin ve drone devriye yapar). */
static const uint8_t ek_tipler[6] =
{
    HNG_ROBOT_GEZGIN, HNG_ROBOT_TASIYICI, HNG_ROBOT_TASIYICI, HNG_ROBOT_AGIR,
    HNG_ROBOT_HAZMAT, HNG_ROBOT_SAYIM
};

/* Zorunlu tekil hareketli tipler. */
static const uint8_t tekil_tipler[4] =
{
    HNG_ROBOT_GEZGIN, HNG_ROBOT_AGIR, HNG_ROBOT_HAZMAT, HNG_ROBOT_SAYIM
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

/* Bos bir koridor hucresi secip isaretler. Haritada 181 serbest hucre,
 * en fazla 16 robot oldugu icin bos koridor hep vardir. */
static dugum_t koridor_sec(uint32_t *durum, uint8_t dolu[HRT_DUGUM_SAYISI])
{
    dugum_t d = (dugum_t)rastgele(durum, HRT_DUGUM_SAYISI);
    uint32_t deneme;

    for (deneme = 0U; deneme < HRT_DUGUM_SAYISI; deneme++)
    {
        if ((harita_tur(d) == HRT_KORIDOR) && (dolu[d] == 0U))
        {
            break;
        }
        d = (dugum_t)((d + 1U) % HRT_DUGUM_SAYISI);
    }
    dolu[d] = 1U;
    return d;
}

uint8_t filo_uret(uint32_t tohum, robot_t robotlar[HNG_AZAMI_ROBOT])
{
    uint8_t dolu[HRT_DUGUM_SAYISI];
    uint32_t durum = (tohum != 0U) ? tohum : XORSHIFT_SIFIR_YERINE;
    uint8_t adet;
    uint8_t i;

    harita_baslat();
    (void)memset(dolu, 0, sizeof(dolu));
    (void)memset(robotlar, 0, sizeof(robot_t) * HNG_AZAMI_ROBOT);

    adet = (uint8_t)(HNG_ASGARI_ROBOT +
                     rastgele(&durum, (HNG_AZAMI_ROBOT - HNG_ASGARI_ROBOT) + 1U));
    /* F6: son uc kimlik servis robotlarinin; isletme filosu en fazla 13.
     * Servis robotlari rastgele sayi tuketmez: 13'e kadar filo F4'teki
     * gibi uretilir. */
    if (adet > (HNG_AZAMI_ROBOT - HNG_SERVIS_ROBOT_SAYISI))
    {
        adet = (uint8_t)(HNG_AZAMI_ROBOT - HNG_SERVIS_ROBOT_SAYISI);
    }

    for (i = 0U; i < adet; i++)
    {
        robot_t *r = &robotlar[i];
        dugum_t yer;

        if (i < TASIYICI_SAYISI)
        {
            r->type = HNG_ROBOT_TASIYICI;
        }
        else if (i < (TASIYICI_SAYISI + HRT_RAMPA_SAYISI))
        {
            r->type = HNG_ROBOT_YUKLEYICI;
        }
        else if (i == (TASIYICI_SAYISI + HRT_RAMPA_SAYISI))
        {
            r->type = HNG_ROBOT_KONTROL;
        }
        else if (i < ZORUNLU_ROBOT)
        {
            r->type = tekil_tipler[i - (TASIYICI_SAYISI + HRT_RAMPA_SAYISI + 1U)];
        }
        else
        {
            r->type = ek_tipler[rastgele(&durum, (uint32_t)sizeof(ek_tipler))];
        }

        /* Sabit robotlar istasyonlarinda, digerleri rastgele koridorda. */
        if (r->type == HNG_ROBOT_YUKLEYICI)
        {
            yer = harita_teslim((uint8_t)(i - TASIYICI_SAYISI));
            r->battery_pct = 100U;
        }
        else if (r->type == HNG_ROBOT_KONTROL)
        {
            yer = harita_kontrol();
            r->battery_pct = 100U;
        }
        else
        {
            yer = koridor_sec(&durum, dolu);
            r->battery_pct = (uint8_t)(BATARYA_ASGARI + rastgele(&durum, BATARYA_ARALIK));
        }

        r->id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + i);
        r->state = HNG_RDURUM_IDLE;
        r->caps = filo_tip_yetenekleri(r->type);
        r->caps_override = HNG_CAP_HEPSI;
        r->pos = harita_merkez(yer);
        r->pos.z_mm = 0;
        /* Dis halkadaki teslim yeri C deposuna aittir. */
        r->depot = (harita_depo(yer) < HNG_DEPO_SAYISI) ? harita_depo(yer) : (uint8_t)HNG_DEPO_C;
        r->hedef_dugum = 0xFFFFU;
    }

    /* F6: servis robotlari, depo basina bir, kendi park yerlerinde. */
    for (i = 0U; i < HNG_SERVIS_ROBOT_SAYISI; i++)
    {
        robot_t *r = &robotlar[adet + i];
        dugum_t const yer = harita_servis_parki(i);

        r->id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + adet + i);
        r->type = HNG_ROBOT_SERVIS;
        r->state = HNG_RDURUM_IDLE;
        r->caps = filo_tip_yetenekleri(HNG_ROBOT_SERVIS);
        r->caps_override = HNG_CAP_HEPSI;
        r->pos = harita_merkez(yer);
        r->pos.z_mm = 0;
        r->depot = i;
        r->battery_pct = 100U;
        r->hedef_dugum = 0xFFFFU;
    }

    return (uint8_t)(adet + HNG_SERVIS_ROBOT_SAYISI);
}
