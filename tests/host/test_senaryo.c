/*
 * test_senaryo.c - F4 kabul: 50 siparis sonuclaniyor, envanter tutarli
 *
 * Butun filo (robot davranislari, Dispatcher, envanter, rezervasyon,
 * kilitler) PC'de 50 ms adimlarla calistirilir. Siparisler 2 s arayla,
 * ayni anda en fazla 12 aktif olacak sekilde verilir. Beklenen:
 *  - 50 siparisin hepsi sonuclanir (HNG-F-03: sonlu surede),
 *  - otomatik urun girisi acikken hepsi teslim edilir,
 *  - envanter her adimda tutarli, kilit sirasi hic bozulmaz,
 *  - iki robot hicbir an ayni hucrede (ayni katmanda) degildir.
 * Ayrica: bataryasi sarj esiginin biraz ustunde kalan bos tarayici
 * (drone) beklemede takilip kalmaz; devriyeye ya da sarja gider.
 */
#include "unity.h"
#include "dunya_host.h"
#include "bus_host.h"
#include "dispatcher.h"
#include "envanter.h"
#include "is_tablosu.h"
#include "harita.h"
#include "rezervasyon.h"
#include "kilit.h"

#include <stdio.h>
#include <string.h>

#define SIPARIS_SAYISI      50U
#define AKTIF_AZAMI         12U
#define SIPARIS_ARALIK_MS   2000U
#define SURE_AZAMI_MS       (7200U * 1000U)     /* 2 saat simulasyon (sonlu sure) */

static dunya_t w;

/* Olcum (kabul kosulu degil):
 *  - teslim edilen siparislerin suresi, tehlikeli (HAZMAT) urun siparisleri
 *    ayri,
 *  - her isin atanana kadar bekleme suresi (olusturuldugundan beri,
 *    PENDING/SUSPENDED iken gorulen en buyuk deger): butun isler ve
 *    siparise bagli HAZMAT isleri (PICK, TRANSFER) ayri. */
#define OLCUM_ID_MASKE      1023U
#define OLC_TUM             0U
#define OLC_HAZMAT          1U
typedef struct
{
    uint32_t adet;
    uint32_t toplam_ms;
    uint32_t azami_ms;
    uint32_t asan_60;
    uint32_t asan_120;
    uint32_t asan_300;
} bekleme_olcum_t;

typedef struct
{
    uint8_t  sayildi[OLCUM_ID_MASKE + 1U];
    uint32_t adet[2];               /* 0 diger, 1 hazmat */
    uint32_t toplam_s[2];
    uint32_t azami_s[2];
    uint16_t yuva_id[IS_AZAMI];     /* tablo yuvasindaki izlenen is */
    uint8_t  yuva_hazmat[IS_AZAMI];
    uint32_t yuva_bekleme_ms[IS_AZAMI];
    bekleme_olcum_t bekleme[2];     /* OLC_TUM, OLC_HAZMAT */
} olcum_t;

static olcum_t olc;
static is_tablosu_t tablo_kopya;

void setUp(void) {}
void tearDown(void) {}

static uint32_t xs(uint32_t *d)
{
    uint32_t x = *d;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *d = x;
    return x;
}

/* Sayan semaforlar (DockSem, ChargeSem) ile tutanlar uyusuyor mu:
 * bos + robotlarin tuttugu + rampadaki urun = 2. */
static uint32_t kaynaklar_tutarli(void)
{
    static urun_t u[ENV_URUN_AZAMI];
    uint32_t rampa = kaynak_bos(KAYNAK_RAMPA);
    uint32_t sarj[HNG_DEPO_SAYISI];
    uint32_t i;
    uint32_t tamam = 1U;

    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        sarj[i] = kaynak_bos((kaynak_id_t)(KAYNAK_SARJ_A + i));
    }
    (void)env_kopyala(u, NULL);
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if ((u[i].id != 0U) && (u[i].durum == URUN_RAMPADA))
        {
            rampa++;
        }
    }
    for (i = 0U; i < w.adet; i++)
    {
        rampa += w.davranis[i].dock_alindi;
        if ((w.davranis[i].sarj_alindi != 0U) && (w.davranis[i].sarj_depo < HNG_DEPO_SAYISI))
        {
            sarj[w.davranis[i].sarj_depo]++;
        }
    }
    if (rampa != KAYNAK_RAMPA_BASLANGIC)
    {
        printf("DockSem tutarsiz: %lu t=%lu\n", (unsigned long)rampa, (unsigned long)w.simdi_ms);
        tamam = 0U;
    }
    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        if (sarj[i] != KAYNAK_SARJ_BASLANGIC)
        {
            printf("ChargeSem[%lu] tutarsiz: %lu t=%lu\n", (unsigned long)i, (unsigned long)sarj[i],
                   (unsigned long)w.simdi_ms);
            tamam = 0U;
        }
    }
    return tamam;
}

