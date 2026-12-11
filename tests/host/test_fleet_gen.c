/* fleet_gen.c testleri: HNG-F-01 (12-16 robotluk, 3 depoya dagitilmis,
 * tohumla tekrarlanabilir filo). */
#include "unity.h"
#include "fleet_gen.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static robot_t filo[HNG_AZAMI_ROBOT];

static void test_ayni_tohum_ayni_filo(void)
{
    robot_t ikinci[HNG_AZAMI_ROBOT];
    uint8_t const a = filo_uret(12345U, filo);
    uint8_t const b = filo_uret(12345U, ikinci);

    TEST_ASSERT_EQUAL_UINT8(a, b);
    TEST_ASSERT_EQUAL_MEMORY(filo, ikinci, sizeof(filo));
}

static void test_farkli_tohum_farkli_filo(void)
{
    robot_t ikinci[HNG_AZAMI_ROBOT];

    (void)filo_uret(1U, filo);
    (void)filo_uret(2U, ikinci);
    TEST_ASSERT_TRUE(memcmp(filo, ikinci, sizeof(filo)) != 0);
}

static void test_tohum_sifir_de_deterministik(void)
{
    robot_t ikinci[HNG_AZAMI_ROBOT];
    uint8_t const a = filo_uret(0U, filo);

    TEST_ASSERT_EQUAL_UINT8(a, filo_uret(0U, ikinci));
    TEST_ASSERT_EQUAL_MEMORY(filo, ikinci, sizeof(filo));
}

static void test_adet_12_ile_16_arasi_ve_hepsi_gorulur(void)
{
    int gorulen[HNG_AZAMI_ROBOT + 1U] = { 0 };
    uint32_t t;

    for (t = 1U; t <= 2000U; t++)
    {
        uint8_t const n = filo_uret(t * 2654435761U, filo);
        TEST_ASSERT_TRUE((n >= HNG_ASGARI_ROBOT) && (n <= HNG_AZAMI_ROBOT));
        gorulen[n]++;
    }
    for (t = HNG_ASGARI_ROBOT; t <= HNG_AZAMI_ROBOT; t++)
    {
        TEST_ASSERT_TRUE(gorulen[t] > 0);
    }
}

/* Bir filonun butun kurallarini denetler. */
static void filo_kurallarini_denetle(uint32_t tohum)
{
    uint8_t const n = filo_uret(tohum, filo);
    int tasiyici[HNG_DEPO_SAYISI] = { 0 };
    int yukleyici[HNG_DEPO_SAYISI] = { 0 };
    int tip_sayisi[HNG_ROBOT_TIP_SAYISI] = { 0 };
    robot_t bos;
    uint8_t i;
    uint8_t j;

    (void)memset(&bos, 0, sizeof(bos));

    for (i = 0U; i < n; i++)
    {
        robot_t const *r = &filo[i];
        int32_t const yerel_x = r->pos.x_mm - ((int32_t)r->depot * HNG_DEPO_ARALIGI_MM);

        TEST_ASSERT_EQUAL_HEX8(HNG_DUGUM_ROBOT_ILK + i, r->id);
        TEST_ASSERT_TRUE(r->type < HNG_ROBOT_TIP_SAYISI);
        TEST_ASSERT_TRUE(r->depot < HNG_DEPO_SAYISI);
        TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_IDLE, r->state);
        TEST_ASSERT_EQUAL_HEX16(filo_tip_yetenekleri(r->type), r->caps);
        TEST_ASSERT_EQUAL_HEX16(HNG_CAP_HEPSI, r->caps_override);
        TEST_ASSERT_TRUE((r->battery_pct >= 60U) && (r->battery_pct <= 100U));
        TEST_ASSERT_EQUAL_UINT16(0U, r->job_id);

        /* Hucre merkezi: 2000 + 4000 i, i = 0..5; z = 0 */
        TEST_ASSERT_TRUE((yerel_x >= 2000) && (yerel_x <= 22000));
        TEST_ASSERT_EQUAL_INT32(0, (yerel_x - 2000) % HNG_HUCRE_MM);
        TEST_ASSERT_TRUE((r->pos.y_mm >= 2000) && (r->pos.y_mm <= 22000));
        TEST_ASSERT_EQUAL_INT32(0, (r->pos.y_mm - 2000) % HNG_HUCRE_MM);
        TEST_ASSERT_EQUAL_INT32(0, r->pos.z_mm);

        /* Iki robot ayni hucrede olamaz. */
        for (j = 0U; j < i; j++)
        {
            TEST_ASSERT_FALSE((filo[j].pos.x_mm == r->pos.x_mm) && (filo[j].pos.y_mm == r->pos.y_mm));
        }

        tip_sayisi[r->type]++;
        if (r->type == HNG_ROBOT_TASIYICI)
        {
            tasiyici[r->depot]++;
        }
        if (r->type == HNG_ROBOT_YUKLEYICI)
        {
            yukleyici[r->depot]++;
        }
    }

    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        TEST_ASSERT_TRUE(tasiyici[i] >= 1);
        TEST_ASSERT_TRUE(yukleyici[i] >= 1);
    }
    for (i = 0U; i < HNG_ROBOT_TIP_SAYISI; i++)
    {
        TEST_ASSERT_TRUE(tip_sayisi[i] >= 1);
    }
    /* Filo disindaki kayitlar sifir. */
    for (i = n; i < HNG_AZAMI_ROBOT; i++)
    {
        TEST_ASSERT_EQUAL_MEMORY(&bos, &filo[i], sizeof(bos));
    }
}

