/*
 * test_frame.c - cerceve kodlama / cozme birim testleri (proto modulu)
 *
 * Dokumandaki test listesi: encode/decode gidis-donus; bozuk SYNC, LEN ve
 * CRC'nin reddi. Ek olarak dokumandaki ornek E-STOP cercevesi bayt bayt
 * karsilastirilir.
 */
#include <string.h>

#include "unity.h"
#include "crc16.h"
#include "frame.h"

#define TAMPON_BOYU     (HNG_UDP_AZAMI + 8U)

/* Tasarim dokumani, "Mesaj tipleri" basligi ustundeki ornek:
 * otobus E-STOP'u, SEQ 42, yuk 00 (global). */
static const uint8_t dokuman_estop[] =
{
    0xA5U, 0x5AU, 0x02U, 0x7FU, 0x01U, 0xFFU, 0x00U, 0x00U,
    0x00U, 0x2AU, 0x00U, 0x01U, 0x00U, 0xEEU, 0x34U
};

static uint8_t tampon[TAMPON_BOYU];
static uint8_t yuk[HNG_AZAMI_YUK];
static uint8_t etiket[HNG_ETIKET_BOYU];

static void sozde_rastgele_doldur(uint8_t *p, size_t n, uint32_t tohum)
{
    size_t i;
    for (i = 0U; i < n; i++)
    {
        tohum = (tohum * 1664525U) + 1013904223U;
        p[i] = (uint8_t)(tohum >> 24U);
    }
}

/* Gecerli bir cerceveyi tampona yazar, boyunu dondurur. */
static size_t ornek_cerceve_yaz(uint16_t yuk_boyu, uint8_t bayraklar)
{
    hng_cerceve_t c;
    size_t yazilan = 0U;

    c.tip = HNG_TIP_TELEMETRY;
    c.kaynak = HNG_DUGUM_STM32;
    c.hedef = HNG_DUGUM_PC;
    c.bayraklar = bayraklar;
    c.sira = 0xBEEFU;
    c.yuk_boyu = yuk_boyu;
    c.yuk = yuk;
    c.etiket = etiket;
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_kodla(&c, tampon, sizeof(tampon), &yazilan));
    return yazilan;
}

void setUp(void)
{
    memset(tampon, 0, sizeof(tampon));
    sozde_rastgele_doldur(yuk, sizeof(yuk), 1U);
    sozde_rastgele_doldur(etiket, sizeof(etiket), 2U);
}

void tearDown(void) {}

/* ---- Dokumandaki ornek ------------------------------------------------- */

static void test_dokumandaki_estop_ornegi_bayt_bayt_kodlanir(void)
{
    static const uint8_t yuk_global[1] = { 0x00U };
    hng_cerceve_t c;
    size_t yazilan = 0U;

    c.tip = HNG_TIP_ESTOP;
    c.kaynak = HNG_DUGUM_STM32;
    c.hedef = HNG_HEDEF_HERKES;
    c.bayraklar = 0U;
    c.sira = 42U;
    c.yuk_boyu = 1U;
    c.yuk = yuk_global;
    c.etiket = NULL;

    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_kodla(&c, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(sizeof(dokuman_estop), yazilan);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(dokuman_estop, tampon, sizeof(dokuman_estop));
}

static void test_dokumandaki_estop_ornegi_cozulur(void)
{
    hng_cerceve_t c;

    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(dokuman_estop, sizeof(dokuman_estop), &c));
    TEST_ASSERT_EQUAL_HEX8(HNG_TIP_ESTOP, c.tip);
    TEST_ASSERT_EQUAL_HEX8(HNG_DUGUM_STM32, c.kaynak);
    TEST_ASSERT_EQUAL_HEX8(HNG_HEDEF_HERKES, c.hedef);
    TEST_ASSERT_EQUAL_HEX8(0x00U, c.bayraklar);
    TEST_ASSERT_EQUAL_UINT16(42U, c.sira);
    TEST_ASSERT_EQUAL_UINT16(1U, c.yuk_boyu);
    TEST_ASSERT_EQUAL_PTR(&dokuman_estop[HNG_OFS_YUK], c.yuk);
    TEST_ASSERT_EQUAL_HEX8(0x00U, c.yuk[0]);
    TEST_ASSERT_NULL(c.etiket);
}

/* ---- Gidis-donus -------------------------------------------------------- */

