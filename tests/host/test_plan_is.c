/*
 * test_plan_is.c - F8 yol planlayici: cerceve siniri (b), dongusel adalet,
 * cercevelere bolunen is, en uzun bekleme formulu, bayat sonuc.
 *
 * Istekler yuvalara elle konur (robot tarafi gibi); planlayici
 * planlayici_cerceve ile surulur. Harita dunya_kur ile kurulur; dunya adim
 * atmaz.
 */
#include "unity.h"
#include "planlayici.h"
#include "dunya_host.h"
#include "olcum_host.h"
#include "harita.h"

#include <string.h>

static dunya_t w;
static dugum_t bas;         /* butun isteklerin basladigi koridor hucresi */
static dugum_t raf;         /* gecilemeyen hedef (yanasma)                */
static dugum_t uzak;        /* gecilebilir hedef                          */

void setUp(void)
{
    dunya_kur(&w, 73U);     /* planlayici_baslat da */
    planlayici_senkron(0U);
    (void)memset(&g_olcum_host, 0, sizeof(g_olcum_host));
    bas = harita_erisim(harita_raf(0U));
    raf = harita_raf(20U);
    uzak = harita_erisim(raf);
}

void tearDown(void)
{
    planlayici_senkron(0U);
}

static void istek_koy(uint8_t k, uint8_t tur, uint16_t sira, uint32_t an)
{
    plan_yuva_t *const y = planlayici_yuva(k);

    TEST_ASSERT_NOT_NULL(y);
    TEST_ASSERT_EQUAL_UINT8(PLAN_BOS, y->durum);
    (void)memset(&y->istek, 0, sizeof(y->istek));
    y->istek.tur = tur;
    y->istek.robot = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
    y->istek.bas = bas;
    y->istek.git_hedef = uzak;
    y->istek.op_dugum = (tur == PLAN_GIT) ? raf : (dugum_t)HRT_YOK;
    y->istek.tampon = 1U;
    y->istek.sira = sira;
    y->istek.an = an;
    y->durum = PLAN_ISTEK;
}

static uint32_t hazir_maskesi(void)
{
    uint32_t m = 0U;
    uint8_t k;

    for (k = 0U; k < PLAN_YUVA; k++)
    {
        if (planlayici_yuva(k)->durum == PLAN_HAZIR)
        {
            m |= (1UL << k);
        }
    }
    return m;
}

static void al(uint8_t k)
{
    TEST_ASSERT_EQUAL_UINT8(PLAN_HAZIR, planlayici_yuva(k)->durum);
    planlayici_yuva(k)->durum = PLAN_BOS;
}

static void cerceve(uint32_t an_us)
{
    g_olcum_host.an_us = an_us;
    planlayici_cerceve();
}

static void test_bos_cerceve_arama_yapmaz(void)
{
    wcet_plan_ozet_t o;

    cerceve(0U);
    cerceve(2000U);
    TEST_ASSERT_EQUAL_UINT32(0U, g_olcum_host.bfs);
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT32(0U, o.sunulan);
    TEST_ASSERT_EQUAL_UINT16(0U, o.birikme_max);
    TEST_ASSERT_EQUAL_UINT8(PLAN_T_MS, o.t_ms);
    TEST_ASSERT_EQUAL_UINT8(PLAN_PARTI, o.parti);
}

/* 16 tek aramalik istek ayni anda: her cercevede b tanesi, yuva sirasiyla.
 * Son istek W = (ceil(16 / b) - 1) * T bekler (phi = 0: istek cerceveyle ayni an). */
