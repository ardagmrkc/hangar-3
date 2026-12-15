/*
 * harita.c - F4 dunya modeli
 *
 * Harita metni asagidadir; ust satir y'si en buyuk satirdir (satir 9),
 * her satir A | B | C olarak 30 karakter. Isaretler:
 *   .  koridor          #  raf            S  sarj istasyonu   P  park yeri
 *   X  blok (gecilmez, urun konmaz)   K  kontrol istasyonu (KONTROL robotu)
 *   I  iade rafi        R  rampa (teslim icin birakma hucresi; altindaki
 *                          dis hucre TESLIM, YUKLEYICI orada durur)
 *
 * Park ve sarj yerlerinin hepsi "cep"tir (tek komsulu hucre): orada bekleyen
 * robot kimsenin yolunu kesmez. Ust ve alt kenar siralari bu yuzden
 * raf/blok - cep - raf/blok duzenindedir.
 * GUI (Hangar.Core/Harita.cs) ayni metni kullanir; IcdUyumTestleri iki
 * metnin esit oldugunu BASI/SONU isaretleri arasini okuyarak denetler.
 */
#include "harita.h"

#include <stddef.h>
#include <string.h>

/* HARITA_METNI_BASI */
static const char harita_metni[HRT_SATIR][HRT_SUTUN + 1] =
{
    /*  A (sol)     B (orta)    C (sag)   satir */
    "SXXPXXXP#PSXXXP#XXXSSXXPXXPXXS",   /* 9 */
    ".##.###....###..###..##.##.##.",   /* 8 */
    ".#....#.#....#..#....#...#..#.",   /* 7 */
    ".#.##.#.#..#.#..#.#..#.#.##.#.",   /* 6 */
    "...#....#..#...K..#....#......",   /* 5 */
    ".#.#.##....#.#..#.#..#.##.###.",   /* 4 */
    ".#...P#.#....#..#....#......#.",   /* 3 */
    ".###.##.#..###..#I#..###.##.#.",   /* 2 */
    "..............................",   /* 1 */
    "S##P##P##PP##P##P##PP#P#RR#P#P"    /* 0 */
};
/* HARITA_METNI_SONU */

/* Depo duvarlarindaki gecitler (acik satirlar) */
static const int32_t gecit_ab[HRT_GECIT_AB_SAYISI] = { 1, 4, 8 };
static const int32_t gecit_bc[HRT_GECIT_BC_SAYISI] = { 2, 7 };
static const int32_t giris_satiri[HRT_GIRIS_SAYISI] = { 2, 5, 8 };    /* G1, G2, G3 */
#define TESLIM_SUTUNU_0     24
#define TESLIM_SUTUNU_1     25

#define RAF_SEVIYE_MM       1500
#define RAF_SEVIYE_SAYISI   4

static uint8_t  hucre_turu[HRT_DUGUM_SAYISI];
static uint8_t  raf_ind[HRT_DUGUM_SAYISI];
static dugum_t  raflar[HRT_RAF_AZAMI];
static uint8_t  raf_sayisi;
static dugum_t  parklar[HRT_PARK_AZAMI];
static uint8_t  park_sayisi;
static dugum_t  sarjlar[HNG_DEPO_SAYISI][HRT_SARJ_DEPO_BASINA];
static dugum_t  rampalar[HRT_RAMPA_SAYISI];
static dugum_t  teslimler[HRT_RAMPA_SAYISI];
static dugum_t  kontrol_d;
static dugum_t  iade_d;
static dugum_t  girisler[HRT_GIRIS_SAYISI];
static uint8_t  kuruldu;
/* F8: gecilebilir komsular, dugum basina 4 bit (+x, -x, +y, -y), yer
 * robotu [0] ve ucan [1]. Acilista bir kez hesaplanir; BFS her dugumde
 * duvar, gecit ve hucre turu denetimini yeniden yapmaz (tek arama ~4 kat
 * kisalir). Komsu sirasi ayni: aramalar ayni yolu verir. 768 bayt. */
static uint8_t  komsu_maske[2][HRT_DUGUM_SAYISI];

