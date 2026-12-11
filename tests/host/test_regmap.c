/* regmap.c testleri: ICD register haritasi. */
#include "unity.h"
#include "regmap.h"

#include <string.h>

static regmap_goruntu_t g;
static regmap_ayarlar_t a;

static robot_t ornek_robot(uint8_t k)
{
    robot_t r;

    (void)memset(&r, 0, sizeof(r));
    r.id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
    r.type = (uint8_t)(k % HNG_ROBOT_TIP_SAYISI);
    r.depot = (uint8_t)(k % HNG_DEPO_SAYISI);
    r.state = HNG_RDURUM_MOVING;
    r.caps = (uint16_t)(0x0100U + k);
    r.caps_override = 0xFFFFU;
    r.pos.x_mm = 40000 + (int32_t)k;
    r.pos.y_mm = -4000;                 /* transfer koridoru: negatif y */
    r.pos.z_mm = 4500;
    r.battery_pct = (uint8_t)(80U + k);
    r.fault_code = (uint8_t)k;
    r.job_id = (uint16_t)(1000U + k);
    r.job_epoch = (uint16_t)(7U + k);
    return r;
}

void setUp(void)
{
    uint8_t k;

    (void)memset(&g, 0, sizeof(g));
    g.sistem_durumu = HNG_SISTEM_RUN;
    g.calisma_s = 0x00012345U;
    g.depo_modu[0] = HNG_MOD_NORMAL;
    g.depo_modu[1] = HNG_MOD_YANGIN;
    g.depo_modu[2] = HNG_MOD_BAKIM;
    g.cpu_yuku_binde = 314U;
    g.aktif_is = 3U;
    g.bekleyen_is = 4U;
    g.log_kaybi = 5U;
    g.polis_kaybi = 6U;
    g.min_bos_tampon = 17U;
    g.oturum[0] = 0x1122U;
    g.oturum[1] = 0x3344U;
    g.oturum[2] = 0x5566U;
    g.oturum[3] = 0x7788U;
    g.son_reset = HNG_RESET_PIN;
    g.surum_ozeti = 0xDEADBEEFU;
    g.robot_sayisi = 13U;
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        g.robotlar[k] = ornek_robot(k);
        g.etkin_yetenek[k] = (uint16_t)(0x0010U + k);
        g.hb_yasi_ms[k] = (uint16_t)(100U * k);
    }
    regmap_ayarlar_varsayilan(&a);
}

void tearDown(void) {}

static void test_varsayilan_ayarlar(void)
{
    TEST_ASSERT_EQUAL_UINT16(100U, a.telem_periyot_ms);
    TEST_ASSERT_EQUAL_UINT16(HNG_LOG_INFO, a.log_seviyesi);
    TEST_ASSERT_EQUAL_UINT32(0U, a.rng_tohumu);
    TEST_ASSERT_EQUAL_UINT8(0U, a.estop_istendi);
    TEST_ASSERT_EQUAL_UINT8(0U, a.telemetri_acik);
    TEST_ASSERT_EQUAL_UINT8(0U, a.log_akisi_acik);
    regmap_ayarlar_varsayilan(NULL);    /* cokmemeli */
}

static void test_sistem_blogu_tek_istekte(void)
{
    uint16_t r[REG_IN_SISTEM_BOYU];
    uint16_t const beklenen[REG_IN_SISTEM_BOYU] =
    {
        0x0200U, HNG_SISTEM_RUN, 0x0001U, 0x2345U, 13U,
        HNG_MOD_NORMAL, HNG_MOD_YANGIN, HNG_MOD_BAKIM, 314U, 3U, 4U, 5U, 6U, 17U,
        0x1122U, 0x3344U, 0x5566U, 0x7788U, HNG_RESET_PIN, 0U, 0xDEADU, 0xBEEFU
    };

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, 0U, REG_IN_SISTEM_BOYU, r));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(beklenen, r, REG_IN_SISTEM_BOYU);
}

static void test_robot_blogu_kodlamasi(void)
{
    uint16_t blok[REG_ROBOT_BLOK_BOYU];
    robot_t const r = ornek_robot(2U);
    /* x = 40002 = 0x00009C42, y = -4000 = 0xFFFFF060, z = 4500 = 0x00001194 */
    uint16_t const beklenen[REG_ROBOT_BLOK_BOYU] =
    {
        0x1202U, 0x0201U, 0x0102U, 0xABCDU, 0x0000U, 0x9C42U, 0xFFFFU, 0xF060U,
        0x0000U, 0x1194U, 0x5202U, 1002U, 9U, 1234U, 0U, 0U
    };

    regmap_robot_kodla(&r, 0xABCDU, 1234U, blok);
    TEST_ASSERT_EQUAL_HEX16_ARRAY(beklenen, blok, REG_ROBOT_BLOK_BOYU);
}

