/* fleet_gen.c testleri: HNG-F-01 (12-16 robotluk, 3 depoya dagitilmis,
 * tohumla tekrarlanabilir filo), F4 haritasindaki yerlesim kurallari.
 * F6: isletme filosu 12-13 (16 kimlikten 3'u servis robotunun), sonda depo
 * basina bir servis robotu kendi park yerinde: toplam 15-16. */
#include "unity.h"
#include "fleet_gen.h"
#include "harita.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static robot_t filo[HNG_AZAMI_ROBOT];

static uint32_t sabit_tip(uint8_t tip)
{
    return ((tip == HNG_ROBOT_YUKLEYICI) || (tip == HNG_ROBOT_KONTROL)) ? 1U : 0U;
}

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
    uint32_t const isletme_azami = HNG_AZAMI_ROBOT - HNG_SERVIS_ROBOT_SAYISI;
    uint32_t t;

    for (t = 1U; t <= 2000U; t++)
    {
        uint8_t const n = filo_uret(t * 2654435761U, filo);
        uint8_t const isletme = (uint8_t)(n - HNG_SERVIS_ROBOT_SAYISI);

        TEST_ASSERT_TRUE((isletme >= HNG_ASGARI_ROBOT) && (isletme <= isletme_azami));
        TEST_ASSERT_TRUE(n <= HNG_AZAMI_ROBOT);
        gorulen[isletme]++;
    }
    for (t = HNG_ASGARI_ROBOT; t <= isletme_azami; t++)
    {
        TEST_ASSERT_TRUE(gorulen[t] > 0);
    }
}