static void bekleme_ekle(bekleme_olcum_t *b, uint32_t ms)
{
    b->adet++;
    b->toplam_ms += ms;
    b->azami_ms = (ms > b->azami_ms) ? ms : b->azami_ms;
    b->asan_60 += (ms > 60000U) ? 1U : 0U;
    b->asan_120 += (ms > 120000U) ? 1U : 0U;
    b->asan_300 += (ms > 300000U) ? 1U : 0U;
}

/* Yuvadaki izlenen is bitti ya da yerine baska is geldi. */
static void bekleme_kapat(uint32_t i)
{
    if (olc.yuva_id[i] != 0U)
    {
        bekleme_ekle(&olc.bekleme[OLC_TUM], olc.yuva_bekleme_ms[i]);
        if (olc.yuva_hazmat[i] != 0U)
        {
            bekleme_ekle(&olc.bekleme[OLC_HAZMAT], olc.yuva_bekleme_ms[i]);
        }
    }
    olc.yuva_bekleme_ms[i] = 0U;
}

static void olc_guncelle(void)
{
    uint32_t i;

    if (is_tablosu_kopyala(&tablo_kopya) == 0U)
    {
        return;
    }
    for (i = 0U; i < SIP_AZAMI; i++)
    {
        siparis_t const *s = &tablo_kopya.siparisler[i];
        uint32_t const id = (uint32_t)s->id & OLCUM_ID_MASKE;

        if ((s->durum == SIP_TESLIM_EDILDI) && (olc.sayildi[id] == 0U))
        {
            uint32_t const sinif = (env_sku(s->sku).tehlikeli != 0U) ? 1U : 0U;
            uint32_t const sure = (s->t_bitti_ms - s->t_alindi_ms) / 1000U;

            olc.sayildi[id] = 1U;
            olc.adet[sinif]++;
            olc.toplam_s[sinif] += sure;
            if (sure > olc.azami_s[sinif])
            {
                olc.azami_s[sinif] = sure;
            }
        }
    }
    for (i = 0U; i < IS_AZAMI; i++)
    {
        is_t const *j = &tablo_kopya.isler[i];

        if (j->id != olc.yuva_id[i])
        {
            bekleme_kapat(i);
            olc.yuva_id[i] = j->id;
            olc.yuva_hazmat[i] = (((j->req_caps & HNG_CAP_HAZMAT) != 0U) && (j->siparis_id != 0U)) ? 1U : 0U;
        }
        if ((j->id != 0U) && ((j->durum == IS_PENDING) || (j->durum == IS_SUSPENDED)) &&
            ((w.simdi_ms - j->t_olusma_ms) > olc.yuva_bekleme_ms[i]))
        {
            olc.yuva_bekleme_ms[i] = w.simdi_ms - j->t_olusma_ms;
        }
    }
}

static void olc_bitir(void)
{
    uint32_t i;

    olc_guncelle();
    for (i = 0U; i < IS_AZAMI; i++)
    {
        bekleme_kapat(i);
        olc.yuva_id[i] = 0U;
    }
}

static uint32_t ortalama(uint32_t toplam, uint32_t adet)
{
    return (adet > 0U) ? (toplam / adet) : 0U;
}