static void test_cerceve_b_arama_ile_sinirli(void)
{
    wcet_plan_ozet_t o;
    uint8_t k;
    uint32_t f;

    for (k = 0U; k < PLAN_YUVA; k++)
    {
        istek_koy(k, PLAN_YOL, (uint16_t)(100U + k), 0U);
    }
    for (f = 0U; f < (PLAN_YUVA / PLAN_PARTI); f++)
    {
        uint32_t const once = g_olcum_host.bfs;

        cerceve(f * PLAN_T_MS * 1000U);
        TEST_ASSERT_EQUAL_UINT32(PLAN_PARTI, g_olcum_host.bfs - once);
        TEST_ASSERT_EQUAL_HEX32((1UL << ((f + 1U) * PLAN_PARTI)) - 1UL, hazir_maskesi());
    }
    for (k = 0U; k < PLAN_YUVA; k++)
    {
        plan_yuva_t const *const y = planlayici_yuva(k);

        TEST_ASSERT_EQUAL_UINT16(100U + k, y->sonuc.sira);
        TEST_ASSERT_TRUE(y->sonuc.yol_boyu >= 2U);
        TEST_ASSERT_EQUAL_UINT16(bas, y->yol[1][0]);
        TEST_ASSERT_EQUAL_UINT16(uzak, y->yol[1][y->sonuc.yol_boyu - 1U]);
        TEST_ASSERT_EQUAL_UINT8(1U, y->sonuc.bfs);
    }
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT32(PLAN_YUVA, o.sunulan);
    TEST_ASSERT_EQUAL_UINT16(PLAN_YUVA, o.birikme_max);
    TEST_ASSERT_EQUAL_UINT32(((PLAN_YUVA / PLAN_PARTI) - 1U) * PLAN_T_MS * 1000U, o.bekleme_max_us);
    TEST_ASSERT_EQUAL_UINT16(0U, o.gec);
    TEST_ASSERT_EQUAL_UINT16(0U, o.yolsuz);
}

/* Sunulan yuva hemen yeniden isterse siranin sonuna gecer: digerleri once. */
static void test_dongusel_adalet(void)
{
    uint8_t k;

    for (k = 0U; k < PLAN_YUVA; k++)
    {
        istek_koy(k, PLAN_YOL, 1U, 0U);
    }
    cerceve(0U);                                    /* 0..3 */
    TEST_ASSERT_EQUAL_HEX32(0x000FU, hazir_maskesi());
    al(0U);
    istek_koy(0U, PLAN_YOL, 2U, 2000U);             /* 0 yine istiyor */
    cerceve(2000U);                                 /* 4..7 (0 degil) */
    TEST_ASSERT_EQUAL_HEX32(0x00FEU, hazir_maskesi());
    cerceve(4000U);                                 /* 8..11 */
    cerceve(6000U);                                 /* 12..15 */
    TEST_ASSERT_EQUAL_HEX32(0xFFFEU, hazir_maskesi());
    cerceve(8000U);                                 /* sira 0'a geldi */
    TEST_ASSERT_EQUAL_HEX32(0xFFFFU, hazir_maskesi());
    TEST_ASSERT_EQUAL_UINT16(2U, planlayici_yuva(0U)->sonuc.sira);
}

/* b'ye sigmayan is kaldigi asamadan bir sonraki cercevede surer; sonuc
 * butun is tek seferde yapilmis gibidir. */
static void test_is_cercevelere_bolunur(void)
{
    plan_yuva_t tek;
    plan_yuva_t const *y2;

    /* Once karsilastirma: GIT isi senkron (tek seferde). */
    istek_koy(2U, PLAN_GIT, 7U, 0U);
    planlayici_senkron(1U);
    planlayici_istek_bildir(2U);
    planlayici_senkron(0U);
    tek = *planlayici_yuva(2U);
    TEST_ASSERT_EQUAL_UINT8(PLAN_HAZIR, tek.durum);
    TEST_ASSERT_EQUAL_UINT8(2U, tek.sonuc.bfs);     /* yanasma + yol */
    TEST_ASSERT_TRUE(tek.sonuc.yol_boyu >= 2U);
    TEST_ASSERT_EQUAL_UINT8(HRT_KORIDOR, harita_tur(tek.sonuc.git_hedef));
    al(2U);
    planlayici_baslat();
    (void)memset(&g_olcum_host, 0, sizeof(g_olcum_host));

    /* YOL (1) + GIT (2) + GIT (2) = 5 > b = 4 */
    istek_koy(0U, PLAN_YOL, 5U, 0U);
    istek_koy(1U, PLAN_GIT, 6U, 0U);
    istek_koy(2U, PLAN_GIT, 7U, 0U);
    cerceve(0U);
    TEST_ASSERT_EQUAL_UINT32(PLAN_PARTI, g_olcum_host.bfs);
    TEST_ASSERT_EQUAL_HEX32(0x3U, hazir_maskesi());
    TEST_ASSERT_EQUAL_UINT8(PLAN_ISTEK, planlayici_yuva(2U)->durum);    /* yarim */
    cerceve(2000U);
    TEST_ASSERT_EQUAL_UINT32(PLAN_PARTI + 1U, g_olcum_host.bfs);
    TEST_ASSERT_EQUAL_HEX32(0x7U, hazir_maskesi());

    y2 = planlayici_yuva(2U);
    TEST_ASSERT_EQUAL_UINT8(2U, y2->sonuc.bfs);
    TEST_ASSERT_EQUAL_UINT16(tek.sonuc.git_hedef, y2->sonuc.git_hedef);
    TEST_ASSERT_EQUAL_UINT16(tek.sonuc.yol_boyu, y2->sonuc.yol_boyu);
    TEST_ASSERT_EQUAL_HEX16_ARRAY(tek.yol[1], y2->yol[1], tek.sonuc.yol_boyu);
    TEST_ASSERT_EQUAL_UINT32(2U, g_olcum_host.is_bfs_max);
}

