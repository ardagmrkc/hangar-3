/* kinematik.c testleri: trapez profil hedefte tam durur, v_max ve a_max'i
 * asmaz, ideal sureye yakin varir (dokuman, "Hareket modeli"). */
#include "unity.h"
#include "kinematik.h"

#include <stdlib.h>

void setUp(void) {}
void tearDown(void) {}

#define DT      KIN_ADIM_MS
#define DV      ((KIN_A_MAX * KIN_ADIM_MS) / 1000U)     /* 2 mm/s / adim */
#define ADIM(ms) ((ms) / DT)                            /* ms'lik sure kac adim */

static pos_t P(int32_t x, int32_t y, int32_t z)
{
    pos_t p = { x, y, z };
    return p;
}

static void test_karekok(void)
{
    static const uint64_t ornek[] = { 0U, 1U, 2U, 3U, 4U, 15U, 16U, 17U, 99U, 100U,
                                      625U, 2625U, 1000000U, 4294967295U,
                                      14400000000ULL, 0x3FFFFFFFFFFFFFFFULL };
    size_t i;

    for (i = 0U; i < sizeof(ornek) / sizeof(ornek[0]); i++)
    {
        uint64_t const r = kin_karekok(ornek[i]);

        TEST_ASSERT_TRUE(r * r <= ornek[i]);
        TEST_ASSERT_TRUE((r + 1U) * (r + 1U) > ornek[i]);
    }
}

/* Parcayi sonuna kadar surer; her adimda sinirlari denetler.
 * Dondurur: adim sayisi. */
static uint32_t sur(pos_t bas, pos_t son, uint32_t v_max)
{
    kin_parca_t p;
    uint32_t adim = 0U;
    uint32_t onceki_hiz = 0U;
    uint32_t onceki_yol = 0U;
    uint32_t varildi = 0U;

    kin_parca_baslat(&p, bas, son);
    while ((varildi == 0U) && (adim < ADIM(1000000U)))
    {
        varildi = kin_adim(&p, v_max, KIN_A_MAX, DT);
        adim++;
        TEST_ASSERT_TRUE(p.hiz <= v_max);
        TEST_ASSERT_TRUE(p.yol_um >= onceki_yol);                  /* geri gitmez */
        TEST_ASSERT_TRUE(p.yol_um <= p.boy_mm * 1000U);            /* asmaz */
        TEST_ASSERT_TRUE((uint32_t)abs((int)p.hiz - (int)onceki_hiz) <= DV);  /* a_max */
        onceki_hiz = p.hiz;
        onceki_yol = p.yol_um;
    }
    TEST_ASSERT_EQUAL_UINT32(1U, varildi);
    TEST_ASSERT_EQUAL_UINT32(0U, p.hiz);
    TEST_ASSERT_EQUAL_INT32(son.x_mm, kin_konum(&p).x_mm);
    TEST_ASSERT_EQUAL_INT32(son.y_mm, kin_konum(&p).y_mm);
    TEST_ASSERT_EQUAL_INT32(son.z_mm, kin_konum(&p).z_mm);
    return adim;
}

/* Surekli trapez profilin suresi (ms). */
static uint32_t ideal_ms(uint32_t boy_mm, uint32_t v_max)
{
    uint64_t const hizlanma_yolu = ((uint64_t)v_max * v_max) / KIN_A_MAX;   /* v^2/a: iki rampa */
    uint32_t t;

    if ((uint64_t)boy_mm >= hizlanma_yolu)
    {
        t = (uint32_t)((((uint64_t)boy_mm - hizlanma_yolu) * 1000U) / v_max) +
            ((2U * v_max * 1000U) / KIN_A_MAX);
    }
    else
    {
        t = 2U * kin_karekok(((uint64_t)boy_mm * 1000000U) / KIN_A_MAX);
    }
    return t;
}

static void test_trapez_hedefte_tam_durur_ve_sinirlari_asmaz(void)
{
    static const uint32_t boylar[] = { 1U, 2U, 3U, 7U, 10U, 49U, 100U, 1000U, 1500U,
                                       4000U, 6000U, 12345U, 24000U, 40000U, 100000U };
    static const uint32_t hizlar[] = { 500U, 800U, 1000U, 1500U, 2000U, 2500U };
    size_t i;
    size_t j;

    for (i = 0U; i < sizeof(boylar) / sizeof(boylar[0]); i++)
    {
        for (j = 0U; j < sizeof(hizlar) / sizeof(hizlar[0]); j++)
        {
            uint32_t const adim = sur(P(1000, 2000, 0), P(1000 + (int32_t)boylar[i], 2000, 0), hizlar[j]);
            uint32_t const ideal = ideal_ms(boylar[i], hizlar[j]);

            /* Ayrik adim: ideal sureden en fazla ~3 adim fazla. */
            TEST_ASSERT_TRUE(adim * DT <= ideal + (3U * DT));
        }
    }
}

