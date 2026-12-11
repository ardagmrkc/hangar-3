/* yol.c testleri: hucre grafi, BFS en kisa yol, engeller ve en kotu durum
 * (dokuman, birim test listesi "path"). */
#include "unity.h"
#include "yol.h"

#include <stdlib.h>
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static uint8_t yol[YOL_DUGUM_SAYISI];
static uint8_t engel[YOL_DUGUM_SAYISI];

static void test_dugum_konum_gidis_donus(void)
{
    uint32_t d;

    TEST_ASSERT_EQUAL_UINT8(0U, yol_hucre(0U, 0U, 0U));
    TEST_ASSERT_EQUAL_UINT8(107U, yol_hucre(2U, 5U, 5U));
    TEST_ASSERT_EQUAL_UINT8(YOL_GECERSIZ, yol_hucre(3U, 0U, 0U));
    TEST_ASSERT_EQUAL_UINT8(YOL_GECERSIZ, yol_hucre(0U, 6U, 0U));

    for (d = 0U; d < YOL_DUGUM_SAYISI; d++)
    {
        pos_t const p = yol_dugum_konumu((uint8_t)d);

        TEST_ASSERT_EQUAL_UINT8((uint8_t)d, yol_konumdan_dugum(p));
    }

    /* dokumandaki orijinler: B (40000, 0), C (80000, 0); hucre 4000 mm */
    TEST_ASSERT_EQUAL_INT32(42000, yol_dugum_konumu(yol_hucre(1U, 0U, 0U)).x_mm);
    TEST_ASSERT_EQUAL_INT32(102000, yol_dugum_konumu(yol_hucre(2U, 5U, 5U)).x_mm);
    TEST_ASSERT_EQUAL_INT32(22000, yol_dugum_konumu(yol_hucre(2U, 5U, 5U)).y_mm);
    TEST_ASSERT_EQUAL_INT32(-4000, yol_dugum_konumu(YOL_HUCRE_SAYISI).y_mm);
    TEST_ASSERT_EQUAL_UINT8(1U, yol_dugum_deposu(yol_hucre(1U, 3U, 3U)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_SAYISI, yol_dugum_deposu(YOL_HUCRE_SAYISI));

    /* depolar arasi bosluk ve disarisi gecersiz */
    {
        pos_t p = { 30000, 2000, 0 };
        TEST_ASSERT_EQUAL_UINT8(YOL_GECERSIZ, yol_konumdan_dugum(p));
        p.x_mm = -1;
        TEST_ASSERT_EQUAL_UINT8(YOL_GECERSIZ, yol_konumdan_dugum(p));
        p.x_mm = 2000;
        p.y_mm = 24000;
        TEST_ASSERT_EQUAL_UINT8(YOL_GECERSIZ, yol_konumdan_dugum(p));
        p.y_mm = -7000;
        TEST_ASSERT_EQUAL_UINT8(YOL_GECERSIZ, yol_konumdan_dugum(p));
        TEST_ASSERT_EQUAL_INT32(0, yol_dugum_konumu(YOL_GECERSIZ).x_mm);
    }
}

/* Yolun ardisik dugumleri komsu mu: eksene paralel 4000 mm (depo ici,
 * koridor) ya da 6000 mm (0. satir <-> koridor). */
static void komsuluk_denetle(uint8_t n)
{
    uint8_t i;

    for (i = 1U; i < n; i++)
    {
        pos_t const a = yol_dugum_konumu(yol[i - 1U]);
        pos_t const b = yol_dugum_konumu(yol[i]);
        int32_t const dx = abs(a.x_mm - b.x_mm);
        int32_t const dy = abs(a.y_mm - b.y_mm);

        TEST_ASSERT_TRUE((dx == 0) || (dy == 0));
        TEST_ASSERT_TRUE(((dx + dy) == 4000) || ((dx + dy) == 6000));
    }
}

static void test_depo_ici_en_kisa_yol(void)
{
    uint8_t n;

    n = yol_bul(5U, 5U, NULL, yol);
    TEST_ASSERT_EQUAL_UINT8(1U, n);
    TEST_ASSERT_EQUAL_UINT8(5U, yol[0]);

    n = yol_bul(yol_hucre(0U, 0U, 0U), yol_hucre(0U, 0U, 1U), NULL, yol);
    TEST_ASSERT_EQUAL_UINT8(2U, n);

    /* (0,0) -> (5,5): Manhattan 10 adim, 11 dugum */
    n = yol_bul(yol_hucre(1U, 0U, 0U), yol_hucre(1U, 5U, 5U), NULL, yol);
    TEST_ASSERT_EQUAL_UINT8(11U, n);
    TEST_ASSERT_EQUAL_UINT8(yol_hucre(1U, 0U, 0U), yol[0]);
    TEST_ASSERT_EQUAL_UINT8(yol_hucre(1U, 5U, 5U), yol[10]);
    komsuluk_denetle(n);
}

static void test_depolar_arasi_koridordan(void)
{
    uint8_t const a = yol_hucre(0U, 0U, 0U);
    uint8_t const c = yol_hucre(2U, 0U, 0U);
    uint8_t n;
    uint8_t i;
    uint8_t koridor = 0U;

    /* A(0,0) -> C(0,0): 22 adim. Koridora hemen inmek ile A'nin 0. satiri
     * boyunca gidip 5. sutundan inmek esit uzunlukta; yol en az 16 koridor
     * dugumu (5..20) icerir. */
    n = yol_bul(a, c, NULL, yol);
    TEST_ASSERT_EQUAL_UINT8(23U, n);
    komsuluk_denetle(n);
    for (i = 0U; i < n; i++)
    {
        if (yol[i] >= YOL_HUCRE_SAYISI)
        {
            koridor++;
        }
    }
    TEST_ASSERT_TRUE(koridor >= 16U);
}

static void test_engelin_etrafindan_dolasir(void)
{
    uint8_t s;
    uint8_t n;

    /* A deposunda 2. sutuna 0..4. satirlarda duvar; tek gecit 5. satir */
    (void)memset(engel, 0, sizeof(engel));
    for (s = 0U; s < 5U; s++)
    {
        engel[yol_hucre(0U, s, 2U)] = 1U;
    }
    /* koridor da kapali: depodan cikip dolasamasin */
    for (s = 0U; s < YOL_KORIDOR_SAYISI; s++)
    {
        engel[YOL_HUCRE_SAYISI + s] = 1U;
    }
    n = yol_bul(yol_hucre(0U, 0U, 0U), yol_hucre(0U, 0U, 4U), engel, yol);
    /* (0,0)->(5,0)->(5,4)->(0,4): 5 + 4 + 5 = 14 adim */
    TEST_ASSERT_EQUAL_UINT8(15U, n);
    komsuluk_denetle(n);
    for (s = 0U; s < n; s++)
    {
        TEST_ASSERT_EQUAL_UINT8(0U, engel[yol[s]]);
    }

    /* gecit de kapaninca yol yok */
    engel[yol_hucre(0U, 5U, 2U)] = 1U;
    TEST_ASSERT_EQUAL_UINT8(0U, yol_bul(yol_hucre(0U, 0U, 0U), yol_hucre(0U, 0U, 4U), engel, yol));

    /* hedefin kendisi engelli: yol yok */
    (void)memset(engel, 0, sizeof(engel));
    engel[yol_hucre(0U, 3U, 3U)] = 1U;
    TEST_ASSERT_EQUAL_UINT8(0U, yol_bul(yol_hucre(0U, 0U, 0U), yol_hucre(0U, 3U, 3U), engel, yol));
    /* baslangic engelli olsa da (robot orada duruyor) cikabilir */
    engel[yol_hucre(0U, 0U, 0U)] = 1U;
    TEST_ASSERT_EQUAL_UINT8(2U, yol_bul(yol_hucre(0U, 0U, 0U), yol_hucre(0U, 0U, 1U), engel, yol));
}

static void test_en_kotu_durum_butun_graf(void)
{
    /* En uzak iki hucre: A(5,5) -> C(5,5). Her dugum bir kez acilir. */
    uint8_t const n = yol_bul(yol_hucre(0U, 5U, 5U), yol_hucre(2U, 5U, 5U), NULL, yol);

    /* A: 5 satir asagi + koridora 1 + koridorda 20 + yukari 1 + 5 satir */
    TEST_ASSERT_EQUAL_UINT8(33U, n);
    komsuluk_denetle(n);
}

static void test_deterministik_ve_gecersiz_girdiler(void)
{
    uint8_t ikinci[YOL_DUGUM_SAYISI];
    uint8_t const n1 = yol_bul(yol_hucre(1U, 4U, 0U), yol_hucre(1U, 1U, 5U), NULL, yol);
    uint8_t const n2 = yol_bul(yol_hucre(1U, 4U, 0U), yol_hucre(1U, 1U, 5U), NULL, ikinci);

    TEST_ASSERT_EQUAL_UINT8(n1, n2);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(yol, ikinci, n1);

    TEST_ASSERT_EQUAL_UINT8(0U, yol_bul(YOL_GECERSIZ, 0U, NULL, yol));
    TEST_ASSERT_EQUAL_UINT8(0U, yol_bul(0U, YOL_DUGUM_SAYISI, NULL, yol));
    TEST_ASSERT_EQUAL_UINT8(0U, yol_bul(0U, 1U, NULL, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dugum_konum_gidis_donus);
    RUN_TEST(test_depo_ici_en_kisa_yol);
    RUN_TEST(test_depolar_arasi_koridordan);
    RUN_TEST(test_engelin_etrafindan_dolasir);
    RUN_TEST(test_en_kotu_durum_butun_graf);
    RUN_TEST(test_deterministik_ve_gecersiz_girdiler);
    return UNITY_END();
}