/* Hareketli iki robot ayni hucrede ve ayni katmanda mi? */
static uint32_t carpisma_var(void)
{
    uint8_t a;
    uint8_t b;

    for (a = 0U; a < w.adet; a++)
    {
        for (b = (uint8_t)(a + 1U); b < w.adet; b++)
        {
            robot_t const *ra = &w.robotlar[a];
            robot_t const *rb = &w.robotlar[b];

            if ((davranis_sabit(ra->type) == 0U) && (davranis_sabit(rb->type) == 0U) &&
                (w.davranis[a].katman == w.davranis[b].katman) &&
                (harita_konumdan(ra->pos) == harita_konumdan(rb->pos)))
            {
                printf("carpisma: %02X %02X dugum %u katman %u t=%lu\n", ra->id, rb->id,
                       harita_konumdan(ra->pos), w.davranis[a].katman, (unsigned long)w.simdi_ms);
                return 1U;
            }
        }
    }
    return 0U;
}

static void senaryo(uint32_t tohum, uint32_t otomatik, uint32_t *teslim, uint32_t *basarisiz)
{
    uint32_t rng = tohum * 2654435761U + 1U;
    uint32_t verilen = 0U;
    uint32_t son_siparis = 0U;
    uint32_t tutarsiz = 0U;
    uint32_t carpisma = 0U;
    uint32_t kaynak_hatasi = 0U;
    uint32_t const askiya0 = g_is.askiya;           /* sayaclar kosular boyunca birikir */
    uint32_t const askiya_red0 = g_is.askiya_red;
    uint32_t const fencing0 = g_is.fencing_red;
    dsp_ozet_t o;

    dunya_kur(&w, tohum);
    dispatcher_otomatik_stok((uint8_t)otomatik);
    memset(&o, 0, sizeof(o));
    memset(&olc, 0, sizeof(olc));

    while (w.simdi_ms < SURE_AZAMI_MS)
    {
        dunya_adim(&w, 1U, NULL);
        TEST_ASSERT_TRUE(dispatcher_ozet(&o));

        if ((verilen < SIPARIS_SAYISI) && ((w.simdi_ms - son_siparis) >= SIPARIS_ARALIK_MS) &&
            ((o.siparis_alinan - o.siparis_teslim - o.siparis_basarisiz) < AKTIF_AZAMI))
        {
            uint8_t const sku = (uint8_t)(xs(&rng) % ENV_SKU_SAYISI);
            uint16_t const km = (uint16_t)(1U + (xs(&rng) % 120U));

            TEST_ASSERT_EQUAL_UINT8(DSP_SONUC_TAMAM,
                                    dispatcher_komut(DSP_KOMUT_SIPARIS, sku, km, w.simdi_ms));
            verilen++;
            son_siparis = w.simdi_ms;
        }
        if ((w.simdi_ms % 250U) == 0U)
        {
            olc_guncelle();
        }
        if ((w.simdi_ms % 1000U) == 0U)
        {
            if (env_tutarli() == 0U)
            {
                tutarsiz++;
            }
            carpisma += carpisma_var();
            if (kaynaklar_tutarli() == 0U)
            {
                kaynak_hatasi++;
            }
        }
        if ((verilen == SIPARIS_SAYISI) &&
            ((o.siparis_teslim + o.siparis_basarisiz) == SIPARIS_SAYISI))
        {
            break;
        }
    }

    {
        env_ozet_t e;
        uint8_t k;

        olc_bitir();
        (void)env_kopyala(NULL, &e);
        printf("tohum %lu otomatik %lu: %lu robot, t=%lu s, teslim %lu (arda %lu, baska %lu), "
               "basarisiz %lu, atama %lu, tekrar %lu, alarm %lu, en uzun bekleme %lu ms\n",
               (unsigned long)tohum, (unsigned long)otomatik, (unsigned long)w.adet,
               (unsigned long)(w.simdi_ms / 1000U), (unsigned long)o.siparis_teslim,
               (unsigned long)o.teslim_arda, (unsigned long)o.teslim_baska,
               (unsigned long)o.siparis_basarisiz, (unsigned long)o.atama,
               (unsigned long)o.yeniden_gonderim, (unsigned long)o.alarm,
               (unsigned long)o.en_uzun_bekleme_ms);
        printf("  envanter: gelen %lu aktif %u sevk %lu+%lu iade %lu bozuk bildirim %lu, "
               "oto giris %lu, fencing red %lu, kilit zaman asimi %lu, kaynak red %lu, "
               "rez engellenen %lu, dusen %lu\n",
               (unsigned long)e.sayac.gelen, e.aktif, (unsigned long)e.sayac.sevk_arda,
               (unsigned long)e.sayac.sevk_baska, (unsigned long)e.sayac.iade,
               (unsigned long)e.sayac.bozuk_bildirim, (unsigned long)o.oto_giris,
               (unsigned long)g_is.fencing_red, (unsigned long)g_kilit.zaman_asimi,
               (unsigned long)g_kilit.kaynak_red, (unsigned long)g_rez.engellenen,
               (unsigned long)bus_host_dusen());
        printf("  siparis suresi: hazmat %lu ort %lu s en uzun %lu s | diger %lu ort %lu s en uzun %lu s\n",
               (unsigned long)olc.adet[1], (unsigned long)ortalama(olc.toplam_s[1], olc.adet[1]),
               (unsigned long)olc.azami_s[1], (unsigned long)olc.adet[0],
               (unsigned long)ortalama(olc.toplam_s[0], olc.adet[0]), (unsigned long)olc.azami_s[0]);
        for (k = 0U; k < 2U; k++)
        {
            bekleme_olcum_t const *b = &olc.bekleme[k];

            printf("  is bekleme (%s): %lu is, ort %lu.%lu s, >60 s %lu, >120 s %lu, >300 s %lu, "
                   "en uzun %lu s\n", (k == OLC_TUM) ? "tum" : "hazmat siparis",
                   (unsigned long)b->adet, (unsigned long)(ortalama(b->toplam_ms, b->adet) / 1000U),
                   (unsigned long)((ortalama(b->toplam_ms, b->adet) % 1000U) / 100U),
                   (unsigned long)b->asan_60, (unsigned long)b->asan_120, (unsigned long)b->asan_300,
                   (unsigned long)(b->azami_ms / 1000U));
        }
        printf("  oncelik: yaslanma %lu kademe, askiya istek %lu, askiya alinan %lu, red %lu, "
               "geri alinan %lu\n",
               (unsigned long)o.yaslanma, (unsigned long)o.askiya_istek,
               (unsigned long)(g_is.askiya - askiya0), (unsigned long)(g_is.askiya_red - askiya_red0),
               (unsigned long)o.askiya_geri);
        for (k = 0U; k < w.adet; k++)
        {
            dv_sayac_t const *s = &w.davranis[k].sayac;

            printf("  %02X tip %u bat %3u is %lu/%lu red %lu replan %lu geri %lu sarj %lu bozuk %lu\n",
                   w.robotlar[k].id, w.robotlar[k].type, w.robotlar[k].battery_pct,
                   (unsigned long)s->biten_is, (unsigned long)s->basarisiz_is,
                   (unsigned long)s->red, (unsigned long)s->replan,
                   (unsigned long)s->geri_cekilme, (unsigned long)s->sarj,
                   (unsigned long)s->bozuk_bildirim);
        }
        TEST_ASSERT_EQUAL_UINT32(e.sayac.gelen,
                                 (uint32_t)e.aktif + e.sayac.sevk_arda + e.sayac.sevk_baska +
                                 e.sayac.iade);
    }

    TEST_ASSERT_EQUAL_UINT32(SIPARIS_SAYISI, verilen);
    TEST_ASSERT_EQUAL_UINT32(SIPARIS_SAYISI, o.siparis_teslim + o.siparis_basarisiz);
    TEST_ASSERT_EQUAL_UINT32(0U, tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, carpisma);
    TEST_ASSERT_EQUAL_UINT32(0U, kaynak_hatasi);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
    TEST_ASSERT_EQUAL_UINT32(1U, env_tutarli());
    TEST_ASSERT_EQUAL_UINT32(o.siparis_teslim, o.teslim_arda + o.teslim_baska);
    /* F6: arizasiz kosuda yanlis ariza tespiti ve devir yok, robot
     * yazmalari hic eski epoch'la reddedilmez. */
    TEST_ASSERT_EQUAL_UINT32(0U, o.robot_ariza);
    TEST_ASSERT_EQUAL_UINT32(0U, o.kira_doldu);
    TEST_ASSERT_EQUAL_UINT32(0U, o.devir);
    TEST_ASSERT_EQUAL_UINT32(fencing0, g_is.fencing_red);
    *teslim = o.siparis_teslim;
    *basarisiz = o.siparis_basarisiz;
}