static void test_gidis_donus_tum_boylar_etiketli_ve_etiketsiz(void)
{
    static const uint16_t boylar[] = { 0U, 1U, 2U, 26U, 416U, 1280U, HNG_AZAMI_YUK };
    static const uint8_t bayrak_secenekleri[] =
    {
        0x00U, HNG_BAYRAK_ACK_REQ, HNG_BAYRAK_AUTH, (uint8_t)(HNG_BAYRAK_AUTH | HNG_BAYRAK_ACK_REQ)
    };
    size_t i;
    size_t j;

    for (i = 0U; i < (sizeof(boylar) / sizeof(boylar[0])); i++)
    {
        for (j = 0U; j < sizeof(bayrak_secenekleri); j++)
        {
            hng_cerceve_t c;
            size_t boy = ornek_cerceve_yaz(boylar[i], bayrak_secenekleri[j]);

            TEST_ASSERT_EQUAL_size_t(cerceve_boyu(boylar[i], bayrak_secenekleri[j]), boy);
            TEST_ASSERT_TRUE(boy <= HNG_UDP_AZAMI);
            TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, boy, &c));
            TEST_ASSERT_EQUAL_HEX8(HNG_TIP_TELEMETRY, c.tip);
            TEST_ASSERT_EQUAL_HEX8(HNG_DUGUM_STM32, c.kaynak);
            TEST_ASSERT_EQUAL_HEX8(HNG_DUGUM_PC, c.hedef);
            TEST_ASSERT_EQUAL_HEX8(bayrak_secenekleri[j], c.bayraklar);
            TEST_ASSERT_EQUAL_HEX16(0xBEEFU, c.sira);
            TEST_ASSERT_EQUAL_UINT16(boylar[i], c.yuk_boyu);
            if (boylar[i] == 0U)
            {
                TEST_ASSERT_NULL(c.yuk);
            }
            else
            {
                TEST_ASSERT_EQUAL_HEX8_ARRAY(yuk, c.yuk, boylar[i]);
            }
            if ((bayrak_secenekleri[j] & HNG_BAYRAK_AUTH) != 0U)
            {
                TEST_ASSERT_NOT_NULL(c.etiket);
                TEST_ASSERT_EQUAL_HEX8_ARRAY(etiket, c.etiket, HNG_ETIKET_BOYU);
            }
            else
            {
                TEST_ASSERT_NULL(c.etiket);
            }
        }
    }
}

static void test_en_buyuk_etiketli_cerceve_udp_sinirina_tam_sigar(void)
{
    TEST_ASSERT_EQUAL_size_t(HNG_UDP_AZAMI, cerceve_boyu(HNG_AZAMI_YUK, HNG_BAYRAK_AUTH));
    TEST_ASSERT_EQUAL_UINT(1442U, HNG_AZAMI_YUK);
}

/* ---- Bozuk SYNC, VER, LEN ---------------------------------------------- */

static void test_bozuk_sync_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy = ornek_cerceve_yaz(10U, 0U);

    tampon[0] = 0xA4U;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_SYNC, cerceve_coz(tampon, boy, &c));
    tampon[0] = 0xA5U;
    tampon[1] = 0x5BU;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_SYNC, cerceve_coz(tampon, boy, &c));
}

static void test_desteklenmeyen_surum_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy = ornek_cerceve_yaz(10U, 0U);

    tampon[HNG_OFS_VER] = 0x01U;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_SURUM, cerceve_coz(tampon, boy, &c));
    tampon[HNG_OFS_VER] = 0x03U;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_SURUM, cerceve_coz(tampon, boy, &c));
}

static void test_sinir_disi_len_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy = ornek_cerceve_yaz(HNG_AZAMI_YUK, 0U);

    /* LEN = sinir + 1, datagram da tam o boyda: yine de reddedilmeli. */
    be16_yaz(&tampon[HNG_OFS_LEN], (uint16_t)(HNG_AZAMI_YUK + 1U));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy + 1U, &c));

    be16_yaz(&tampon[HNG_OFS_LEN], 0xFFFFU);
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy, &c));
}

static void test_len_datagram_boyuyla_celisirse_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy = ornek_cerceve_yaz(100U, 0U);

    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy - 1U, &c));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy + 1U, &c));

    /* LEN bir eksik/fazla yazilmis, datagram ayni. */
    be16_yaz(&tampon[HNG_OFS_LEN], 99U);
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy, &c));
    be16_yaz(&tampon[HNG_OFS_LEN], 101U);
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy, &c));
}

static void test_auth_bayragi_var_etiket_yoksa_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy = ornek_cerceve_yaz(20U, 0U);

    /* Etiketsiz cercevede AUTH bayragini kaldirmak: beklenen boy 16 artar. */
    tampon[HNG_OFS_FLAGS] = HNG_BAYRAK_AUTH;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_coz(tampon, boy, &c));
}

