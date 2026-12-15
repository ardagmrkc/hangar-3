/* yol.c testleri: F4 haritasinda BFS en kisa yol, duvar ve gecitler,
 * engeller, geri cekilme hedefi ve en kotu durum (dokuman, birim test
 * listesi "path"). */
#include "unity.h"
#include "yol.h"

#include <stdlib.h>
#include <string.h>

void setUp(void)
{
    harita_baslat();
}
void tearDown(void) {}

static yol_calisma_t cal;
static dugum_t yol[YOL_AZAMI_BOY];
static dugum_t ikinci[YOL_AZAMI_BOY];
static uint8_t engel[HRT_DUGUM_SAYISI];

static dugum_t H(int32_t sutun, int32_t satir)
{
    return harita_dugum(sutun, satir);
}

/* Yol gecerli mi: ucta istenen dugumler, ardisik dugumler arasinda gecis
 * var, her dugum gecilir ve engelsiz (bas haric). */
static void yolu_denetle(uint16_t n, dugum_t bas, dugum_t son, uint8_t ucan, const uint8_t *eng)
{
    uint16_t i;

    TEST_ASSERT_TRUE(n > 0U);
    TEST_ASSERT_TRUE(n <= YOL_AZAMI_BOY);
    TEST_ASSERT_EQUAL_HEX16(bas, yol[0]);
    TEST_ASSERT_EQUAL_HEX16(son, yol[n - 1U]);
    for (i = 1U; i < n; i++)
    {
        TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var(yol[i - 1U], yol[i]));
        TEST_ASSERT_EQUAL_UINT8(1U, harita_gecilir(yol[i], ucan));
        if (eng != NULL)
        {
            TEST_ASSERT_EQUAL_UINT8(0U, eng[yol[i]]);
        }
    }
}

static void test_ayni_hucre_ve_komsu(void)
{
    uint16_t n;

    n = yol_bul(H(0, 1), H(0, 1), 0U, NULL, &cal, yol);
    TEST_ASSERT_EQUAL_UINT16(1U, n);
    TEST_ASSERT_EQUAL_HEX16(H(0, 1), yol[0]);

    n = yol_bul(H(0, 1), H(1, 1), 0U, NULL, &cal, yol);
    TEST_ASSERT_EQUAL_UINT16(2U, n);
    yolu_denetle(n, H(0, 1), H(1, 1), 0U, NULL);

    /* Satir 1 butun depolarda koridor; A|B gecidi 1. satirda var, B|C'de
     * yok: A(0,1) -> B(19,1) duz 20 dugum. */
    n = yol_bul(H(0, 1), H(19, 1), 0U, NULL, &cal, yol);
    TEST_ASSERT_EQUAL_UINT16(20U, n);
    yolu_denetle(n, H(0, 1), H(19, 1), 0U, NULL);
}

/* Duvarlar yalnizca gecitlerden asilir: yolda depo degistiren her adim
 * gecit satirinda olmali. */
static void test_depo_degisimi_yalnizca_gecitten(void)
{
    static const int32_t ab[HRT_GECIT_AB_SAYISI] = { 1, 4, 8 };
    static const int32_t bc[HRT_GECIT_BC_SAYISI] = { 2, 7 };
    uint8_t i;

    for (i = 0U; i < HRT_GECIT_AB_SAYISI; i++)
    {
        TEST_ASSERT_EQUAL_INT32(ab[i], harita_gecit_ab(i));
    }
    for (i = 0U; i < HRT_GECIT_BC_SAYISI; i++)
    {
        TEST_ASSERT_EQUAL_INT32(bc[i], harita_gecit_bc(i));
    }

    {
        /* Giristen (A'nin solu) rampaya (C'nin alti): iki duvari da asar. */
        dugum_t const bas = harita_giris(1U);
        dugum_t const son = harita_rampa(0U);
        uint16_t const n = yol_bul(bas, son, 0U, NULL, &cal, yol);
        uint16_t k;
        uint32_t ab_gecis = 0U;
        uint32_t bc_gecis = 0U;

        yolu_denetle(n, bas, son, 0U, NULL);
        for (k = 1U; k < n; k++)
        {
            int32_t const s1 = harita_sutun(yol[k - 1U]);
            int32_t const s2 = harita_sutun(yol[k]);
            int32_t const kucuk = (s1 < s2) ? s1 : s2;

            if ((s1 != s2) && (kucuk == (HRT_DEPO_KENAR - 1)))
            {
                int32_t const sa = harita_satir(yol[k]);

                TEST_ASSERT_TRUE((sa == 1) || (sa == 4) || (sa == 8));
                ab_gecis++;
            }
            if ((s1 != s2) && (kucuk == ((2 * HRT_DEPO_KENAR) - 1)))
            {
                int32_t const sa = harita_satir(yol[k]);

                TEST_ASSERT_TRUE((sa == 2) || (sa == 7));
                bc_gecis++;
            }
        }
        TEST_ASSERT_EQUAL_UINT32(1U, ab_gecis);
        TEST_ASSERT_EQUAL_UINT32(1U, bc_gecis);
    }

    /* Gecit olmayan satirda duvarin iki yani komsu degil. */
    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecis_var(H(9, 0), H(10, 0)));
    TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var(H(9, 1), H(10, 1)));
    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecis_var(H(19, 1), H(20, 1)));
    TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var(H(19, 2), H(20, 2)));
}

