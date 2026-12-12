/* Paylasilan kaynak kurallari (kilit.h): global kilit sirasi JobTable (1)
 * -> Reservation (2) -> Inventory (3), ozyineleme yok, kilit tutarken
 * bloklama yok; sayan semaforlar (ChargeSem x3, DockSem) baslangic 2.
 * Son test butun firmware modullerinin (Dispatcher, robot davranisi,
 * envanter, rezervasyon, is tablosu) siparisli bir dunyada bu kurallara
 * uydugunu ve hicbir kilidi tutulu birakmadigini denetler.
 *
 * Not: kartta kilit.c FreeRTOS mutex'leriyle ayni kurallari uygular; PC'de
 * tests/host/kilit_host.c ihlalleri sayar. */
#include "unity.h"
#include "kilit.h"
#include "dunya_host.h"
#include "dispatcher.h"
#include "envanter.h"
#include "is_tablosu.h"
#include "rezervasyon.h"

#include <string.h>

void setUp(void)
{
    kilit_baslat();
}

void tearDown(void)
{
    TEST_ASSERT_EQUAL_HEX32(0U, kilit_tutulan());
}

static void test_sirayla_alma_serbest(void)
{
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_IS_TABLOSU));
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_REZERVASYON));
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_ENVANTER));
    TEST_ASSERT_EQUAL_HEX32((1UL << 1) | (1UL << 2) | (1UL << 3), kilit_tutulan());
    kilit_birak(KILIT_ENVANTER);
    kilit_birak(KILIT_REZERVASYON);
    kilit_birak(KILIT_IS_TABLOSU);

    /* Arada atlamak da serbest: 1 -> 3, 2 -> 3. */
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_IS_TABLOSU));
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_ENVANTER));
    kilit_birak(KILIT_ENVANTER);
    kilit_birak(KILIT_IS_TABLOSU);
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_REZERVASYON));
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_ENVANTER));
    kilit_birak(KILIT_ENVANTER);
    kilit_birak(KILIT_REZERVASYON);

    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
    TEST_ASSERT_EQUAL_UINT32(2U, g_kilit.alinan[KILIT_IS_TABLOSU]);
    TEST_ASSERT_EQUAL_UINT32(3U, g_kilit.alinan[KILIT_ENVANTER]);
}

/* Buyuk numarali kilit tutarken kucuk ya da esit numarali alinamaz. */
static void test_ters_sira_ve_ozyineleme_reddedilir(void)
{
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_ENVANTER));
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_al(KILIT_IS_TABLOSU));
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_al(KILIT_REZERVASYON));
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_al(KILIT_ENVANTER));        /* ozyineleme */
    TEST_ASSERT_EQUAL_HEX32(1UL << 3, kilit_tutulan());             /* hicbiri alinmadi */
    kilit_birak(KILIT_ENVANTER);
    TEST_ASSERT_EQUAL_UINT32(3U, g_kilit.sira_ihlali);

    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_REZERVASYON));
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_al(KILIT_IS_TABLOSU));
    kilit_birak(KILIT_REZERVASYON);
    TEST_ASSERT_EQUAL_UINT32(4U, g_kilit.sira_ihlali);

    /* Gecersiz kimlik yok sayilir. */
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_al((kilit_id_t)0));
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_al((kilit_id_t)KILIT_SAYISI));
    kilit_birak((kilit_id_t)KILIT_SAYISI);
}

/* Mutex tutarken bloklayan bekleme hatadir. */
static void test_kilit_tutarken_bloklama(void)
{
    kilit_bekleme_denetimi();
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_REZERVASYON));
    kilit_bekleme_denetimi();
    kilit_birak(KILIT_REZERVASYON);
    TEST_ASSERT_EQUAL_UINT32(1U, g_kilit.sira_ihlali);
}

static void test_sayan_semaforlar(void)
{
    uint32_t k;

    for (k = 0U; k < KAYNAK_SAYISI; k++)
    {
        kaynak_id_t const id = (kaynak_id_t)k;

        TEST_ASSERT_EQUAL_UINT32(2U, kaynak_bos(id));
        TEST_ASSERT_EQUAL_UINT32(1U, kaynak_al(id));
        TEST_ASSERT_EQUAL_UINT32(1U, kaynak_al(id));
        TEST_ASSERT_EQUAL_UINT32(0U, kaynak_al(id));                /* bloklamaz, reddeder */
        TEST_ASSERT_EQUAL_UINT32(0U, kaynak_bos(id));
        kaynak_ver(id);
        TEST_ASSERT_EQUAL_UINT32(1U, kaynak_bos(id));
        kaynak_ver(id);
        kaynak_ver(id);                                             /* fazla verme tasmaz */
        TEST_ASSERT_EQUAL_UINT32(2U, kaynak_bos(id));
    }
    TEST_ASSERT_EQUAL_UINT32(KAYNAK_SAYISI, g_kilit.kaynak_red);

    TEST_ASSERT_EQUAL_UINT32(1U, kaynak_al(KAYNAK_RAMPA));
    kaynaklari_sifirla();
    TEST_ASSERT_EQUAL_UINT32(KAYNAK_RAMPA_BASLANGIC, kaynak_bos(KAYNAK_RAMPA));
    TEST_ASSERT_EQUAL_UINT32(0U, kaynak_al((kaynak_id_t)KAYNAK_SAYISI));
    TEST_ASSERT_EQUAL_UINT32(0U, kaynak_bos((kaynak_id_t)KAYNAK_SAYISI));
}

