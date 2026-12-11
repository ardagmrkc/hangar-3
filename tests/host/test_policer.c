/* policer.c testleri: jeton kovasinin sinir davranisi (dokuman, birim
 * test listesi "policer"). */
#include "unity.h"
#include "policer.h"

void setUp(void) {}
void tearDown(void) {}

static kova_t k;

static int ust_uste(uint32_t n, uint32_t simdi)
{
    int gecen = 0;
    uint32_t i;

    for (i = 0U; i < n; i++)
    {
        gecen += kova_izin(&k, simdi);
    }
    return gecen;
}

static void test_dolu_baslar_kapasite_kadar_patlama(void)
{
    kova_baslat(&k, 100U, 20U, 0U);
    TEST_ASSERT_EQUAL_INT(20, ust_uste(20U, 0U));
    TEST_ASSERT_EQUAL_INT(0, kova_izin(&k, 0U));
    TEST_ASSERT_EQUAL_UINT32(1U, k.dusurulen);
}

static void test_100hz_her_10_msde_bir_jeton(void)
{
    kova_baslat(&k, 100U, 20U, 0U);
    (void)ust_uste(20U, 0U);
    TEST_ASSERT_EQUAL_INT(0, kova_izin(&k, 9U));
    TEST_ASSERT_EQUAL_INT(1, kova_izin(&k, 10U));    /* 9 + 1 ms: tam 1 jeton */
    TEST_ASSERT_EQUAL_INT(0, kova_izin(&k, 10U));
    TEST_ASSERT_EQUAL_INT(1, kova_izin(&k, 20U));
}

/* 10 s boyunca her ms'de bir istek: gecen = kapasite + 100/s x 10 s. */
static void test_uzun_vadede_oran_asilmaz(void)
{
    int gecen = 0;
    uint32_t t;

    kova_baslat(&k, 100U, 20U, 0U);
    for (t = 0U; t < 10000U; t++)
    {
        gecen += kova_izin(&k, t);
    }
    TEST_ASSERT_EQUAL_INT(20 + 999, gecen);
    TEST_ASSERT_EQUAL_UINT32(10000U - (uint32_t)gecen, k.dusurulen);
}

static void test_sayac_tasmasi(void)
{
    uint32_t const bas = 0xFFFFFFF0U;

    kova_baslat(&k, 100U, 5U, bas);
    (void)ust_uste(5U, bas);
    TEST_ASSERT_EQUAL_INT(0, kova_izin(&k, bas + 5U));
    /* 0xFFFFFFF5 -> 0x00000003: 14 ms gecti (birikmis 5 ms ile 1,9 jeton) */
    TEST_ASSERT_EQUAL_INT(1, kova_izin(&k, 0x00000003U));
    TEST_ASSERT_EQUAL_INT(0, kova_izin(&k, 0x00000003U));
}

static void test_uzun_bosluk_kapasiteyi_asmaz(void)
{
    kova_baslat(&k, 100U, 20U, 0U);
    (void)ust_uste(20U, 0U);
    TEST_ASSERT_EQUAL_INT(20, ust_uste(25U, 1000000000U));
    TEST_ASSERT_EQUAL_INT(20, ust_uste(25U, 0xFFFFFFFFU));
}

static void test_parametre_sinirlari(void)
{
    kova_baslat(&k, 0U, 0U, 0U);
    TEST_ASSERT_EQUAL_UINT32(1U, k.oran_hz);
    TEST_ASSERT_EQUAL_UINT32(1U, k.kapasite);
    TEST_ASSERT_EQUAL_INT(1, kova_izin(&k, 0U));
    TEST_ASSERT_EQUAL_INT(0, kova_izin(&k, 999U));
    TEST_ASSERT_EQUAL_INT(1, kova_izin(&k, 1000U));

    kova_baslat(&k, 0xFFFFFFFFU, 0xFFFFFFFFU, 0U);
    TEST_ASSERT_EQUAL_UINT32(KOVA_ORAN_AZAMI, k.oran_hz);
    TEST_ASSERT_EQUAL_UINT32(KOVA_KAPASITE_AZAMI, k.kapasite);
    TEST_ASSERT_EQUAL_INT(1, kova_izin(&k, 0xFFFFFFFFU));

    kova_baslat(NULL, 100U, 20U, 0U);
    TEST_ASSERT_EQUAL_INT(0, kova_izin(NULL, 0U));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dolu_baslar_kapasite_kadar_patlama);
    RUN_TEST(test_100hz_her_10_msde_bir_jeton);
    RUN_TEST(test_uzun_vadede_oran_asilmaz);
    RUN_TEST(test_sayac_tasmasi);
    RUN_TEST(test_uzun_bosluk_kapasiteyi_asmaz);
    RUN_TEST(test_parametre_sinirlari);
    return UNITY_END();
}