/* Ulasilamayan hedef: yolsuz sayilir; yol boyu 0. */
static void test_yolsuz_sayilir(void)
{
    wcet_plan_ozet_t o;

    istek_koy(0U, PLAN_YOL, 1U, 0U);
    planlayici_yuva(0U)->istek.git_hedef = raf;     /* yer robotu rafa giremez */
    cerceve(0U);
    TEST_ASSERT_EQUAL_UINT16(0U, planlayici_yuva(0U)->sonuc.yol_boyu);
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT16(1U, o.yolsuz);
}

/* Bekleme siniri asilirsa gec sayilir; sifirlama bir sonraki cercevede. */
static void test_gec_ve_sifirlama(void)
{
    wcet_plan_ozet_t o;

    istek_koy(0U, PLAN_YOL, 1U, 0U);
    cerceve((PLAN_BEKLEME_SINIRI_MS * 1000U) + 1U);
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT16(1U, o.gec);
    TEST_ASSERT_EQUAL_UINT32((PLAN_BEKLEME_SINIRI_MS * 1000U) + 1U, o.bekleme_max_us);

    planlayici_ozet_sifirla();
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT32(1U, o.sunulan);        /* henuz silinmedi (tek yazar planlayici) */
    cerceve(60000U);
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT32(0U, o.sunulan);
    TEST_ASSERT_EQUAL_UINT16(0U, o.gec);
    TEST_ASSERT_EQUAL_UINT32(0U, o.bekleme_max_us);
}

/* Robot tarafi: istek yoldayken davranis bastan kurulursa (kartta filo
 * yenilenir) gelen sonuc atilir ve bayat sayilir; robot yeni istegini
 * yuva bosalinca koyar. */
static void test_bayat_sonuc_atilir(void)
{
    wcet_plan_ozet_t o;
    uint32_t t;
    uint8_t k = 0xFFU;

    /* Bir robotun istek biraktigi ilk adim */
    for (t = 0U; (t < 30000U) && (k == 0xFFU); t++)
    {
        uint8_t j;

        dunya_adim(&w, 1U, NULL);
        for (j = 0U; j < w.adet; j++)
        {
            if ((w.davranis[j].plan_bekliyor != 0U) && (planlayici_yuva(j)->durum == PLAN_HAZIR))
            {
                k = j;
                break;
            }
        }
    }
    TEST_ASSERT_TRUE(k != 0xFFU);

    davranis_baslat(&w.davranis[k], &w.robotlar[k], 73U);     /* program gitti */
    TEST_ASSERT_EQUAL_UINT8(0U, w.davranis[k].plan_bekliyor);
    dunya_adim(&w, 1U, NULL);
    TEST_ASSERT_EQUAL_UINT32(1U, planlayici_yuva(k)->bayat);
    planlayici_ozet(&o);
    TEST_ASSERT_EQUAL_UINT16(1U, o.bayat);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_bos_cerceve_arama_yapmaz);
    RUN_TEST(test_cerceve_b_arama_ile_sinirli);
    RUN_TEST(test_dongusel_adalet);
    RUN_TEST(test_is_cercevelere_bolunur);
    RUN_TEST(test_yolsuz_sayilir);
    RUN_TEST(test_gec_ve_sifirlama);
    RUN_TEST(test_bayat_sonuc_atilir);
    return UNITY_END();
}