/* GUI robot bloklarini (100-355) uc istekte okur: 125 + 125 + 6. */
static void test_robot_bloklari_uc_istekte(void)
{
    uint16_t hepsi[REG_IN_ROBOT_BOYU];
    uint16_t blok[REG_ROBOT_BLOK_BOYU];
    uint8_t k;

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, 100U, 125U, &hepsi[0]));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, 225U, 125U, &hepsi[125]));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, 350U, 6U, &hepsi[250]));

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        if (k < g.robot_sayisi)
        {
            regmap_robot_kodla(&g.robotlar[k], g.etkin_yetenek[k], g.hb_yasi_ms[k], blok);
        }
        else
        {
            (void)memset(blok, 0, sizeof(blok));    /* filoda yok: blok sifir */
        }
        TEST_ASSERT_EQUAL_HEX16_ARRAY(blok, &hepsi[k * REG_ROBOT_BLOK_BOYU], REG_ROBOT_BLOK_BOYU);
    }
}

static void test_sonraki_faz_bloklari_sifir_okunur(void)
{
    uint16_t r[REG_IN_SECURE_RESP_BOYU];
    uint16_t sifir[REG_IN_SECURE_RESP_BOYU];

    (void)memset(sifir, 0, sizeof(sifir));
    (void)memset(r, 0xAA, sizeof(r));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_FAULT_RECORD, REG_IN_FAULT_RECORD_BOYU, r));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(sifir, r, REG_IN_FAULT_RECORD_BOYU);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_TIMING_TABLE, REG_IN_TIMING_TABLE_BOYU, r));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(sifir, r, REG_IN_TIMING_TABLE_BOYU);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_SECURE_RESP, REG_IN_SECURE_RESP_BOYU, r));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(sifir, r, REG_IN_SECURE_RESP_BOYU);
}

static void test_input_adres_hatalari_cikisa_dokunmaz(void)
{
    /* { adres, adet }: bosluklar, blok sinirlarini asan araliklar, tasma */
    static const uint16_t kotu[][2] =
    {
        { 22U, 1U }, { 21U, 2U }, { 0U, 23U }, { 99U, 1U }, { 99U, 2U }, { 356U, 1U },
        { 350U, 7U }, { 399U, 1U }, { 431U, 2U }, { 432U, 1U }, { 499U, 1U }, { 559U, 2U },
        { 560U, 1U }, { 1999U, 1U }, { 2071U, 2U }, { 2072U, 1U }, { 0xFFFFU, 1U },
        { 0xFFFFU, 125U }, { 0U, 0U }
    };
    uint16_t r[4] = { 0xAAAAU, 0xAAAAU, 0xAAAAU, 0xAAAAU };
    size_t i;

    for (i = 0U; i < (sizeof(kotu) / sizeof(kotu[0])); i++)
    {
        TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, kotu[i][0], kotu[i][1], r));
    }
    TEST_ASSERT_EQUAL_HEX16(0xAAAAU, r[0]);
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(NULL, 0U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 0U, 1U, NULL));
}

static void test_holding_oku_yaz(void)
{
    uint16_t const yeni[REG_HR_SAYISI] = { 250U, HNG_LOG_DEBUG, 0xCAFEU, 0xF00DU };
    uint16_t r[REG_HR_SAYISI];

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_yaz(&a, 0U, REG_HR_SAYISI, yeni));
    TEST_ASSERT_EQUAL_UINT16(250U, a.telem_periyot_ms);
    TEST_ASSERT_EQUAL_UINT16(HNG_LOG_DEBUG, a.log_seviyesi);
    TEST_ASSERT_EQUAL_HEX32(0xCAFEF00DU, a.rng_tohumu);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_oku(&a, 0U, REG_HR_SAYISI, r));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(yeni, r, REG_HR_SAYISI);

    /* Tohumun yarilari ayri ayri yazilabilir (FC06). */
    r[0] = 0x0001U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_yaz(&a, REG_HR_RNG_SEED + 1U, 1U, r));
    TEST_ASSERT_EQUAL_HEX32(0xCAFE0001U, a.rng_tohumu);
    r[0] = 0x0000U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_yaz(&a, REG_HR_RNG_SEED, 1U, r));
    TEST_ASSERT_EQUAL_HEX32(0x00000001U, a.rng_tohumu);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_oku(&a, REG_HR_RNG_SEED + 1U, 1U, r));
    TEST_ASSERT_EQUAL_HEX16(0x0001U, r[0]);
}

static void test_holding_deger_sinirlari(void)
{
    uint16_t d[1];

    d[0] = 49U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, d));
    d[0] = 1001U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, d));
    d[0] = 50U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, d));
    d[0] = 1000U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, d));
    d[0] = HNG_LOG_DEBUG + 1U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_holding_yaz(&a, REG_HR_LOG_LEVEL, 1U, d));
    TEST_ASSERT_EQUAL_UINT16(1000U, a.telem_periyot_ms);
    TEST_ASSERT_EQUAL_UINT16(HNG_LOG_INFO, a.log_seviyesi);
}