/* JobTable tutulurken (Dispatcher'in adimi) rezervasyon ve envanter
 * cagrilabilir; is tablosu kilidi alinmadan birakilmaz. */
static void test_is_tablosu_kilidi_altinda_moduller(void)
{
    is_tablosu_t *t;

    harita_baslat();
    rez_sifirla();
    env_baslat(1U);
    is_tablosu_sifirla();

    t = is_tablosu_kilitle();
    TEST_ASSERT_NOT_NULL(t);
    TEST_ASSERT_EQUAL_HEX32(1UL << KILIT_IS_TABLOSU, kilit_tutulan());
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(0x10U, REZ_KATMAN_YER, harita_dugum(0, 1)));
    TEST_ASSERT_EQUAL_UINT32(1U, env_tutarli());
    TEST_ASSERT_TRUE(env_giris_ekle(0U, 0U) != 0U);
    TEST_ASSERT_EQUAL_HEX32(1UL << KILIT_IS_TABLOSU, kilit_tutulan());
    is_tablosu_birak();

    /* Is tablosu kilidi tutulurken ikinci kez alinamaz. */
    t = is_tablosu_kilitle();
    TEST_ASSERT_NOT_NULL(t);
    TEST_ASSERT_NULL(is_tablosu_kilitle());
    is_tablosu_birak();
    TEST_ASSERT_EQUAL_UINT32(1U, g_kilit.sira_ihlali);
}

/* Siparisli dunyada her adimdan sonra hicbir kilit tutulu degil, sira
 * hic bozulmuyor, zaman asimi yok; semaforlar tutanlarla uyusuyor. */
static void test_siparisli_dunyada_kurallar(void)
{
    static dunya_t w;
    uint32_t son = 0U;
    uint32_t verilen = 0U;
    dsp_ozet_t o;

    dunya_kur(&w, 73U);
    while (w.simdi_ms < 900000U)        /* 15 dakika */
    {
        dunya_adim(&w, 1U, NULL);
        TEST_ASSERT_EQUAL_HEX32(0U, kilit_tutulan());
        TEST_ASSERT_TRUE(dispatcher_ozet(&o));
        if (((w.simdi_ms - son) >= 3000U) && (verilen < 40U) &&
            ((o.siparis_alinan - o.siparis_teslim - o.siparis_basarisiz) < 12U))
        {
            (void)dispatcher_komut(DSP_KOMUT_SIPARIS, (uint8_t)(verilen % ENV_SKU_SAYISI),
                                   (uint16_t)(5U + (verilen * 13U)), w.simdi_ms);
            verilen++;
            son = w.simdi_ms;
        }
        if ((w.simdi_ms % 1000U) == 0U)
        {
            uint32_t sarj[HNG_DEPO_SAYISI] = { 0U, 0U, 0U };
            uint32_t dock = 0U;
            uint8_t k;

            for (k = 0U; k < w.adet; k++)
            {
                dock += w.davranis[k].dock_alindi;
                if (w.davranis[k].sarj_alindi != 0U)
                {
                    sarj[w.davranis[k].sarj_depo]++;
                }
            }
            for (k = 0U; k < HNG_DEPO_SAYISI; k++)
            {
                TEST_ASSERT_EQUAL_UINT32(KAYNAK_SARJ_BASLANGIC,
                                         kaynak_bos((kaynak_id_t)(KAYNAK_SARJ_A + k)) + sarj[k]);
            }
            TEST_ASSERT_TRUE((kaynak_bos(KAYNAK_RAMPA) + dock) <= KAYNAK_RAMPA_BASLANGIC);
        }
    }
    TEST_ASSERT_TRUE(o.siparis_teslim > 0U);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.zaman_asimi);
    TEST_ASSERT_EQUAL_UINT32(0U, g_rez.kilit_hatasi);
    TEST_ASSERT_EQUAL_UINT32(0U, g_env.kilit_hatasi);
    TEST_ASSERT_TRUE(g_kilit.alinan[KILIT_IS_TABLOSU] > 0U);
    TEST_ASSERT_TRUE(g_kilit.alinan[KILIT_REZERVASYON] > 0U);
    TEST_ASSERT_TRUE(g_kilit.alinan[KILIT_ENVANTER] > 0U);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_sirayla_alma_serbest);
    RUN_TEST(test_ters_sira_ve_ozyineleme_reddedilir);
    RUN_TEST(test_kilit_tutarken_bloklama);
    RUN_TEST(test_sayan_semaforlar);
    RUN_TEST(test_is_tablosu_kilidi_altinda_moduller);
    RUN_TEST(test_siparisli_dunyada_kurallar);
    return UNITY_END();
}