/* Butun gecilebilir hucre ciftleri birbirine ulasir ve en kisa yol
 * YOL_AZAMI_BOY'a sigar (yer robotu ve drone ayri ayri). */
static void butun_ciftler(uint8_t ucan, uint16_t *en_uzun)
{
    static dugum_t hucreler[HRT_DUGUM_SAYISI];
    uint32_t adet = 0U;
    uint32_t a;
    uint32_t b;

    *en_uzun = 0U;
    for (a = 0U; a < HRT_DUGUM_SAYISI; a++)
    {
        if (harita_gecilir((dugum_t)a, ucan) != 0U)
        {
            hucreler[adet] = (dugum_t)a;
            adet++;
        }
    }
    TEST_ASSERT_TRUE(adet > 150U);
    for (a = 0U; a < adet; a++)
    {
        for (b = 0U; b < adet; b++)
        {
            uint16_t const n = yol_bul(hucreler[a], hucreler[b], ucan, NULL, &cal, yol);

            if (n == 0U)
            {
                TEST_FAIL_MESSAGE("ulasilamayan hucre cifti");
            }
            /* Manhattan uzakligindan kisa olamaz. */
            TEST_ASSERT_TRUE(((uint32_t)(n - 1U) * HRT_HUCRE_MM) >=
                             (uint32_t)harita_uzaklik_mm(hucreler[a], hucreler[b]));
            if (n > *en_uzun)
            {
                *en_uzun = n;
            }
        }
    }
}

static void test_butun_ciftler_ulasilir_ve_sinira_sigar(void)
{
    uint16_t yer = 0U;
    uint16_t hava = 0U;

    butun_ciftler(0U, &yer);
    butun_ciftler(1U, &hava);
    TEST_ASSERT_TRUE(yer <= YOL_AZAMI_BOY);
    /* Drone raflarin ustunden gecer: en uzun yolu yer robotununkinden kisa. */
    TEST_ASSERT_TRUE(hava < yer);
}

static void test_drone_raf_ustunden_gecer_disari_cikmaz(void)
{
    dugum_t const raf = harita_raf(0U);
    uint16_t n;

    TEST_ASSERT_EQUAL_UINT8(HRT_RAF, harita_tur(raf));
    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecilir(raf, 0U));
    TEST_ASSERT_EQUAL_UINT8(1U, harita_gecilir(raf, 1U));

    /* Yer robotu rafa giremez, drone girer. */
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(H(0, 1), raf, 0U, NULL, &cal, yol));
    n = yol_bul(H(0, 1), raf, 1U, NULL, &cal, yol);
    yolu_denetle(n, H(0, 1), raf, 1U, NULL);

    /* A'nin alt-sol kosesi (0,0) sarj -> ust-sol (0,9) sarj: drone duz
     * gider (10 dugum); yer robotu kenardaki raflari dolasir. */
    n = yol_bul(H(0, 0), H(0, 9), 1U, NULL, &cal, yol);
    TEST_ASSERT_EQUAL_UINT16(10U, n);
    TEST_ASSERT_TRUE(yol_bul(H(0, 0), H(0, 9), 0U, NULL, &cal, yol) >= 10U);

    /* Dis halka (giris, teslim) yalnizca yer robotu icin; drone depodan cikmaz. */
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(H(0, 5), harita_giris(1U), 1U, NULL, &cal, yol));
    TEST_ASSERT_TRUE(yol_bul(H(0, 5), harita_giris(1U), 0U, NULL, &cal, yol) == 2U);
}

