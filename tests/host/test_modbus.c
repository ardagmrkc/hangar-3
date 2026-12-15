/* modbus_pdu.c testleri: MBAP cerceveleme, FC01/02/03/04/05/06/16 ve
 * exception kodlari. Beklenen baytlar Modbus spesifikasyonundaki
 * formatlara gore elle yazildi. */
#include "unity.h"
#include "modbus_pdu.h"
#include "kripto.h"

#include <string.h>

static regmap_goruntu_t g;
static regmap_ayarlar_t a;
static modbus_baglam_t b;
static uint8_t cevap[MB_ADU_AZAMI];

void setUp(void)
{
    (void)memset(&g, 0, sizeof(g));
    g.sistem_durumu = HNG_SISTEM_RUN;
    g.calisma_s = 3600U;
    g.robot_sayisi = 1U;
    g.robotlar[0].id = 0x10U;
    g.robotlar[0].type = HNG_ROBOT_TASIYICI;
    regmap_ayarlar_varsayilan(&a);
    b.goruntu = &g;
    b.ayarlar = &a;
    (void)memset(cevap, 0xEE, sizeof(cevap));
}

void tearDown(void) {}

/* tid 0x1234, unit 1 ile istek ADU'su kurar; ADU boyunu dondurur. */
static size_t adu(uint8_t *tampon, const uint8_t *pdu, size_t pdu_boyu)
{
    tampon[0] = 0x12U;
    tampon[1] = 0x34U;
    tampon[2] = 0x00U;
    tampon[3] = 0x00U;
    tampon[4] = (uint8_t)((pdu_boyu + 1U) >> 8U);
    tampon[5] = (uint8_t)(pdu_boyu + 1U);
    tampon[6] = MB_UNIT_ID;
    (void)memcpy(&tampon[7], pdu, pdu_boyu);
    return 7U + pdu_boyu;
}

static size_t isle(const uint8_t *pdu, size_t pdu_boyu)
{
    uint8_t istek[MB_ADU_AZAMI];
    size_t const n = adu(istek, pdu, pdu_boyu);

    return modbus_isle(istek, n, cevap, &b, 0);
}

static void hata_bekle(const uint8_t *pdu, size_t pdu_boyu, uint8_t kod)
{
    uint8_t const beklenen[9] = { 0x12U, 0x34U, 0x00U, 0x00U, 0x00U, 0x03U, MB_UNIT_ID,
                                  (uint8_t)(pdu[0] | 0x80U), kod };

    TEST_ASSERT_EQUAL_size_t(9U, isle(pdu, pdu_boyu));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, cevap, 9U);
}

/* ---- Cerceveleme --------------------------------------------------------- */

static void test_adu_bul_eksik_ve_tam(void)
{
    uint8_t const fc04[] = { 0x04U, 0x00U, 0x00U, 0x00U, 0x01U };
    uint8_t akis[2U * MB_ADU_AZAMI];
    size_t const n = adu(akis, fc04, sizeof(fc04));
    size_t boy = 0U;
    size_t i;

    for (i = 0U; i < n; i++)
    {
        TEST_ASSERT_EQUAL_INT(MB_ADU_EKSIK, modbus_adu_bul(akis, i, &boy));
    }
    TEST_ASSERT_EQUAL_INT(MB_ADU_TAM, modbus_adu_bul(akis, n, &boy));
    TEST_ASSERT_EQUAL_size_t(12U, boy);

    /* Ard arda iki ADU: ilki ayrilir. */
    (void)adu(&akis[n], fc04, sizeof(fc04));
    TEST_ASSERT_EQUAL_INT(MB_ADU_TAM, modbus_adu_bul(akis, 2U * n, &boy));
    TEST_ASSERT_EQUAL_size_t(n, boy);
}