/* Bir filonun butun kurallarini denetler (fleet_gen.h, filo_uret). */
static void filo_kurallarini_denetle(uint32_t tohum)
{
    uint8_t const n = filo_uret(tohum, filo);
    int tip_sayisi[HNG_ROBOT_TIP_SAYISI] = { 0 };
    int depo_sayisi[HNG_DEPO_SAYISI] = { 0 };
    uint8_t teslim_dolu[HRT_RAMPA_SAYISI] = { 0U, 0U };
    robot_t bos;
    uint8_t i;
    uint8_t j;

    (void)memset(&bos, 0, sizeof(bos));

    for (i = 0U; i < n; i++)
    {
        robot_t const *r = &filo[i];
        dugum_t const yer = harita_konumdan(r->pos);
        pos_t const merkez = harita_merkez(yer);

        TEST_ASSERT_EQUAL_HEX8(HNG_DUGUM_ROBOT_ILK + i, r->id);
        TEST_ASSERT_TRUE(r->type < HNG_ROBOT_TIP_SAYISI);
        TEST_ASSERT_TRUE(r->depot < HNG_DEPO_SAYISI);
        TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_IDLE, r->state);
        TEST_ASSERT_EQUAL_HEX16(filo_tip_yetenekleri(r->type), r->caps);
        TEST_ASSERT_EQUAL_HEX16(HNG_CAP_HEPSI, r->caps_override);
        TEST_ASSERT_EQUAL_UINT16(0U, r->job_id);
        TEST_ASSERT_EQUAL_HEX16(0xFFFFU, r->hedef_dugum);

        /* Hucre merkezinde, yerde. */
        TEST_ASSERT_TRUE(yer != (dugum_t)HRT_YOK);
        TEST_ASSERT_EQUAL_INT32(merkez.x_mm, r->pos.x_mm);
        TEST_ASSERT_EQUAL_INT32(merkez.y_mm, r->pos.y_mm);
        TEST_ASSERT_EQUAL_INT32(0, r->pos.z_mm);

        if (r->type == HNG_ROBOT_YUKLEYICI)
        {
            /* Teslim yerinin iki yuvasinda, C deposuna sayilir. */
            TEST_ASSERT_EQUAL_UINT8(HRT_TESLIM, harita_tur(yer));
            TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_C, r->depot);
            TEST_ASSERT_EQUAL_UINT8(100U, r->battery_pct);
            teslim_dolu[(yer == harita_teslim(0U)) ? 0U : 1U]++;
        }
        else if (r->type == HNG_ROBOT_KONTROL)
        {
            TEST_ASSERT_EQUAL_HEX16(harita_kontrol(), yer);
            TEST_ASSERT_EQUAL_UINT8(harita_depo(yer), r->depot);
            TEST_ASSERT_EQUAL_UINT8(100U, r->battery_pct);
        }
        else if (r->type == HNG_ROBOT_SERVIS)
        {
            /* F6: son uc kimlik, depo basina bir, servis park yerinde. */
            TEST_ASSERT_TRUE(i >= (n - HNG_SERVIS_ROBOT_SAYISI));
            TEST_ASSERT_EQUAL_UINT8(i - (n - HNG_SERVIS_ROBOT_SAYISI), r->depot);
            TEST_ASSERT_EQUAL_HEX16(harita_servis_parki(r->depot), yer);
            TEST_ASSERT_EQUAL_UINT8(HRT_PARK, harita_tur(yer));
            TEST_ASSERT_EQUAL_UINT8(harita_depo(yer), r->depot);
            TEST_ASSERT_EQUAL_UINT8(100U, r->battery_pct);
        }
        else
        {
            /* Hareketli: koridorda, kendi deposunda, batarya %60-100. */
            TEST_ASSERT_EQUAL_UINT8(HRT_KORIDOR, harita_tur(yer));
            TEST_ASSERT_EQUAL_UINT8(harita_depo(yer), r->depot);
            TEST_ASSERT_TRUE((r->battery_pct >= 60U) && (r->battery_pct <= 100U));
        }

        /* Iki robot ayni hucrede olamaz. */
        for (j = 0U; j < i; j++)
        {
            TEST_ASSERT_TRUE(harita_konumdan(filo[j].pos) != yer);
        }

        tip_sayisi[r->type]++;
        depo_sayisi[r->depot]++;
    }

    /* 3 TASIYICI, 2 YUKLEYICI (birer yuva), 1 KONTROL, diger tiplerden en az bir. */
    TEST_ASSERT_TRUE(tip_sayisi[HNG_ROBOT_TASIYICI] >= 3);
    TEST_ASSERT_EQUAL_INT(2, tip_sayisi[HNG_ROBOT_YUKLEYICI]);
    TEST_ASSERT_EQUAL_UINT8(1U, teslim_dolu[0]);
    TEST_ASSERT_EQUAL_UINT8(1U, teslim_dolu[1]);
    TEST_ASSERT_EQUAL_INT(1, tip_sayisi[HNG_ROBOT_KONTROL]);
    TEST_ASSERT_EQUAL_INT((int)HNG_SERVIS_ROBOT_SAYISI, tip_sayisi[HNG_ROBOT_SERVIS]);
    for (i = 0U; i < HNG_ROBOT_TIP_SAYISI; i++)
    {
        TEST_ASSERT_TRUE(tip_sayisi[i] >= 1);
    }
    /* C'de en az YUKLEYICI'ler var; toplam adet tutar. */
    TEST_ASSERT_TRUE(depo_sayisi[HNG_DEPO_C] >= 2);
    TEST_ASSERT_EQUAL_INT(n, depo_sayisi[0] + depo_sayisi[1] + depo_sayisi[2]);

    /* Filo disindaki kayitlar sifir. */
    for (i = n; i < HNG_AZAMI_ROBOT; i++)
    {
        TEST_ASSERT_EQUAL_MEMORY(&bos, &filo[i], sizeof(bos));
    }
}

/* Hareketli robotlar zamanla her depoya duser (rastgele koridor). */
static void test_hareketliler_uc_depoya_dagilir(void)
{
    int gorulen[HNG_DEPO_SAYISI] = { 0 };
    uint32_t t;
    uint8_t i;

    for (t = 1U; t <= 50U; t++)
    {
        uint8_t const n = filo_uret(t * 104729U, filo);

        for (i = 0U; i < n; i++)
        {
            if (sabit_tip(filo[i].type) == 0U)
            {
                gorulen[filo[i].depot]++;
            }
        }
    }
    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        TEST_ASSERT_TRUE(gorulen[i] > 50);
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
    RUN_TEST(test_hareketliler_uc_depoya_dagilir);
    RUN_TEST(test_tip_yetenekleri_dokumanla_ayni);
    RUN_TEST(test_yetenek_bagimliliklari);
    return UNITY_END();
}
