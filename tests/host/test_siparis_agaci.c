/* siparis_agaci.c testleri: dokumandaki karar agacinin her dali ve tam
 * yollar (paketsiz, paketli, hasarli, stok yok, stok bekleme, kontrol
 * tablasi dolu). Karar fonksiyonu saf oldugu icin dallar tek tek denenir. */
#include "unity.h"
#include "siparis_agaci.h"
#include "is_tablosu.h"
#include "envanter.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static agac_girdi_t girdi(uint8_t adim)
{
    agac_girdi_t g;

    (void)memset(&g, 0, sizeof(g));
    g.adim = adim;
    g.km = 10U;
    g.otomatik_stok = 1U;
    return g;
}

static void karar_bekle(const agac_karar_t *k, uint8_t eylem, uint8_t is_tur, uint8_t sonraki, uint8_t neden)
{
    TEST_ASSERT_EQUAL_UINT8(eylem, k->eylem);
    TEST_ASSERT_EQUAL_UINT8(is_tur, k->is_tur);
    TEST_ASSERT_EQUAL_UINT8(sonraki, k->sonraki_adim);
    TEST_ASSERT_EQUAL_UINT8(neden, k->neden);
}

/* Paketsiz urun: SEC -> PICK -> INSPECT -> TRANSFER -> LOAD -> teslim. */
static void test_paketsiz_tam_yol(void)
{
    agac_girdi_t g = girdi(SIP_ADIM_SEC);
    agac_karar_t k;

    g.urun_var = 1U;
    g.k_yer_var = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IS, IS_TUR_PICK, SIP_ADIM_PICK, SIP_NEDEN_YOK);

    g = girdi(SIP_ADIM_PICK);
    g.is_bitti = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IS, IS_TUR_INSPECT, SIP_ADIM_INSPECT, SIP_NEDEN_YOK);

    g = girdi(SIP_ADIM_INSPECT);
    g.is_bitti = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IS, IS_TUR_TRANSFER, SIP_ADIM_TRANSFER, SIP_NEDEN_YOK);

    g = girdi(SIP_ADIM_TRANSFER);
    g.is_bitti = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IS, IS_TUR_LOAD, SIP_ADIM_LOAD, SIP_NEDEN_YOK);
    TEST_ASSERT_EQUAL_UINT8(KARGO_ARDA, k.kargo);

    g = girdi(SIP_ADIM_LOAD);
    g.is_bitti = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_TESLIM, 0U, SIP_ADIM_BITTI, SIP_NEDEN_YOK);
    TEST_ASSERT_EQUAL_UINT8(KARGO_ARDA, k.kargo);
}

/* Paketli urun kontrolu atlar: dogrudan rampaya (kontrol tablasi gerekmez). */
static void test_paketli_kontrolu_atlar(void)
{
    agac_girdi_t g = girdi(SIP_ADIM_SEC);
    agac_karar_t k;

    g.urun_var = 1U;
    g.paketli = 1U;
    g.k_yer_var = 0U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IS, IS_TUR_TRANSFER, SIP_ADIM_TRANSFER, SIP_NEDEN_YOK);
}

/* Hasarli mi? -- evet: iade rafi, baska stok ara (SEC'e donus). */
static void test_hasarli_iade_ve_yeniden_sec(void)
{
    agac_girdi_t g = girdi(SIP_ADIM_INSPECT);
    agac_karar_t k;

    g.is_bitti = 1U;
    g.hasarli = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IADE, IS_TUR_IADE, SIP_ADIM_SEC, SIP_NEDEN_YOK);
    TEST_ASSERT_EQUAL_UINT8(KARGO_YOK, k.kargo);

    /* Hasar yalnizca INSPECT adiminda anlam tasir. */
    g = girdi(SIP_ADIM_PICK);
    g.is_bitti = 1U;
    g.hasarli = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_IS, IS_TUR_INSPECT, SIP_ADIM_INSPECT, SIP_NEDEN_YOK);
}

/* Stokta var mi? -- hayir. Otomatik giris kapaliysa hemen STOK_YOK;
 * aciksa en fazla AGAC_STOK_BEKLEME_MS beklenir (sonlu sure, HNG-F-03). */