static void test_engeller(void)
{
    uint16_t n;
    uint8_t i;

    /* A|B gecitlerinden ikisi kapali: yol ucuncusunden gecer. */
    (void)memset(engel, 0, sizeof(engel));
    engel[H(10, 1)] = 1U;
    engel[H(10, 4)] = 1U;
    n = yol_bul(H(0, 1), H(12, 1), 0U, engel, &cal, yol);
    yolu_denetle(n, H(0, 1), H(12, 1), 0U, engel);
    {
        uint16_t k;
        uint32_t gecti = 0U;

        for (k = 0U; k < n; k++)
        {
            if (yol[k] == H(10, 8))
            {
                gecti = 1U;
            }
        }
        TEST_ASSERT_EQUAL_UINT32(1U, gecti);
    }

    /* Ucu de kapali: A'dan B'ye yol yok. */
    engel[H(10, 8)] = 1U;
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(H(0, 1), H(12, 1), 0U, engel, &cal, yol));

    /* Hedefin kendisi engelli: yol yok. Baslangic engelli olsa da cikilir
     * (robot kendi hucresinde duruyor). */
    (void)memset(engel, 0, sizeof(engel));
    engel[H(3, 1)] = 1U;
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(H(0, 1), H(3, 1), 0U, engel, &cal, yol));
    engel[H(0, 1)] = 1U;
    n = yol_bul(H(0, 1), H(1, 1), 0U, engel, &cal, yol);
    TEST_ASSERT_EQUAL_UINT16(2U, n);

    /* Koridoru tikayan engel etrafindan dolasilir. */
    (void)memset(engel, 0, sizeof(engel));
    engel[H(2, 1)] = 1U;
    n = yol_bul(H(0, 1), H(4, 1), 0U, engel, &cal, yol);
    yolu_denetle(n, H(0, 1), H(4, 1), 0U, engel);
    TEST_ASSERT_TRUE(n > 5U);

    /* Bos engel dizisi NULL ile ayni yolu verir. */
    (void)memset(engel, 0, sizeof(engel));
    for (i = 0U; i < 3U; i++)
    {
        dugum_t const son = harita_park(i);
        uint16_t const n1 = yol_bul(H(0, 1), son, 0U, NULL, &cal, yol);
        uint16_t const n2 = yol_bul(H(0, 1), son, 0U, engel, &cal, ikinci);

        TEST_ASSERT_EQUAL_UINT16(n1, n2);
        TEST_ASSERT_EQUAL_HEX16_ARRAY(yol, ikinci, n1);
    }
}

/* F8: yol_agac + yol_cikar, butun dugum ciftlerinde yol_bul ile ayni yolu
 * verir (engelsiz ve rastgele engelli, yer robotu ve drone); gecilmeyen
 * hedef, engelli hedef ve gecersiz girdiler 0. */