/* dispatcher.c'deki devriyeci() ile ayni kural: hareket + tarama,
 * sayim ya da tespit, tasima yok. */
static uint32_t tarayici_mi(const robot_t *r)
{
    uint16_t const eff = (uint16_t)(r->caps & r->caps_override);

    return (((eff & (HNG_CAP_MOVE | HNG_CAP_SCAN)) == (HNG_CAP_MOVE | HNG_CAP_SCAN)) &&
            ((eff & (HNG_CAP_COUNT | HNG_CAP_DETECT)) != 0U) && ((eff & HNG_CAP_CARRY) == 0U)) ? 1U : 0U;
}

/* Kartta gorulen: devriye esigi (40) sarj esiginden (30) buyuktu; %30-39
 * bataryali drone ne devriyeye ne sarja gidiyordu. Batarya yalnizca
 * hareketle azaldigi icin sonsuza dek bekliyordu. */
static void test_bos_tarayici_beklemede_kalmaz(void)
{
    uint8_t calisti[HNG_AZAMI_ROBOT];
    uint32_t aday = 0U;
    uint32_t calisan = 0U;
    uint32_t beklenen;
    uint32_t i;

    memset(calisti, 0, sizeof(calisti));
    dunya_kur(&w, 73U);
    for (i = 0U; i < w.adet; i++)
    {
        if (tarayici_mi(&w.robotlar[i]) != 0U)
        {
            w.robotlar[i].battery_pct = (uint8_t)(DV_SARJ_ESIGI + 5U);
            aday++;
        }
    }
    TEST_ASSERT_TRUE(aday > 0U);

    while (w.simdi_ms < 20000U)
    {
        dunya_adim(&w, 1U, NULL);
        for (i = 0U; i < w.adet; i++)
        {
            if ((tarayici_mi(&w.robotlar[i]) != 0U) &&
                ((w.robotlar[i].job_id != 0U) || (w.robotlar[i].state == HNG_RDURUM_CHARGING)))
            {
                calisti[i] = 1U;
            }
        }
    }
    for (i = 0U; i < w.adet; i++)
    {
        calisan += calisti[i];
    }
    /* Ayni anda en fazla DSP_DEVRIYE_AZAMI devriye var; gerisi parkta bos
     * kalabilir ama en az o kadari is almis olmali. */
    beklenen = (aday < DSP_DEVRIYE_AZAMI) ? aday : DSP_DEVRIYE_AZAMI;
    printf("tarayici %lu, 20 s icinde devriye/sarj %lu\n", (unsigned long)aday, (unsigned long)calisan);
    TEST_ASSERT_TRUE(calisan >= beklenen);
}

static void test_50_siparis_otomatik_giris(void)
{
    static const uint32_t tohumlar[] = { 12345U, 73U, 1U, 999U };
    uint32_t i;

    for (i = 0U; i < (sizeof(tohumlar) / sizeof(tohumlar[0])); i++)
    {
        uint32_t teslim = 0U;
        uint32_t basarisiz = 0U;

        senaryo(tohumlar[i], 1U, &teslim, &basarisiz);
        TEST_ASSERT_EQUAL_UINT32(SIPARIS_SAYISI, teslim);
    }
}

static void test_50_siparis_otomatik_giris_kapali(void)
{
    uint32_t teslim = 0U;
    uint32_t basarisiz = 0U;

    /* Stok biten cesitler STOK_YOK ile basarisiz olur, gerisi teslim. */
    senaryo(12345U, 0U, &teslim, &basarisiz);
    TEST_ASSERT_TRUE(teslim > 0U);
    TEST_ASSERT_TRUE(basarisiz > 0U);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_bos_tarayici_beklemede_kalmaz);
    RUN_TEST(test_50_siparis_otomatik_giris);
    RUN_TEST(test_50_siparis_otomatik_giris_kapali);
    return UNITY_END();
}
