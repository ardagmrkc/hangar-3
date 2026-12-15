/*
 * planlayici.c - F8: yol planlayici cercevesi (bkz. planlayici.h)
 *
 * Butun donguler sabit ust sinirlidir (yuva <= 16, cerceve <= b arama).
 */
#include "planlayici.h"
#include "bfs_olcum.h"

#include <stddef.h>
#include <string.h>

#define DOYAN16     0xFFFFU

/* Yuvalar (robot basina cift yol tamponu: 16 x ~560 bayt) ve calisma alani
 * (~1,9 KB) kartta DTCM'de (F8 adim 5: onbelleksiz, soguk cache'te de tek
 * cevrim). planlayici_baslat siler. */
#if defined(__ICCARM__)
#define PLAN_DTCM   @ ".dtcm_ram"
#define PLAN_NOINIT __no_init
#else
#define PLAN_DTCM
#define PLAN_NOINIT
#endif
static PLAN_NOINIT plan_yuva_t    yuvalar[PLAN_YUVA] PLAN_DTCM;
static PLAN_NOINIT plan_calisma_t calisma PLAN_DTCM;
static uint8_t        imlec;            /* siradaki yuva (dongusel)        */
static uint8_t        senkron;          /* PC testi: istek hemen cozulur   */

/* Sayaclar: tek yazar planlayici. */
static uint32_t       sunulan;
static uint32_t       bekleme_max_us;
static uint16_t       birikme_max;
static uint16_t       yolsuz;
static uint16_t       gec;
static uint32_t       bayat_taban;      /* sifirlamada yuvalarin bayat toplami */
static volatile uint8_t sifirla_istegi;

static uint16_t artir16(uint16_t x)
{
    return (x < DOYAN16) ? (uint16_t)(x + 1U) : x;
}

static uint32_t bayat_toplam(void)
{
    uint32_t t = 0U;
    uint32_t k;

    for (k = 0U; k < PLAN_YUVA; k++)
    {
        t += yuvalar[k].bayat;
    }
    return t;
}

static void sayac_sifirla(void)
{
    sunulan = 0U;
    bekleme_max_us = 0U;
    birikme_max = 0U;
    yolsuz = 0U;
    gec = 0U;
    bayat_taban = bayat_toplam();
}

void planlayici_baslat(void)
{
    (void)memset(yuvalar, 0, sizeof(yuvalar));
    (void)memset(&calisma, 0, sizeof(calisma));
    imlec = 0U;
    sifirla_istegi = 0U;
    sayac_sifirla();
}

plan_yuva_t *planlayici_yuva(uint8_t k)
{
    return (k < PLAN_YUVA) ? &yuvalar[k] : NULL;
}

/* Is bitti: sayaclar, sonra (bariyerden sonra) HAZIR. */
static void tamamla(plan_yuva_t *y)
{
    uint32_t const us = bfs_olcum_us(bfs_olcum_an() - y->istek.an);

    if (sunulan != 0xFFFFFFFFU)
    {
        sunulan++;
    }
    if (us > bekleme_max_us)
    {
        bekleme_max_us = us;
    }
    if (us > (PLAN_BEKLEME_SINIRI_MS * 1000U))
    {
        gec = artir16(gec);
    }
    if (y->sonuc.yol_boyu == 0U)
    {
        yolsuz = artir16(yolsuz);
    }
    bfs_olcum_is(y->sonuc.bfs);
    PLAN_BARIYER();
    y->durum = PLAN_HAZIR;
}

/* Yuva k'nin isini butce dolana ya da is bitene kadar yurutur.
 * Dondurur: yapilan arama. */
static uint32_t is_yurut(uint8_t k, uint32_t butce)
{
    plan_yuva_t *const y = &yuvalar[k];
    uint32_t yapilan = 0U;
    uint32_t tur;

    /* Her asama en fazla bir arama yapar; bir is en cok 6 asamadir. */
    for (tur = 0U; (tur < 8U) && (yapilan < butce) && (y->durum == PLAN_ISTEK); tur++)
    {
        /* Bir onceki is bitince is.bfs sifirlanir: fark bu asamanin aramasi. */
        uint8_t const once = y->is.bfs;

        PLAN_BARIYER();             /* istek alanlari bayraktan sonra okunur */
        if (plan_is_adim(y, &calisma) != 0U)
        {
            yapilan += (uint32_t)y->sonuc.bfs - once;
            tamamla(y);
        }
        else
        {
            yapilan += (uint32_t)y->is.bfs - once;
        }
    }
    return yapilan;
}

void planlayici_cerceve(void)
{
    uint32_t butce = PLAN_PARTI;
    uint32_t bekleyen = 0U;
    uint32_t i;

    if (sifirla_istegi != 0U)
    {
        sifirla_istegi = 0U;
        sayac_sifirla();
    }

    for (i = 0U; i < PLAN_YUVA; i++)
    {
        if (yuvalar[i].durum == PLAN_ISTEK)
        {
            bekleyen++;
        }
    }
    if (bekleyen > birikme_max)
    {
        birikme_max = (uint16_t)bekleyen;
    }

    /* Bir tur: imlecten baslayarak. Yarim kalan is imleci tutar. */
    for (i = 0U; (i < PLAN_YUVA) && (butce > 0U); i++)
    {
        if (yuvalar[imlec].durum == PLAN_ISTEK)
        {
            butce -= is_yurut(imlec, butce);
            if (yuvalar[imlec].durum == PLAN_ISTEK)
            {
                break;              /* butce bitti: is bir sonraki cercevede surer */
            }
        }
        imlec = (uint8_t)((imlec + 1U) % PLAN_YUVA);
    }
}

void planlayici_istek_bildir(uint8_t k)
{
    if ((senkron != 0U) && (k < PLAN_YUVA))
    {
        (void)is_yurut(k, 0xFFFFFFFFU);
    }
}

void planlayici_senkron(uint8_t acik)
{
    senkron = acik;
}

void planlayici_ozet(wcet_plan_ozet_t *p)
{
    if (p != NULL)
    {
        uint32_t const b = bayat_toplam() - bayat_taban;

        p->birikme_max = birikme_max;
        p->sunulan = sunulan;
        p->bekleme_max_us = bekleme_max_us;
        p->bayat = (b > DOYAN16) ? (uint16_t)DOYAN16 : (uint16_t)b;
        p->yolsuz = yolsuz;
        p->gec = gec;
        p->t_ms = (uint8_t)PLAN_T_MS;
        p->parti = (uint8_t)PLAN_PARTI;
    }
}

void planlayici_ozet_sifirla(void)
{
    sifirla_istegi = 1U;
}