static const int8_t komsu_dsu[4] = { 1, -1, 0, 0 };
static const int8_t komsu_dsa[4] = { 0, 0, 1, -1 };
/* Dugum numarasi dogrusal (satir x HRT_GSUTUN + sutun): komsu = d + fark */
static const int32_t komsu_fark[4] = { 1, -1, (int32_t)HRT_GSUTUN, -(int32_t)HRT_GSUTUN };

static void komsu_maskelerini_kur(void);

dugum_t harita_dugum(int32_t sutun, int32_t satir)
{
    dugum_t d = (dugum_t)HRT_YOK;

    if ((sutun >= -1) && (sutun <= HRT_SUTUN) && (satir >= -1) && (satir <= HRT_SATIR))
    {
        d = (dugum_t)(((uint32_t)(satir + 1) * HRT_GSUTUN) + (uint32_t)(sutun + 1));
    }
    return d;
}

int32_t harita_sutun(dugum_t d)
{
    return (int32_t)((uint32_t)d % HRT_GSUTUN) - 1;
}

int32_t harita_satir(dugum_t d)
{
    return (int32_t)((uint32_t)d / HRT_GSUTUN) - 1;
}

static uint8_t icerde(int32_t sutun, int32_t satir)
{
    return ((sutun >= 0) && (sutun < HRT_SUTUN) && (satir >= 0) && (satir < HRT_SATIR)) ? 1U : 0U;
}

static uint8_t karakter_turu(char c)
{
    uint8_t t;

    switch (c)
    {
    case '#': t = HRT_RAF;      break;
    case 'S': t = HRT_SARJ;     break;
    case 'P': t = HRT_PARK;     break;
    case 'K': t = HRT_KONTROL;  break;
    case 'I': t = HRT_IADE;     break;
    case 'X': t = HRT_BLOK;     break;
    case 'R': t = HRT_RAMPA;    break;
    default:  t = HRT_KORIDOR;  break;
    }
    return t;
}

void harita_baslat(void)
{
    uint32_t d;
    uint8_t sarj_adet[HNG_DEPO_SAYISI] = { 0U, 0U, 0U };
    uint8_t rampa_adet = 0U;

    if (kuruldu != 0U)
    {
        return;
    }

    (void)memset(hucre_turu, (int)HRT_DIS, sizeof(hucre_turu));
    (void)memset(raf_ind, 0xFF, sizeof(raf_ind));
    raf_sayisi = 0U;
    park_sayisi = 0U;

    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        int32_t const su = harita_sutun((dugum_t)d);
        int32_t const sa = harita_satir((dugum_t)d);

        if (icerde(su, sa) != 0U)
        {
            uint8_t const t = karakter_turu(harita_metni[(HRT_SATIR - 1) - sa][su]);
            uint8_t const depo = (uint8_t)(su / HRT_DEPO_KENAR);

            hucre_turu[d] = t;
            if ((t == HRT_RAF) && (raf_sayisi < HRT_RAF_AZAMI))
            {
                raf_ind[d] = raf_sayisi;
                raflar[raf_sayisi] = (dugum_t)d;
                raf_sayisi++;
            }
            else if ((t == HRT_PARK) && (park_sayisi < HRT_PARK_AZAMI))
            {
                parklar[park_sayisi] = (dugum_t)d;
                park_sayisi++;
            }
            else if ((t == HRT_SARJ) && (sarj_adet[depo] < HRT_SARJ_DEPO_BASINA))
            {
                sarjlar[depo][sarj_adet[depo]] = (dugum_t)d;
                sarj_adet[depo]++;
            }
            else if ((t == HRT_RAMPA) && (rampa_adet < HRT_RAMPA_SAYISI))
            {
                rampalar[rampa_adet] = (dugum_t)d;
                rampa_adet++;
            }
            else if (t == HRT_KONTROL)
            {
                kontrol_d = (dugum_t)d;
            }
            else if (t == HRT_IADE)
            {
                iade_d = (dugum_t)d;
            }
            else
            {
                /* koridor */
            }
        }
    }

    for (d = 0U; d < HRT_GIRIS_SAYISI; d++)
    {
        girisler[d] = harita_dugum(-1, giris_satiri[d]);
        hucre_turu[girisler[d]] = HRT_GIRIS;
    }
    teslimler[0] = harita_dugum(TESLIM_SUTUNU_0, -1);
    teslimler[1] = harita_dugum(TESLIM_SUTUNU_1, -1);
    hucre_turu[teslimler[0]] = HRT_TESLIM;
    hucre_turu[teslimler[1]] = HRT_TESLIM;

    komsu_maskelerini_kur();       /* hucre turleri tamamlandiktan sonra */
    kuruldu = 1U;
}