static void test_stok_yok_ve_stok_bekleme(void)
{
    agac_girdi_t g = girdi(SIP_ADIM_SEC);
    agac_karar_t k;

    g.otomatik_stok = 0U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_BASARISIZ, 0U, SIP_ADIM_SEC, SIP_NEDEN_STOK_YOK);

    g.otomatik_stok = 1U;
    g.stok_bekleme_ms = 0U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_STOK_BEKLE, 0U, SIP_ADIM_SEC, SIP_NEDEN_YOK);

    g.stok_bekleme_ms = AGAC_STOK_BEKLEME_MS - 1U;
    k = siparis_karar(&g);
    TEST_ASSERT_EQUAL_UINT8(AGAC_STOK_BEKLE, k.eylem);

    g.stok_bekleme_ms = AGAC_STOK_BEKLEME_MS;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_BASARISIZ, 0U, SIP_ADIM_SEC, SIP_NEDEN_STOK_YOK);
}

/* Kontrol tablasi dolu: urun ayrili kalir, yer acilinca PICK. */
static void test_kontrol_tablasi_dolu_bekler(void)
{
    agac_girdi_t g = girdi(SIP_ADIM_SEC);
    agac_karar_t k;

    g.urun_var = 1U;
    g.k_yer_var = 0U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_BEKLE, 0U, SIP_ADIM_SEC, SIP_NEDEN_YOK);
}

/* Adimin isi bitmeden adim degismez. */
static void test_is_surerken_bekler(void)
{
    static const uint8_t adimlar[] = { SIP_ADIM_PICK, SIP_ADIM_INSPECT, SIP_ADIM_TRANSFER, SIP_ADIM_LOAD };
    uint32_t i;

    for (i = 0U; i < sizeof(adimlar); i++)
    {
        agac_girdi_t g = girdi(adimlar[i]);
        agac_karar_t const k = (g.hasarli = 1U, siparis_karar(&g));

        karar_bekle(&k, AGAC_BEKLE, 0U, adimlar[i], SIP_NEDEN_YOK);
    }
}

static void test_kargo_ve_gecersiz_girdi(void)
{
    agac_girdi_t g = girdi(SIP_ADIM_TRANSFER);
    agac_karar_t k;

    TEST_ASSERT_EQUAL_UINT8(KARGO_ARDA, siparis_kargo(0U));
    TEST_ASSERT_EQUAL_UINT8(KARGO_ARDA, siparis_kargo(ENV_ARDA_KM_AZAMI));
    TEST_ASSERT_EQUAL_UINT8(KARGO_BASKA, siparis_kargo(ENV_ARDA_KM_AZAMI + 1U));
    TEST_ASSERT_EQUAL_UINT8(KARGO_BASKA, siparis_kargo(2000U));

    g.is_bitti = 1U;
    g.km = ENV_ARDA_KM_AZAMI + 1U;
    k = siparis_karar(&g);
    TEST_ASSERT_EQUAL_UINT8(KARGO_BASKA, k.kargo);

    /* Bitmis siparis ve bilinmeyen adim: bir sey yapilmaz. */
    g = girdi(SIP_ADIM_BITTI);
    g.is_bitti = 1U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_BEKLE, 0U, SIP_ADIM_BITTI, SIP_NEDEN_YOK);
    g.adim = 0x77U;
    k = siparis_karar(&g);
    karar_bekle(&k, AGAC_BEKLE, 0U, 0x77U, SIP_NEDEN_YOK);

    k = siparis_karar(NULL);
    karar_bekle(&k, AGAC_BEKLE, 0U, SIP_ADIM_SEC, SIP_NEDEN_YOK);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_paketsiz_tam_yol);
    RUN_TEST(test_paketli_kontrolu_atlar);
    RUN_TEST(test_hasarli_iade_ve_yeniden_sec);
    RUN_TEST(test_stok_yok_ve_stok_bekleme);
    RUN_TEST(test_kontrol_tablasi_dolu_bekler);
    RUN_TEST(test_is_surerken_bekler);
    RUN_TEST(test_kargo_ve_gecersiz_girdi);
    return UNITY_END();
}