static void test_agac_yol_bul_ile_ayni(void)
{
    static yol_calisma_t agac;
    uint32_t tur;

    srand(8U);
    for (tur = 0U; tur < 4U; tur++)
    {
        uint8_t const ucan = (uint8_t)(tur & 1U);
        uint8_t const *const eng = (tur < 2U) ? NULL : engel;
        uint32_t a;

        (void)memset(engel, 0, sizeof(engel));
        if (eng != NULL)
        {
            uint32_t i;

            for (i = 0U; i < 60U; i++)
            {
                engel[(uint32_t)rand() % HRT_DUGUM_SAYISI] = 1U;
            }
        }
        for (a = 0U; a < HRT_DUGUM_SAYISI; a++)
        {
            uint32_t b;

            yol_agac((dugum_t)a, ucan, eng, &agac);
            for (b = 0U; b < HRT_DUGUM_SAYISI; b++)
            {
                uint16_t const n1 = yol_bul((dugum_t)a, (dugum_t)b, ucan, eng, &cal, yol);
                uint16_t const n2 = yol_cikar(&agac, (dugum_t)a, (dugum_t)b, ikinci);

                if (n1 != n2)
                {
                    TEST_FAIL_MESSAGE("yol_cikar boyu yol_bul'dan farkli");
                }
                if ((n1 != 0U) && (memcmp(yol, ikinci, n1 * sizeof(dugum_t)) != 0))
                {
                    TEST_FAIL_MESSAGE("yol_cikar yolu yol_bul'dan farkli");
                }
            }
        }
    }

    /* Gecersiz girdiler */
    yol_agac((dugum_t)HRT_DUGUM_SAYISI, 0U, NULL, &agac);
    TEST_ASSERT_EQUAL_UINT16(0U, yol_cikar(&agac, H(0, 1), H(0, 1), yol));
    yol_agac(H(0, 1), 0U, NULL, &agac);
    TEST_ASSERT_EQUAL_UINT16(0U, yol_cikar(&agac, H(0, 2), H(0, 1), yol));   /* baska kok */
    TEST_ASSERT_EQUAL_UINT16(0U, yol_cikar(&agac, H(0, 1), (dugum_t)HRT_DUGUM_SAYISI, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_cikar(NULL, H(0, 1), H(0, 1), yol));
    TEST_ASSERT_EQUAL_UINT16(1U, yol_cikar(&agac, H(0, 1), H(0, 1), yol));
    yol_agac(H(0, 1), 0U, NULL, NULL);                                      /* cokmez */
}

/* Geri cekilme: engelli hucrelerden gecmeden, yasak olmayan en yakin
 * hucreye. */
static void test_en_yakin_serbest_hucre(void)
{
    static uint8_t isaret[HRT_DUGUM_SAYISI];
    dugum_t const bas = H(5, 1);
    uint16_t n;

    /* Hicbir isaret yok: en yakin komsu, 2 dugum. */
    (void)memset(isaret, 0, sizeof(isaret));
    n = yol_en_yakin(bas, 0U, isaret, &cal, yol);
    TEST_ASSERT_EQUAL_UINT16(2U, n);
    TEST_ASSERT_EQUAL_HEX16(bas, yol[0]);
    TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var(bas, yol[1]));

    /* Satir 1 (bas'in yanlari) yasak, sag komsu engelli: sonuc yasak ya da
     * engelli olmayan, engelden gecmeyen bir hucre. */
    {
        int32_t su;
        uint16_t k;

        for (su = 0; su < HRT_SUTUN; su++)
        {
            isaret[H(su, 1)] = YOL_ISARET_YASAK;
        }
        isaret[H(6, 1)] = YOL_ISARET_ENGEL;
        n = yol_en_yakin(bas, 0U, isaret, &cal, yol);
        TEST_ASSERT_TRUE(n >= 2U);
        TEST_ASSERT_EQUAL_UINT8(0U, isaret[yol[n - 1U]]);
        TEST_ASSERT_TRUE(harita_satir(yol[n - 1U]) != 1);
        for (k = 1U; k < n; k++)
        {
            TEST_ASSERT_EQUAL_UINT8(0U, isaret[yol[k]] & YOL_ISARET_ENGEL);
            TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var(yol[k - 1U], yol[k]));
        }
    }

    /* Butun komsular engelli: kacacak yer yok. */
    {
        dugum_t komsu[4];
        uint8_t const adet = harita_komsular(bas, 0U, komsu);
        uint8_t i;

        (void)memset(isaret, 0, sizeof(isaret));
        for (i = 0U; i < adet; i++)
        {
            isaret[komsu[i]] = YOL_ISARET_ENGEL;
        }
        TEST_ASSERT_EQUAL_UINT16(0U, yol_en_yakin(bas, 0U, isaret, &cal, yol));
    }
}

static void test_deterministik_ve_gecersiz_girdiler(void)
{
    dugum_t const bas = harita_giris(1U);
    dugum_t const son = harita_park(5U);
    uint16_t const n1 = yol_bul(bas, son, 0U, NULL, &cal, yol);
    uint16_t const n2 = yol_bul(bas, son, 0U, NULL, &cal, ikinci);
    static uint8_t isaret[HRT_DUGUM_SAYISI];

    TEST_ASSERT_TRUE(n1 > 0U);
    TEST_ASSERT_EQUAL_UINT16(n1, n2);
    TEST_ASSERT_EQUAL_HEX16_ARRAY(yol, ikinci, n1);

    (void)memset(isaret, 0, sizeof(isaret));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul((dugum_t)HRT_YOK, son, 0U, NULL, &cal, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(bas, (dugum_t)HRT_DUGUM_SAYISI, 0U, NULL, &cal, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(bas, son, 0U, NULL, NULL, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(bas, son, 0U, NULL, &cal, NULL));
    /* Gecilmez hedef: raf, blok, dis duvar. */
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(bas, harita_raf(3U), 0U, NULL, &cal, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(bas, H(1, 9), 0U, NULL, &cal, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_bul(bas, H(-1, 0), 0U, NULL, &cal, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_en_yakin((dugum_t)HRT_YOK, 0U, isaret, &cal, yol));
    TEST_ASSERT_EQUAL_UINT16(0U, yol_en_yakin(bas, 0U, NULL, &cal, yol));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ayni_hucre_ve_komsu);
    RUN_TEST(test_depo_degisimi_yalnizca_gecitten);
    RUN_TEST(test_butun_ciftler_ulasilir_ve_sinira_sigar);
    RUN_TEST(test_drone_raf_ustunden_gecer_disari_cikmaz);
    RUN_TEST(test_engeller);
    RUN_TEST(test_en_yakin_serbest_hucre);
    RUN_TEST(test_agac_yol_bul_ile_ayni);
    RUN_TEST(test_deterministik_ve_gecersiz_girdiler);
    return UNITY_END();
}