uint8_t harita_tur(dugum_t d)
{
    return (d < HRT_DUGUM_SAYISI) ? hucre_turu[d] : HRT_DIS;
}

uint8_t harita_depo(dugum_t d)
{
    uint8_t depo = HNG_DEPO_SAYISI;

    if (d < HRT_DUGUM_SAYISI)
    {
        int32_t const su = harita_sutun(d);
        int32_t const sa = harita_satir(d);

        if (icerde(su, sa) != 0U)
        {
            depo = (uint8_t)(su / HRT_DEPO_KENAR);
        }
        else if (hucre_turu[d] == HRT_GIRIS)
        {
            depo = HNG_DEPO_A;
        }
        else if (hucre_turu[d] == HRT_TESLIM)
        {
            depo = HNG_DEPO_C;
        }
        else
        {
            /* dis halka */
        }
    }
    return depo;
}

pos_t harita_merkez(dugum_t d)
{
    pos_t p = { 0, 0, 0 };

    if (d < HRT_DUGUM_SAYISI)
    {
        p.x_mm = (harita_sutun(d) * HRT_HUCRE_MM) + (HRT_HUCRE_MM / 2);
        p.y_mm = (harita_satir(d) * HRT_HUCRE_MM) + (HRT_HUCRE_MM / 2);
    }
    return p;
}

/* Tabana dogru bolme (negatif x icin -1 hucre). */
static int32_t hucreye(int32_t mm)
{
    int32_t h = mm / HRT_HUCRE_MM;

    if ((mm < 0) && ((h * HRT_HUCRE_MM) != mm))
    {
        h--;
    }
    return h;
}

dugum_t harita_konumdan(pos_t p)
{
    return harita_dugum(hucreye(p.x_mm), hucreye(p.y_mm));
}

uint8_t harita_gecilir(dugum_t d, uint8_t ucan)
{
    uint8_t sonuc = 0U;

    if (d < HRT_DUGUM_SAYISI)
    {
        uint8_t const t = hucre_turu[d];

        if (ucan != 0U)
        {
            sonuc = icerde(harita_sutun(d), harita_satir(d));
        }
        else
        {
            sonuc = ((t == HRT_KORIDOR) || (t == HRT_SARJ) || (t == HRT_PARK) ||
                     (t == HRT_RAMPA) || (t == HRT_GIRIS)) ? 1U : 0U;
        }
    }
    return sonuc;
}

static uint8_t gecit_mi(const int32_t *liste, uint8_t adet, int32_t satir)
{
    uint8_t i;
    uint8_t var = 0U;

    for (i = 0U; i < adet; i++)
    {
        if (liste[i] == satir)
        {
            var = 1U;
        }
    }
    return var;
}