static void test_adu_bul_gecersiz(void)
{
    uint8_t t[MB_ADU_AZAMI] = { 0 };
    size_t boy = 0U;

    t[2] = 0x00U; t[3] = 0x01U;     /* protocol id 1 */
    TEST_ASSERT_EQUAL_INT(MB_ADU_GECERSIZ, modbus_adu_bul(t, 4U, &boy));
    TEST_ASSERT_EQUAL_INT(MB_ADU_GECERSIZ, modbus_adu_bul(t, 7U, &boy));

    t[3] = 0x00U;
    t[5] = 1U;                      /* length 1: fonksiyon kodu yok */
    TEST_ASSERT_EQUAL_INT(MB_ADU_GECERSIZ, modbus_adu_bul(t, 7U, &boy));
    t[4] = 0x00U; t[5] = 0xFFU;     /* length 255: PDU 254 > 253 */
    TEST_ASSERT_EQUAL_INT(MB_ADU_GECERSIZ, modbus_adu_bul(t, 7U, &boy));
    t[5] = 0xFEU;                   /* length 254: en buyuk gecerli */
    TEST_ASSERT_EQUAL_INT(MB_ADU_EKSIK, modbus_adu_bul(t, 7U, &boy));
    TEST_ASSERT_EQUAL_INT(MB_ADU_TAM, modbus_adu_bul(t, MB_ADU_AZAMI, &boy));
    TEST_ASSERT_EQUAL_size_t(MB_ADU_AZAMI, boy);

    TEST_ASSERT_EQUAL_INT(MB_ADU_GECERSIZ, modbus_adu_bul(NULL, 7U, &boy));
    TEST_ASSERT_EQUAL_INT(MB_ADU_GECERSIZ, modbus_adu_bul(t, 7U, NULL));
}

static void test_gecersiz_adu_cevapsiz(void)
{
    uint8_t const fc04[] = { 0x04U, 0x00U, 0x00U, 0x00U, 0x01U };
    uint8_t istek[MB_ADU_AZAMI];
    size_t const n = adu(istek, fc04, sizeof(fc04));

    TEST_ASSERT_EQUAL_size_t(0U, modbus_isle(istek, n - 1U, cevap, &b, 0));   /* eksik */
    TEST_ASSERT_EQUAL_size_t(0U, modbus_isle(istek, n + 1U, cevap, &b, 0));   /* fazla */
    istek[3] = 0x01U;
    TEST_ASSERT_EQUAL_size_t(0U, modbus_isle(istek, n, cevap, &b, 0));        /* protocol id */
    istek[3] = 0x00U;
    TEST_ASSERT_EQUAL_size_t(0U, modbus_isle(NULL, n, cevap, &b, 0));
    TEST_ASSERT_EQUAL_size_t(0U, modbus_isle(istek, n, NULL, &b, 0));
    TEST_ASSERT_EQUAL_size_t(0U, modbus_isle(istek, n, cevap, NULL, 0));
}

/* ---- Okumalar ------------------------------------------------------------ */

static void test_fc04_fw_surumu_bayt_bayt(void)
{
    uint8_t const pdu[] = { 0x04U, 0x00U, 0x00U, 0x00U, 0x01U };
    uint8_t const beklenen[] = { 0x12U, 0x34U, 0x00U, 0x00U, 0x00U, 0x05U, 0x01U,
                                 0x04U, 0x02U, 0x02U, 0x00U };

    TEST_ASSERT_EQUAL_size_t(sizeof(beklenen), isle(pdu, sizeof(pdu)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, cevap, sizeof(beklenen));
}

static void test_fc04_uptime_high_low(void)
{
    uint8_t const pdu[] = { 0x04U, 0x00U, 0x02U, 0x00U, 0x02U };
    uint8_t const beklenen[] = { 0x04U, 0x04U, 0x00U, 0x00U, 0x0EU, 0x10U };   /* 3600 = 0x00000E10 */

    TEST_ASSERT_EQUAL_size_t(13U, isle(pdu, sizeof(pdu)));
    TEST_ASSERT_EQUAL_HEX8(0x07U, cevap[5]);    /* length = unit + 6 */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, &cevap[7], sizeof(beklenen));
}

/* En buyuk cevap: 125 register = 250 bayt veri, ADU 259 bayt. */
static void test_fc04_125_register(void)
{
    uint8_t const pdu[] = { 0x04U, 0x00U, 0x64U, 0x00U, 0x7DU };   /* 100, 125 */

    TEST_ASSERT_EQUAL_size_t(259U, isle(pdu, sizeof(pdu)));
    TEST_ASSERT_EQUAL_HEX8(0x00U, cevap[4]);
    TEST_ASSERT_EQUAL_HEX8(0xFDU, cevap[5]);    /* 253 */
    TEST_ASSERT_EQUAL_HEX8(250U, cevap[8]);
    TEST_ASSERT_EQUAL_HEX8(0x10U, cevap[9]);    /* robot 0: id */
    TEST_ASSERT_EQUAL_HEX8(HNG_ROBOT_TASIYICI, cevap[10]);
}