static void test_kisa_tampon_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy;

    (void)ornek_cerceve_yaz(0U, 0U);
    for (boy = 0U; boy < (size_t)(HNG_BASLIK_BOYU + HNG_CRC_BOYU); boy++)
    {
        TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_KISA, cerceve_coz(tampon, boy, &c));
    }
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, boy, &c));
}

/* ---- Bozuk CRC ------------------------------------------------------------ */

/* CRC16 tum tek bit hatalarini yakalar. Baslik + yuk + CRC alanindaki her
 * biti tek tek cevirip cerceve reddediliyor mu bakilir. SYNC, VER ve LEN'deki
 * bit hatalari kendi hata kodlarini dondurur; FLAGS.AUTH biti beklenen boyu
 * degistirdigi icin UZUNLUK hatasi verir. */
static void test_her_tek_bit_hatasi_reddedilir(void)
{
    hng_cerceve_t c;
    size_t boy = ornek_cerceve_yaz(32U, 0U);
    size_t ofs;
    unsigned int bit;

    for (ofs = 0U; ofs < boy; ofs++)
    {
        for (bit = 0U; bit < 8U; bit++)
        {
            cerceve_sonuc_t beklenen = CERCEVE_HATA_CRC;
            uint8_t maske = (uint8_t)(1U << bit);

            if (ofs < HNG_OFS_VER)
            {
                beklenen = CERCEVE_HATA_SYNC;
            }
            else if (ofs == HNG_OFS_VER)
            {
                beklenen = CERCEVE_HATA_SURUM;
            }
            else if ((ofs == HNG_OFS_LEN) || (ofs == (HNG_OFS_LEN + 1U)))
            {
                beklenen = CERCEVE_HATA_UZUNLUK;
            }
            else if ((ofs == HNG_OFS_FLAGS) && (maske == HNG_BAYRAK_AUTH))
            {
                beklenen = CERCEVE_HATA_UZUNLUK;
            }
            else
            {
                /* TYPE, SRC, DST, diger FLAGS bitleri, RSV, SEQ, yuk, CRC */
            }

            tampon[ofs] = (uint8_t)(tampon[ofs] ^ maske);
            TEST_ASSERT_EQUAL_INT_MESSAGE(beklenen, cerceve_coz(tampon, boy, &c), "bit hatasi yakalanmadi");
            tampon[ofs] = (uint8_t)(tampon[ofs] ^ maske);
        }
    }
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, boy, &c));
}

static void test_dokuman_orneginde_crc_baytlari_bozulursa_reddedilir(void)
{
    uint8_t kopya[sizeof(dokuman_estop)];
    hng_cerceve_t c;

    memcpy(kopya, dokuman_estop, sizeof(kopya));
    kopya[sizeof(kopya) - 1U] = 0x35U;    /* EE 34 -> EE 35 */
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_CRC, cerceve_coz(kopya, sizeof(kopya), &c));
}

/* ---- Diger davranislar ---------------------------------------------------- */

static void test_rsv_alani_alirken_yok_sayilir(void)
{
    hng_cerceve_t c;
    size_t boy = sizeof(dokuman_estop);
    size_t crc_ofs = boy - (size_t)HNG_CRC_BOYU;

    /* RSV = 0x5A ve CRC buna gore yeniden hesaplanmis gecerli cerceve:
     * alici RSV'yi yok sayar, cerceveyi kabul eder. */
    memcpy(tampon, dokuman_estop, boy);
    tampon[HNG_OFS_RSV] = 0x5AU;
    be16_yaz(&tampon[crc_ofs], crc16_ccitt(&tampon[HNG_OFS_VER], crc_ofs - (size_t)HNG_OFS_VER));
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, boy, &c));
    TEST_ASSERT_EQUAL_HEX8(HNG_TIP_ESTOP, c.tip);
}

static void test_hatali_cozme_cikisa_dokunmaz(void)
{
    hng_cerceve_t c;
    hng_cerceve_t onceki;
    size_t boy = ornek_cerceve_yaz(8U, 0U);

    memset(&c, 0x77, sizeof(c));
    memcpy(&onceki, &c, sizeof(c));
    tampon[boy - 1U] = (uint8_t)(tampon[boy - 1U] ^ 0x01U);
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_CRC, cerceve_coz(tampon, boy, &c));
    TEST_ASSERT_EQUAL_MEMORY(&onceki, &c, sizeof(c));
}