uint8_t harita_gecis_var(dugum_t a, dugum_t b)
{
    uint8_t var = 0U;

    if ((a < HRT_DUGUM_SAYISI) && (b < HRT_DUGUM_SAYISI))
    {
        int32_t const sa1 = harita_satir(a);
        int32_t const su1 = harita_sutun(a);
        int32_t const sa2 = harita_satir(b);
        int32_t const su2 = harita_sutun(b);
        int32_t const dsu = (su1 > su2) ? (su1 - su2) : (su2 - su1);
        int32_t const dsa = (sa1 > sa2) ? (sa1 - sa2) : (sa2 - sa1);

        if ((dsu + dsa) == 1)
        {
            uint8_t const ic1 = icerde(su1, sa1);
            uint8_t const ic2 = icerde(su2, sa2);

            if ((ic1 != 0U) && (ic2 != 0U))
            {
                int32_t const kucuk = (su1 < su2) ? su1 : su2;

                if (dsa == 1)
                {
                    var = 1U;   /* dikey: depo icinde duvar yok */
                }
                else if (kucuk == (HRT_DEPO_KENAR - 1))
                {
                    var = gecit_mi(gecit_ab, HRT_GECIT_AB_SAYISI, sa1);
                }
                else if (kucuk == ((2 * HRT_DEPO_KENAR) - 1))
                {
                    var = gecit_mi(gecit_bc, HRT_GECIT_BC_SAYISI, sa1);
                }
                else
                {
                    var = 1U;
                }
            }
            else if ((ic1 != 0U) || (ic2 != 0U))
            {
                /* dis halka <-> depo: yalnizca kapilardan */
                dugum_t const dis = (ic1 != 0U) ? b : a;
                uint8_t const t = hucre_turu[dis];

                var = ((t == HRT_GIRIS) || (t == HRT_TESLIM)) ? 1U : 0U;
            }
            else
            {
                /* dis halka icinde gecis yok */
            }
        }
    }
    return var;
}

/* Tanim geregi komsuluk (duvar, gecit, hucre turu); maske bundan kurulur. */
static uint8_t komsu_maskesi_hesapla(dugum_t d, uint8_t ucan)
{
    int32_t const su = harita_sutun(d);
    int32_t const sa = harita_satir(d);
    uint8_t maske = 0U;
    uint8_t i;

    for (i = 0U; i < 4U; i++)
    {
        dugum_t const n = harita_dugum(su + komsu_dsu[i], sa + komsu_dsa[i]);

        if ((n != (dugum_t)HRT_YOK) && (harita_gecis_var(d, n) != 0U) &&
            (harita_gecilir(n, ucan) != 0U))
        {
            maske |= (uint8_t)(1U << i);
        }
    }
    return maske;
}

static void komsu_maskelerini_kur(void)
{
    uint32_t d;

    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        komsu_maske[0][d] = komsu_maskesi_hesapla((dugum_t)d, 0U);
        komsu_maske[1][d] = komsu_maskesi_hesapla((dugum_t)d, 1U);
    }
}

uint8_t harita_komsular(dugum_t d, uint8_t ucan, dugum_t komsu[4])
{
    uint8_t adet = 0U;
    uint8_t i;

    if (d < HRT_DUGUM_SAYISI)
    {
        uint8_t const maske = komsu_maske[(ucan != 0U) ? 1U : 0U][d];

        for (i = 0U; i < 4U; i++)
        {
            if ((maske & (uint8_t)(1U << i)) != 0U)
            {
                komsu[adet] = (dugum_t)((int32_t)d + komsu_fark[i]);
                adet++;
            }
        }
    }
    return adet;
}

int32_t harita_raf_z(dugum_t d)
{
    int32_t z = 0;

    if (harita_tur(d) == HRT_RAF)
    {
        /* Sabit ama karisik seviyeler: komsu raflar farkli yukseklikte. */
        int32_t const s = (harita_sutun(d) * 3) + (harita_satir(d) * 5);

        z = (s % RAF_SEVIYE_SAYISI) * RAF_SEVIYE_MM;
    }
    return z;
}

dugum_t harita_erisim(dugum_t d)
{
    dugum_t e = (dugum_t)HRT_YOK;

    if (harita_gecilir(d, 0U) != 0U)
    {
        e = d;
    }
    else if (d < HRT_DUGUM_SAYISI)
    {
        static const int8_t dsu[4] = { 1, -1, 0, 0 };
        static const int8_t dsa[4] = { 0, 0, 1, -1 };
        int32_t const su = harita_sutun(d);
        int32_t const sa = harita_satir(d);
        uint8_t tur;

        /* Once koridor, sonra diger gecilebilir hucreler. */
        for (tur = 0U; (tur < 2U) && (e == (dugum_t)HRT_YOK); tur++)
        {
            uint8_t i;

            for (i = 0U; (i < 4U) && (e == (dugum_t)HRT_YOK); i++)
            {
                dugum_t const n = harita_dugum(su + dsu[i], sa + dsa[i]);

                if ((n != (dugum_t)HRT_YOK) && (harita_gecis_var(d, n) != 0U) &&
                    (harita_gecilir(n, 0U) != 0U) &&
                    ((tur == 1U) || (hucre_turu[n] == HRT_KORIDOR)))
                {
                    e = n;
                }
            }
        }
    }
    else
    {
        /* gecersiz */
    }
    return e;
}