static void test_filo_kurallari_bircok_tohumda(void)
{
    uint32_t t;

    for (t = 0U; t < 500U; t++)
    {
        filo_kurallarini_denetle(t * 7919U);
    }
    filo_kurallarini_denetle(0xFFFFFFFFU);
}

static void test_tip_yetenekleri_dokumanla_ayni(void)
{
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_DETECT,
                            filo_tip_yetenekleri(HNG_ROBOT_GEZGIN));
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_CARRY,
                            filo_tip_yetenekleri(HNG_ROBOT_TASIYICI));
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_MOVE | HNG_CAP_CARRY | HNG_CAP_HEAVY,
                            filo_tip_yetenekleri(HNG_ROBOT_AGIR));
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_CARRY | HNG_CAP_HAZMAT | HNG_CAP_DETECT,
                            filo_tip_yetenekleri(HNG_ROBOT_HAZMAT));
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_COUNT,
                            filo_tip_yetenekleri(HNG_ROBOT_SAYIM));
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_SCAN | HNG_CAP_INSPECT,
                            filo_tip_yetenekleri(HNG_ROBOT_KONTROL));
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_CARRY | HNG_CAP_LOAD,
                            filo_tip_yetenekleri(HNG_ROBOT_YUKLEYICI));
    TEST_ASSERT_EQUAL_HEX16(0U, filo_tip_yetenekleri(HNG_ROBOT_TIP_SAYISI));
    TEST_ASSERT_EQUAL_HEX16(0U, filo_tip_yetenekleri(0xFFU));
}

/* Yetenek bagimliliklari (HNG-F-05): CARRY -> MOVE, HEAVY -> CARRY,
 * HAZMAT -> CARRY. Dokumandaki tabloda yalnizca YUKLEYICI (rampada sabit,
 * MOVE yok) CARRY -> MOVE kuralina uymuyor; bu bilinen bir tutarsizlik. */
static void test_yetenek_bagimliliklari(void)
{
    uint8_t t;

    for (t = 0U; t < HNG_ROBOT_TIP_SAYISI; t++)
    {
        uint16_t const c = filo_tip_yetenekleri(t);

        if ((c & HNG_CAP_HEAVY) != 0U)
        {
            TEST_ASSERT_TRUE((c & HNG_CAP_CARRY) != 0U);
        }
        if ((c & HNG_CAP_HAZMAT) != 0U)
        {
            TEST_ASSERT_TRUE((c & HNG_CAP_CARRY) != 0U);
        }
        if (((c & HNG_CAP_CARRY) != 0U) && (t != HNG_ROBOT_YUKLEYICI))
        {
            TEST_ASSERT_TRUE((c & HNG_CAP_MOVE) != 0U);
        }
    }
    TEST_ASSERT_EQUAL_HEX16(0U, filo_tip_yetenekleri(HNG_ROBOT_YUKLEYICI) & HNG_CAP_MOVE);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ayni_tohum_ayni_filo);
    RUN_TEST(test_farkli_tohum_farkli_filo);
    RUN_TEST(test_tohum_sifir_de_deterministik);
    RUN_TEST(test_adet_12_ile_16_arasi_ve_hepsi_gorulur);
    RUN_TEST(test_filo_kurallari_bircok_tohumda);
    RUN_TEST(test_tip_yetenekleri_dokumanla_ayni);
    RUN_TEST(test_yetenek_bagimliliklari);
    return UNITY_END();
}