/* Bir deger gecersizse hicbiri yazilmaz. */
static void test_holding_yazimi_atomik(void)
{
    uint16_t const karisik[3] = { 500U, 9U, 0x1234U };
    regmap_ayarlar_t once;

    once = a;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_holding_yaz(&a, 0U, 3U, karisik));
    TEST_ASSERT_EQUAL_MEMORY(&once, &a, sizeof(a));
}

static void test_holding_adres_hatalari(void)
{
    uint16_t r[8] = { 0 };

    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 4U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 0U, 5U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 1000U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 0U, 0U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_yaz(&a, 3U, 2U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_yaz(&a, 1000U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(NULL, 0U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_yaz(&a, 0U, 1U, NULL));
}

static void test_coil_oku_yaz(void)
{
    uint8_t b[REG_COIL_SAYISI];

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_TELEMETRY_ENABLE, 1U));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_LOG_STREAM_ENABLE, 1U));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_oku(&a, 0U, REG_COIL_SAYISI, b));
    TEST_ASSERT_EQUAL_UINT8(0U, b[0]);
    TEST_ASSERT_EQUAL_UINT8(1U, b[1]);
    TEST_ASSERT_EQUAL_UINT8(1U, b[2]);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_LOG_STREAM_ENABLE, 0U));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_oku(&a, 2U, 1U, b));
    TEST_ASSERT_EQUAL_UINT8(0U, b[0]);

    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_coil_yaz(&a, 1U, 2U));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_yaz(&a, REG_COIL_SAYISI, 1U));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_oku(&a, 2U, 2U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_oku(&a, 0U, 0U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_oku(NULL, 0U, 1U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_yaz(NULL, 0U, 1U));
}

/* HNG-S-02: E-STOP sifresiz kurulur, kaldirmak kimlik dogrulama ister. */
static void test_estop_kilitlenir(void)
{
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_ESTOP_ENGAGE, 0U));   /* zaten kapali */
    TEST_ASSERT_EQUAL_UINT8(0U, a.estop_istendi);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_ESTOP_ENGAGE, 1U));
    TEST_ASSERT_EQUAL_UINT8(1U, a.estop_istendi);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_ESTOP_ENGAGE, 1U));   /* tekrar: sorun yok */
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_coil_yaz(&a, REG_COIL_ESTOP_ENGAGE, 0U));
    TEST_ASSERT_EQUAL_UINT8(1U, a.estop_istendi);
}

static void test_discrete_inputlar(void)
{
    uint8_t b[REG_DI_SAYISI];

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_discrete_oku(&g, 0U, REG_DI_SAYISI, b));
    TEST_ASSERT_EQUAL_UINT8(0U, b[REG_DI_ESTOP_ACTIVE]);
    TEST_ASSERT_EQUAL_UINT8(0U, b[REG_DI_ANY_FAULT]);
    TEST_ASSERT_EQUAL_UINT8(0U, b[REG_DI_SECURE_SESSION_READY]);
    TEST_ASSERT_EQUAL_UINT8(0U, b[REG_DI_LAST_BOOT_WAS_FAULT]);

    /* Filo disindaki robotun FAULT durumu sayilmaz. */
    g.robotlar[15].state = HNG_RDURUM_FAULT;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_discrete_oku(&g, REG_DI_ANY_FAULT, 1U, b));
    TEST_ASSERT_EQUAL_UINT8(0U, b[0]);

    g.sistem_durumu = HNG_SISTEM_ESTOP;
    g.robotlar[12].state = HNG_RDURUM_FAULT;
    g.guvenli_oturum_hazir = 7U;
    g.son_acilis_fault = 1U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_discrete_oku(&g, 0U, REG_DI_SAYISI, b));
    TEST_ASSERT_EQUAL_UINT8(1U, b[0]);
    TEST_ASSERT_EQUAL_UINT8(1U, b[1]);
    TEST_ASSERT_EQUAL_UINT8(1U, b[2]);
    TEST_ASSERT_EQUAL_UINT8(1U, b[3]);

    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_discrete_oku(&g, 3U, 2U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_discrete_oku(NULL, 0U, 1U, b));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_varsayilan_ayarlar);
    RUN_TEST(test_sistem_blogu_tek_istekte);
    RUN_TEST(test_robot_blogu_kodlamasi);
    RUN_TEST(test_robot_bloklari_uc_istekte);
    RUN_TEST(test_sonraki_faz_bloklari_sifir_okunur);
    RUN_TEST(test_input_adres_hatalari_cikisa_dokunmaz);
    RUN_TEST(test_holding_oku_yaz);
    RUN_TEST(test_holding_deger_sinirlari);
    RUN_TEST(test_holding_yazimi_atomik);
    RUN_TEST(test_holding_adres_hatalari);
    RUN_TEST(test_coil_oku_yaz);
    RUN_TEST(test_estop_kilitlenir);
    RUN_TEST(test_discrete_inputlar);
    return UNITY_END();
}