uint8_t harita_raf_sayisi(void)
{
    return raf_sayisi;
}

dugum_t harita_raf(uint8_t i)
{
    return (i < raf_sayisi) ? raflar[i] : (dugum_t)HRT_YOK;
}

uint8_t harita_raf_indeksi(dugum_t d)
{
    return (d < HRT_DUGUM_SAYISI) ? raf_ind[d] : 0xFFU;
}

dugum_t harita_sarj(uint8_t depo, uint8_t i)
{
    return ((depo < HNG_DEPO_SAYISI) && (i < HRT_SARJ_DEPO_BASINA)) ? sarjlar[depo][i]
                                                                  : (dugum_t)HRT_YOK;
}

uint8_t harita_park_sayisi(void)
{
    return park_sayisi;
}

dugum_t harita_park(uint8_t i)
{
    return (i < park_sayisi) ? parklar[i] : (dugum_t)HRT_YOK;
}

dugum_t harita_servis_parki(uint8_t depo)
{
    dugum_t sonuc = (dugum_t)HRT_YOK;
    uint8_t i;

    /* parklar alttan uste, soldan saga dizili: depodaki son park en ust sirada */
    for (i = 0U; i < park_sayisi; i++)
    {
        if (harita_depo(parklar[i]) == depo)
        {
            sonuc = parklar[i];
        }
    }
    return sonuc;
}

uint8_t harita_servis_parki_mi(dugum_t d)
{
    uint8_t depo;
    uint8_t evet = 0U;

    for (depo = 0U; depo < HNG_DEPO_SAYISI; depo++)
    {
        if ((d != (dugum_t)HRT_YOK) && (harita_servis_parki(depo) == d))
        {
            evet = 1U;
        }
    }
    return evet;
}

dugum_t harita_kontrol(void)
{
    return kontrol_d;
}

dugum_t harita_iade(void)
{
    return iade_d;
}

dugum_t harita_giris(uint8_t i)
{
    return (i < HRT_GIRIS_SAYISI) ? girisler[i] : (dugum_t)HRT_YOK;
}

uint8_t harita_giris_indeksi(dugum_t d)
{
    uint8_t sonuc = 0xFFU;
    uint8_t i;

    for (i = 0U; i < HRT_GIRIS_SAYISI; i++)
    {
        if ((d != (dugum_t)HRT_YOK) && (girisler[i] == d))
        {
            sonuc = i;
        }
    }
    return sonuc;
}

dugum_t harita_rampa(uint8_t i)
{
    return (i < HRT_RAMPA_SAYISI) ? rampalar[i] : (dugum_t)HRT_YOK;
}

dugum_t harita_teslim(uint8_t i)
{
    return (i < HRT_RAMPA_SAYISI) ? teslimler[i] : (dugum_t)HRT_YOK;
}

int32_t harita_gecit_ab(uint8_t i)
{
    return (i < HRT_GECIT_AB_SAYISI) ? gecit_ab[i] : -1;
}

int32_t harita_gecit_bc(uint8_t i)
{
    return (i < HRT_GECIT_BC_SAYISI) ? gecit_bc[i] : -1;
}

int32_t harita_uzaklik_mm(dugum_t a, dugum_t b)
{
    int32_t u = 0x7FFFFFFF;

    if ((a < HRT_DUGUM_SAYISI) && (b < HRT_DUGUM_SAYISI))
    {
        int32_t const dx = harita_sutun(a) - harita_sutun(b);
        int32_t const dy = harita_satir(a) - harita_satir(b);

        u = (((dx < 0) ? -dx : dx) + ((dy < 0) ? -dy : dy)) * HRT_HUCRE_MM;
    }
    return u;
}