static void test_ters_yon_ve_dikey(void)
{
    (void)sur(P(102000, 22000, 0), P(42000, 22000, 0), 1500U);    /* -x */
    (void)sur(P(2000, 2000, 0), P(2000, -4000, 0), 2000U);         /* -y, koridora */
    (void)sur(P(6000, 6000, 0), P(6000, 6000, 4500), 500U);        /* catal yukari */
    (void)sur(P(6000, 6000, 4500), P(6000, 6000, 0), 500U);        /* asagi */
    (void)sur(P(2000, 2000, 6000), P(22000, 18000, 6000), 2500U);  /* drone capraz */
}

static void test_hiz_vektoru(void)
{
    kin_parca_t p;
    int16_t vx;
    int16_t vy;
    int16_t vz;
    uint32_t i;

    /* 3-4-5 ucgeni: vx = 0.6 v, vy = 0.8 v */
    kin_parca_baslat(&p, P(0, 0, 6000), P(30000, 40000, 6000));
    TEST_ASSERT_EQUAL_UINT32(50000U, p.boy_mm);
    for (i = 0U; i < ADIM(3000U); i++)      /* 2,5 s'de 2500 mm/s'ye cikar */
    {
        (void)kin_adim(&p, 2500U, KIN_A_MAX, DT);
    }
    TEST_ASSERT_EQUAL_UINT32(2500U, p.hiz);
    kin_hiz_vektoru(&p, &vx, &vy, &vz);
    TEST_ASSERT_EQUAL_INT16(1500, vx);
    TEST_ASSERT_EQUAL_INT16(2000, vy);
    TEST_ASSERT_EQUAL_INT16(0, vz);

    kin_parca_baslat(&p, P(50000, 0, 0), P(10000, 0, 0));
    for (i = 0U; i < ADIM(500U); i++)
    {
        (void)kin_adim(&p, 2000U, KIN_A_MAX, DT);
    }
    kin_hiz_vektoru(&p, &vx, &vy, &vz);
    TEST_ASSERT_EQUAL_INT16(-500, vx);      /* 0,5 s x 1000 mm/s^2 */
    TEST_ASSERT_EQUAL_INT16(0, vy);
}

static void test_estop_durdurur_sonra_devam(void)
{
    kin_parca_t p;
    pos_t once;
    uint32_t i;
    uint32_t varildi = 0U;

    kin_parca_baslat(&p, P(0, 2000, 0), P(20000, 2000, 0));
    for (i = 0U; i < ADIM(1000U); i++)
    {
        (void)kin_adim(&p, 1500U, KIN_A_MAX, DT);
    }
    TEST_ASSERT_TRUE(p.hiz > 0U);
    kin_durdur(&p);
    once = kin_konum(&p);
    TEST_ASSERT_EQUAL_UINT32(0U, p.hiz);
    TEST_ASSERT_EQUAL_INT32(once.x_mm, kin_konum(&p).x_mm);

    /* Sifir hizdan a_max ile yeniden hizlanir ve hedefe varir. */
    (void)kin_adim(&p, 1500U, KIN_A_MAX, DT);
    TEST_ASSERT_EQUAL_UINT32(DV, p.hiz);
    for (i = 0U; (i < ADIM(50000U)) && (varildi == 0U); i++)
    {
        varildi = kin_adim(&p, 1500U, KIN_A_MAX, DT);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, varildi);
    TEST_ASSERT_EQUAL_INT32(20000, kin_konum(&p).x_mm);
}

static void test_sinir_durumlari(void)
{
    kin_parca_t p;
    int16_t vx = 7;
    int16_t vy = 7;
    int16_t vz = 7;

    /* sifir boylu parca hemen varilmis */
    kin_parca_baslat(&p, P(5, 5, 5), P(5, 5, 5));
    TEST_ASSERT_EQUAL_UINT32(1U, kin_adim(&p, 1000U, KIN_A_MAX, DT));
    kin_hiz_vektoru(&p, &vx, &vy, &vz);
    TEST_ASSERT_EQUAL_INT16(0, vx);

    /* v_max 0: ilerlemez */
    kin_parca_baslat(&p, P(0, 0, 0), P(1000, 0, 0));
    TEST_ASSERT_EQUAL_UINT32(0U, kin_adim(&p, 0U, KIN_A_MAX, DT));
    TEST_ASSERT_EQUAL_UINT32(0U, p.yol_um);

    /* NULL */
    TEST_ASSERT_EQUAL_UINT32(1U, kin_adim(NULL, 1000U, KIN_A_MAX, DT));
    kin_parca_baslat(NULL, P(0, 0, 0), P(1, 0, 0));
    kin_durdur(NULL);
    kin_hiz_vektoru(NULL, &vx, &vy, &vz);
    TEST_ASSERT_EQUAL_INT32(0, kin_konum(NULL).x_mm);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_karekok);
    RUN_TEST(test_trapez_hedefte_tam_durur_ve_sinirlari_asmaz);
    RUN_TEST(test_ters_yon_ve_dikey);
    RUN_TEST(test_hiz_vektoru);
    RUN_TEST(test_estop_durdurur_sonra_devam);
    RUN_TEST(test_sinir_durumlari);
    return UNITY_END();
}