static void test_fc03_holding(void)
{
    uint8_t const pdu[] = { 0x03U, 0x00U, 0x00U, 0x00U, 0x04U };
    /* TELEM 2 (500 Hz), LOG_LEVEL 2, RNG_SEED 0 */
    uint8_t const beklenen[] = { 0x03U, 0x08U, 0x00U, 0x02U, 0x00U, 0x02U, 0x00U, 0x00U, 0x00U, 0x00U };

    TEST_ASSERT_EQUAL_size_t(17U, isle(pdu, sizeof(pdu)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, &cevap[7], sizeof(beklenen));
}

static void test_fc01_fc02_bit_paketleme(void)
{
    uint8_t const fc01[] = { 0x01U, 0x00U, 0x00U, 0x00U, 0x03U };
    uint8_t const fc02[] = { 0x02U, 0x00U, 0x00U, 0x00U, 0x04U };

    a.estop_istendi = 1U;
    a.telemetri_acik = 0U;              /* acilista 1 (F3) */
    a.log_akisi_acik = 1U;              /* coil 0 ve 2 -> 0b101 */
    TEST_ASSERT_EQUAL_size_t(10U, isle(fc01, sizeof(fc01)));
    TEST_ASSERT_EQUAL_HEX8(0x01U, cevap[7]);
    TEST_ASSERT_EQUAL_HEX8(0x01U, cevap[8]);    /* bayt sayisi */
    TEST_ASSERT_EQUAL_HEX8(0x05U, cevap[9]);

    g.sistem_durumu = HNG_SISTEM_ESTOP;
    g.son_acilis_fault = 1U;            /* DI 0 ve 3 -> 0b1001 */
    TEST_ASSERT_EQUAL_size_t(10U, isle(fc02, sizeof(fc02)));
    TEST_ASSERT_EQUAL_HEX8(0x02U, cevap[7]);
    TEST_ASSERT_EQUAL_HEX8(0x09U, cevap[9]);
}

/* ---- Yazmalar ------------------------------------------------------------ */

static void test_fc16_yaz_ve_geri_oku(void)
{
    uint8_t const fc16[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x02U, 0x04U,
                             0x00U, 0xC8U, 0x00U, 0x03U };
    uint8_t const fc03[] = { 0x03U, 0x00U, 0x00U, 0x00U, 0x02U };
    uint8_t const beklenen[] = { 0x12U, 0x34U, 0x00U, 0x00U, 0x00U, 0x06U, 0x01U,
                                 0x10U, 0x00U, 0x00U, 0x00U, 0x02U };
    /* F7: RNG_SEED duz yoldan yazilamaz; dort register'lik yazim atomik reddedilir */
    uint8_t const fc16_tohum[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x04U, 0x08U,
                                   0x00U, 0x64U, 0x00U, 0x01U, 0x12U, 0x34U, 0x56U, 0x78U };

    TEST_ASSERT_EQUAL_size_t(sizeof(beklenen), isle(fc16, sizeof(fc16)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, cevap, sizeof(beklenen));
    TEST_ASSERT_EQUAL_UINT16(200U, a.telem_periyot_ms);
    TEST_ASSERT_EQUAL_UINT16(HNG_LOG_DEBUG, a.log_seviyesi);

    TEST_ASSERT_EQUAL_size_t(13U, isle(fc03, sizeof(fc03)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&fc16[6], &cevap[9], 4U);

    hata_bekle(fc16_tohum, sizeof(fc16_tohum), MB_HATA_ADRES);
    TEST_ASSERT_EQUAL_UINT16(200U, a.telem_periyot_ms);
    TEST_ASSERT_EQUAL_HEX32(0U, a.rng_tohumu);
}

static void test_fc06_yankilanir(void)
{
    uint8_t const pdu[] = { 0x06U, 0x00U, 0x00U, 0x03U, 0xE8U };   /* TELEM = 1000 */

    TEST_ASSERT_EQUAL_size_t(12U, isle(pdu, sizeof(pdu)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(pdu, &cevap[7], sizeof(pdu));
    TEST_ASSERT_EQUAL_UINT16(1000U, a.telem_periyot_ms);
}

static void test_fc05_coil(void)
{
    uint8_t const ac[] = { 0x05U, 0x00U, 0x01U, 0xFFU, 0x00U };
    uint8_t const kapa[] = { 0x05U, 0x00U, 0x01U, 0x00U, 0x00U };

    TEST_ASSERT_EQUAL_size_t(12U, isle(ac, sizeof(ac)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(ac, &cevap[7], sizeof(ac));
    TEST_ASSERT_EQUAL_UINT8(1U, a.telemetri_acik);
    TEST_ASSERT_EQUAL_size_t(12U, isle(kapa, sizeof(kapa)));
    TEST_ASSERT_EQUAL_UINT8(0U, a.telemetri_acik);
}

static void test_fc05_estop_kurulur_kaldirilamaz(void)
{
    uint8_t const kur[] = { 0x05U, 0x00U, 0x00U, 0xFFU, 0x00U };
    uint8_t const kaldir[] = { 0x05U, 0x00U, 0x00U, 0x00U, 0x00U };

    TEST_ASSERT_EQUAL_size_t(12U, isle(kur, sizeof(kur)));
    TEST_ASSERT_EQUAL_UINT8(1U, a.estop_istendi);
    hata_bekle(kaldir, sizeof(kaldir), MB_HATA_DEGER);
    TEST_ASSERT_EQUAL_UINT8(1U, a.estop_istendi);
}

/* ---- Exception'lar ------------------------------------------------------- */

static void test_bilinmeyen_fonksiyon(void)
{
    uint8_t const fc2b[] = { 0x2BU, 0x0EU, 0x01U, 0x00U };     /* Read Device Id */
    uint8_t const fc0f[] = { 0x0FU, 0x00U, 0x00U, 0x00U, 0x01U, 0x01U, 0x01U };
    uint8_t const fc81[] = { 0x81U };

    hata_bekle(fc2b, sizeof(fc2b), MB_HATA_FONKSIYON);
    hata_bekle(fc0f, sizeof(fc0f), MB_HATA_FONKSIYON);
    hata_bekle(fc81, sizeof(fc81), MB_HATA_FONKSIYON);
}

static void test_adet_ve_uzunluk_hatalari(void)
{
    uint8_t const fc03_0[] = { 0x03U, 0x00U, 0x00U, 0x00U, 0x00U };
    uint8_t const fc04_126[] = { 0x04U, 0x00U, 0x64U, 0x00U, 0x7EU };
    uint8_t const fc01_0[] = { 0x01U, 0x00U, 0x00U, 0x00U, 0x00U };
    uint8_t const fc02_2001[] = { 0x02U, 0x00U, 0x00U, 0x07U, 0xD1U };
    uint8_t const fc03_kisa[] = { 0x03U, 0x00U, 0x00U, 0x00U };
    uint8_t const fc04_uzun[] = { 0x04U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U };
    uint8_t const fc01_uzun[] = { 0x01U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U };
    uint8_t const fc05_kisa[] = { 0x05U, 0x00U, 0x01U, 0xFFU };
    uint8_t const fc05_deger[] = { 0x05U, 0x00U, 0x01U, 0x12U, 0x34U };
    uint8_t const fc06_deger[] = { 0x06U, 0x00U, 0x00U, 0x00U, 0x01U };    /* TELEM 1 */
    uint8_t const fc16_0[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U };
    uint8_t const fc16_kisa[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x01U };
    uint8_t const fc16_bayt[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x01U, 0x04U, 0x00U, 0x64U };
    uint8_t const fc16_eksik[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x02U, 0x04U, 0x00U, 0x64U };
    uint8_t const fc16_124[] = { 0x10U, 0x00U, 0x00U, 0x00U, 0x7CU, 0xF8U };

    hata_bekle(fc03_0, sizeof(fc03_0), MB_HATA_DEGER);
    hata_bekle(fc04_126, sizeof(fc04_126), MB_HATA_DEGER);
    hata_bekle(fc01_0, sizeof(fc01_0), MB_HATA_DEGER);
    hata_bekle(fc02_2001, sizeof(fc02_2001), MB_HATA_DEGER);
    hata_bekle(fc03_kisa, sizeof(fc03_kisa), MB_HATA_DEGER);
    hata_bekle(fc04_uzun, sizeof(fc04_uzun), MB_HATA_DEGER);
    hata_bekle(fc01_uzun, sizeof(fc01_uzun), MB_HATA_DEGER);
    hata_bekle(fc05_kisa, sizeof(fc05_kisa), MB_HATA_DEGER);
    hata_bekle(fc05_deger, sizeof(fc05_deger), MB_HATA_DEGER);
    hata_bekle(fc06_deger, sizeof(fc06_deger), MB_HATA_DEGER);
    hata_bekle(fc16_0, sizeof(fc16_0), MB_HATA_DEGER);
    hata_bekle(fc16_kisa, sizeof(fc16_kisa), MB_HATA_DEGER);
    hata_bekle(fc16_bayt, sizeof(fc16_bayt), MB_HATA_DEGER);
    hata_bekle(fc16_eksik, sizeof(fc16_eksik), MB_HATA_DEGER);

    /* FC16 en fazla 123 register: 124'luk istek (veri gelmeden) adet
     * denetiminde reddedilir. 124 register zaten 253 baytlik PDU'ya sigmaz. */
    hata_bekle(fc16_124, sizeof(fc16_124), MB_HATA_DEGER);
    TEST_ASSERT_EQUAL_UINT16(REG_TELEM_PERIYOT_VARSAYILAN, a.telem_periyot_ms);    /* hicbiri yazilmadi */
}

static void test_adres_hatalari(void)
{
    uint8_t const fc04[] = { 0x04U, 0x00U, 0x16U, 0x00U, 0x01U };     /* 22 */
    uint8_t const fc03[] = { 0x03U, 0x04U, 0x2FU, 0x00U, 0x01U };     /* 1071 */
    uint8_t const fc06[] = { 0x06U, 0x00U, 0x04U, 0x00U, 0x01U };
    uint8_t const fc16[] = { 0x10U, 0x00U, 0x03U, 0x00U, 0x02U, 0x04U, 0x00U, 0x01U, 0x00U, 0x02U };
    uint8_t const fc05[] = { 0x05U, 0x00U, 0x04U, 0xFFU, 0x00U };     /* coil 4 (F4: 0-3) */
    uint8_t const fc01[] = { 0x01U, 0x00U, 0x00U, 0x00U, 0x05U };
    uint8_t const fc02[] = { 0x02U, 0x00U, 0x04U, 0x00U, 0x01U };

    hata_bekle(fc04, sizeof(fc04), MB_HATA_ADRES);
    hata_bekle(fc03, sizeof(fc03), MB_HATA_ADRES);
    hata_bekle(fc06, sizeof(fc06), MB_HATA_ADRES);
    hata_bekle(fc16, sizeof(fc16), MB_HATA_ADRES);
    hata_bekle(fc05, sizeof(fc05), MB_HATA_ADRES);
    hata_bekle(fc01, sizeof(fc01), MB_HATA_ADRES);
    hata_bekle(fc02, sizeof(fc02), MB_HATA_ADRES);
}

static void test_unit_id_ve_mesgul(void)
{
    uint8_t const pdu[] = { 0x04U, 0x00U, 0x00U, 0x00U, 0x01U };
    uint8_t istek[MB_ADU_AZAMI];
    size_t const n = adu(istek, pdu, sizeof(pdu));

    TEST_ASSERT_EQUAL_size_t(9U, modbus_isle(istek, n, cevap, &b, 1));
    TEST_ASSERT_EQUAL_HEX8(0x84U, cevap[7]);
    TEST_ASSERT_EQUAL_HEX8(MB_HATA_MESGUL, cevap[8]);

    istek[6] = 2U;
    TEST_ASSERT_EQUAL_size_t(9U, modbus_isle(istek, n, cevap, &b, 0));
    TEST_ASSERT_EQUAL_HEX8(0x02U, cevap[6]);    /* unit id yankilanir */
    TEST_ASSERT_EQUAL_HEX8(MB_HATA_HEDEF_YOK, cevap[8]);
}

/* ---- F7 guvenli posta kutusu (HR 1000) ----------------------------------- */

/* test_posta.c'deki Python vektoru: PSK 00..0F, SESSION_ID 01..08, CTR 1,
 * MODE_SET depo 1 mod 2. FC16 1000, 14 register (boy + 13 kelime). */
static size_t posta_fc16(uint8_t *pdu, const uint8_t *c, size_t n)
{
    size_t const adet = 1U + ((n + 1U) / 2U);
    size_t i;

    pdu[0] = 0x10U;
    pdu[1] = 0x03U;
    pdu[2] = 0xE8U;
    pdu[3] = 0x00U;
    pdu[4] = (uint8_t)adet;
    pdu[5] = (uint8_t)(2U * adet);
    pdu[6] = 0x00U;
    pdu[7] = (uint8_t)n;
    (void)memset(&pdu[8], 0, 2U * (adet - 1U));
    for (i = 0U; i < n; i++)
    {
        pdu[8U + i] = c[i];
    }
    return 6U + (2U * adet);
}

static void test_posta_kutusu(void)
{
    static const uint8_t psk[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    static const uint8_t sid[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    static const uint8_t istek[25] =
    {
        0x01, 0x01, 0x00, 0x00, 0x00, 0x01, 0x42, 0x9E, 0x74, 0x69, 0x47, 0x90, 0x94,
        0x63, 0xDB, 0x38, 0xE3, 0x96, 0xE7, 0x50, 0x00, 0xAE, 0x99, 0x75, 0xC1
    };
    static posta_kutusu_t p;
    uint8_t pdu[MB_PDU_AZAMI];
    size_t const n = posta_fc16(pdu, istek, sizeof(istek));
    uint8_t const fc06_sys[] = { 0x06U, 0x00U, 0x14U, 0x00U, 0x02U };  /* HR 20 = ESTOP_KALDIR */
    uint8_t const fc16_sip[] = { 0x10U, 0x00U, 0x0AU, 0x00U, 0x03U, 0x06U,
                                 0x00U, 0x01U, 0x00U, 0x0AU, 0x00U, 0x01U };
    uint8_t const fc03_yanit[] = { 0x04U, 0x07U, 0xD0U, 0x00U, 0x0EU };   /* IN 2000, 14 */

    /* Posta kutusu bagli degil: adres yok */
    hata_bekle(pdu, n, MB_HATA_ADRES);
    /* Duz komut yollari kapali */
    hata_bekle(fc06_sys, sizeof(fc06_sys), MB_HATA_ADRES);
    hata_bekle(fc16_sip, sizeof(fc16_sip), MB_HATA_ADRES);
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT8(0U, a.komut);

    /* Oturum acilmadan: 03 */
    (void)memset(&p, 0, sizeof(p));
    b.posta = &p;
    hata_bekle(pdu, n, MB_HATA_DEGER);

    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_baslat());
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, posta_baslat(&p, sid, psk));
    TEST_ASSERT_EQUAL_size_t(12U, isle(pdu, n));
    TEST_ASSERT_EQUAL_HEX8(0x10U, cevap[7]);
    TEST_ASSERT_EQUAL_HEX8(0x0EU, cevap[11]);       /* 14 register yazildi */
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_MOD, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT16(1U, a.sys_arg1);
    TEST_ASSERT_EQUAL_UINT16(2U, a.sys_arg2);

    /* Yanit IN 2000'den okunur (sahibi goruntuyu tazeler) */
    posta_kodla(&p, 0U, 0U, g.guvenli_yanit, g.guvenli_sayac);
    TEST_ASSERT_EQUAL_size_t(37U, isle(fc03_yanit, sizeof(fc03_yanit)));
    TEST_ASSERT_EQUAL_HEX8(25U, cevap[10]);         /* boy */
    TEST_ASSERT_EQUAL_HEX8(0x01U, cevap[11]);       /* VER */
    TEST_ASSERT_EQUAL_HEX8(0x02U, cevap[12]);       /* DIR yanit */
    TEST_ASSERT_EQUAL_HEX8(0x01U, cevap[16]);       /* CTR alt bayt */

    /* Replay: 03, komut uygulanmaz */
    a.sys_komut = SYS_KOMUT_YOK;
    hata_bekle(pdu, n, MB_HATA_DEGER);
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT32(1U, p.replay);

    /* Kurcalanmis: 03 */
    pdu[10] ^= 0x01U;
    hata_bekle(pdu, n, MB_HATA_DEGER);
    TEST_ASSERT_EQUAL_UINT32(1U, p.etiket_hatasi);
    kripto_anahtar_sil();
    b.posta = NULL;
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_adu_bul_eksik_ve_tam);
    RUN_TEST(test_adu_bul_gecersiz);
    RUN_TEST(test_gecersiz_adu_cevapsiz);
    RUN_TEST(test_fc04_fw_surumu_bayt_bayt);
    RUN_TEST(test_fc04_uptime_high_low);
    RUN_TEST(test_fc04_125_register);
    RUN_TEST(test_fc03_holding);
    RUN_TEST(test_fc01_fc02_bit_paketleme);
    RUN_TEST(test_fc16_yaz_ve_geri_oku);
    RUN_TEST(test_fc06_yankilanir);
    RUN_TEST(test_fc05_coil);
    RUN_TEST(test_fc05_estop_kurulur_kaldirilamaz);
    RUN_TEST(test_bilinmeyen_fonksiyon);
    RUN_TEST(test_adet_ve_uzunluk_hatalari);
    RUN_TEST(test_adres_hatalari);
    RUN_TEST(test_unit_id_ve_mesgul);
    RUN_TEST(test_posta_kutusu);
    return UNITY_END();
}