static void test_cozme_null_parametreleri_reddeder(void)
{
    hng_cerceve_t c;

    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_coz(NULL, 15U, &c));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_coz(dokuman_estop, sizeof(dokuman_estop), NULL));
}

static void test_kodlama_hatalari(void)
{
    hng_cerceve_t c;
    size_t yazilan = 0U;
    size_t gereken;

    memset(&c, 0, sizeof(c));
    c.tip = HNG_TIP_HEARTBEAT;
    c.yuk_boyu = 4U;
    c.yuk = yuk;

    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_kodla(NULL, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_kodla(&c, NULL, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_kodla(&c, tampon, sizeof(tampon), NULL));

    c.yuk = NULL;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_kodla(&c, tampon, sizeof(tampon), &yazilan));
    c.yuk = yuk;

    c.bayraklar = HNG_BAYRAK_AUTH;
    c.etiket = NULL;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, cerceve_kodla(&c, tampon, sizeof(tampon), &yazilan));
    c.bayraklar = 0U;

    c.yuk_boyu = (uint16_t)(HNG_AZAMI_YUK + 1U);
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_UZUNLUK, cerceve_kodla(&c, tampon, sizeof(tampon), &yazilan));
    c.yuk_boyu = 4U;

    gereken = cerceve_boyu(4U, 0U);
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_YER, cerceve_kodla(&c, tampon, gereken - 1U, &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_kodla(&c, tampon, gereken, &yazilan));
    TEST_ASSERT_EQUAL_size_t(gereken, yazilan);
}

static void test_kodlama_rsv_ve_surum_alanlarini_kendisi_yazar(void)
{
    size_t boy;

    memset(tampon, 0xCC, sizeof(tampon));
    boy = ornek_cerceve_yaz(3U, 0U);
    TEST_ASSERT_EQUAL_HEX8(HNG_SURUM, tampon[HNG_OFS_VER]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, tampon[HNG_OFS_RSV]);
    /* Cercevenin hemen arkasindaki bayta dokunulmamali. */
    TEST_ASSERT_EQUAL_HEX8(0xCCU, tampon[boy]);
}

/* ---- Big-endian yardimcilari ------------------------------------------- */

static void test_big_endian_yardimcilari(void)
{
    uint8_t b[4];

    be16_yaz(b, 0x1234U);
    TEST_ASSERT_EQUAL_HEX8(0x12U, b[0]);
    TEST_ASSERT_EQUAL_HEX8(0x34U, b[1]);
    TEST_ASSERT_EQUAL_HEX16(0x1234U, be16_oku(b));

    be32_yaz(b, 0xA1B2C3D4UL);
    TEST_ASSERT_EQUAL_HEX8(0xA1U, b[0]);
    TEST_ASSERT_EQUAL_HEX8(0xB2U, b[1]);
    TEST_ASSERT_EQUAL_HEX8(0xC3U, b[2]);
    TEST_ASSERT_EQUAL_HEX8(0xD4U, b[3]);
    TEST_ASSERT_EQUAL_HEX32(0xA1B2C3D4UL, be32_oku(b));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dokumandaki_estop_ornegi_bayt_bayt_kodlanir);
    RUN_TEST(test_dokumandaki_estop_ornegi_cozulur);
    RUN_TEST(test_gidis_donus_tum_boylar_etiketli_ve_etiketsiz);
    RUN_TEST(test_en_buyuk_etiketli_cerceve_udp_sinirina_tam_sigar);
    RUN_TEST(test_bozuk_sync_reddedilir);
    RUN_TEST(test_desteklenmeyen_surum_reddedilir);
    RUN_TEST(test_sinir_disi_len_reddedilir);
    RUN_TEST(test_len_datagram_boyuyla_celisirse_reddedilir);
    RUN_TEST(test_auth_bayragi_var_etiket_yoksa_reddedilir);
    RUN_TEST(test_kisa_tampon_reddedilir);
    RUN_TEST(test_her_tek_bit_hatasi_reddedilir);
    RUN_TEST(test_dokuman_orneginde_crc_baytlari_bozulursa_reddedilir);
    RUN_TEST(test_rsv_alani_alirken_yok_sayilir);
    RUN_TEST(test_hatali_cozme_cikisa_dokunmaz);
    RUN_TEST(test_cozme_null_parametreleri_reddeder);
    RUN_TEST(test_kodlama_hatalari);
    RUN_TEST(test_kodlama_rsv_ve_surum_alanlarini_kendisi_yazar);
    RUN_TEST(test_big_endian_yardimcilari);
    return UNITY_END();
}
