/*
 * test_kripto.c - AES-128-GCM / HKDF sarici (sec/kripto) birim testleri
 *
 * Dokuman "Test stratejisi": crypto -> NIST GCM test vektorleri; tag hatasi;
 * replay reddi (replay oturum katmaninda, test_oturum.c).
 *
 * Vektorler (hepsi 96 bit IV, 128 bit etiket; Python cryptography ile de
 * dogrulandi):
 *  - NIST CAVS 14.0 gcmEncryptExtIV128 (TF-PSA-Crypto 1.3.0
 *    tests/suites/test_suite_gcm.aes128_en.data): bos AD + bos metin, bos
 *    metin + 90 bayt AD (GMAC; telemetri bicimi), bos AD + 51 bayt metin,
 *  - McGrew & Viega, "The Galois/Counter Mode of Operation", test durumu 4
 *    (20 bayt AD + 60 bayt metin; posta kutusu bicimi),
 *  - HKDF: RFC 5869 Ek A.1 (ilk 32 bayt) ve A.3 (bos tuz ve bilgi).
 */
#include <string.h>

#include "unity.h"
#include "kilit.h"
#include "kripto.h"

typedef struct
{
    const char *anahtar;
    const char *iv;
    const char *aad;
    const char *duz;
    const char *sifreli;
    const char *etiket;
} vektor_t;

static const vektor_t vektorler[] =
{
    {   /* CAVS 14.0: bos AD, bos metin */
        "11754cd72aec309bf52f7687212e8957", "3c819d9a9bed087615030b65", "", "", "",
        "250327c674aaf477aef2675748cf6971"
    },
    {   /* CAVS 14.0: bos metin, 90 bayt AD (GMAC) */
        "20b5b6b854e187b058a84d57bc1538b6", "94c1935afc061cbf254b936f",
        "ca418e71dbf810038174eaa3719b3fcb80531c7110ad9192d105eeaafa15b819ac005668752b344e"
        "d1b22faf77048baf03dbddb3b47d6b00e95c4f005e0cc9b7627ccafd3f21b3312aa8d91d3fa0893f"
        "e5bff7d44ca46f23afe0",
        "", "", "b37286ebaf4a54e0ffc2a1deafc9f6db"
    },
    {   /* CAVS 14.0: bos AD, 51 bayt metin */
        "594157ec4693202b030f33798b07176d", "49b12054082660803a1df3df", "",
        "3feef98a976a1bd634f364ac428bb59cd51fb159ec1789946918dbd50ea6c9d594a3a31a5269b0da"
        "6936c29d063a5fa2cc8a1c",
        "c1b7a46a335f23d65b8db4008a49796906e225474f4fe7d39e55bf2efd97fd82d4167de082ae30fa"
        "01e465a601235d8d68bc69",
        "ba92d3661ce8b04687e8788d55417dc2"
    },
    {   /* GCM spesifikasyonu test durumu 4 */
        "feffe9928665731c6d6a8f9467308308", "cafebabefacedbaddecaf888",
        "feedfacedeadbeeffeedfacedeadbeefabaddad2",
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532f"
        "cf0e2449a6b525b16aedf5aa0de657ba637b39",
        "42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e21d514b25466931c7d"
        "8f6a5aac84aa051ba30b396a0aac973d58e091",
        "5bc94fbc3221a5db94fae95ae7121a47"
    },
};

#define VEKTOR_SAYISI (sizeof(vektorler) / sizeof(vektorler[0]))

static uint32_t hex(const char *s, uint8_t *cikis, uint32_t azami)
{
    uint32_t n = (uint32_t)(strlen(s) / 2U);
    uint32_t i;

    TEST_ASSERT_TRUE(n <= azami);
    for (i = 0U; i < n; i++)
    {
        unsigned int b = 0U;

        TEST_ASSERT_EQUAL_INT(1, sscanf(&s[2U * i], "%2x", &b));
        cikis[i] = (uint8_t)b;
    }
    return n;
}

typedef struct
{
    uint8_t anahtar[16];
    uint8_t iv[12];
    uint8_t aad[128];
    uint8_t duz[128];
    uint8_t sifreli[128];
    uint8_t etiket[16];
    uint32_t aad_n;
    uint32_t n;
} cozulmus_t;

static void coz(const vektor_t *v, cozulmus_t *c)
{
    memset(c, 0, sizeof(*c));
    TEST_ASSERT_EQUAL_UINT32(16U, hex(v->anahtar, c->anahtar, 16U));
    TEST_ASSERT_EQUAL_UINT32(12U, hex(v->iv, c->iv, 12U));
    c->aad_n = hex(v->aad, c->aad, sizeof(c->aad));
    c->n = hex(v->duz, c->duz, sizeof(c->duz));
    TEST_ASSERT_EQUAL_UINT32(c->n, hex(v->sifreli, c->sifreli, sizeof(c->sifreli)));
    TEST_ASSERT_EQUAL_UINT32(16U, hex(v->etiket, c->etiket, 16U));
}

void setUp(void)
{
    kilit_baslat();
    memset(&g_kripto, 0, sizeof(g_kripto));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_baslat());
}

void tearDown(void)
{
    kripto_anahtar_sil();
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.calloc_red);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_tutulan());
}

static void test_nist_sifreleme(void)
{
    uint32_t i;

    for (i = 0U; i < VEKTOR_SAYISI; i++)
    {
        cozulmus_t c;
        uint8_t sifreli[128];
        uint8_t etiket[16];

        coz(&vektorler[i], &c);
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(c.anahtar));
        memset(sifreli, 0xAA, sizeof(sifreli));
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_seal(c.iv, (c.aad_n != 0U) ? c.aad : NULL, c.aad_n,
                                                        c.duz, c.n, sifreli, etiket));
        if (c.n != 0U)
        {
            TEST_ASSERT_EQUAL_HEX8_ARRAY(c.sifreli, sifreli, c.n);
        }
        TEST_ASSERT_EQUAL_HEX8_ARRAY(c.etiket, etiket, 16U);
    }
    TEST_ASSERT_EQUAL_UINT32(VEKTOR_SAYISI, g_kripto.seal);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.hata);
}

static void test_nist_cozme(void)
{
    uint32_t i;

    for (i = 0U; i < VEKTOR_SAYISI; i++)
    {
        cozulmus_t c;
        uint8_t duz[128];

        coz(&vektorler[i], &c);
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(c.anahtar));
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_open(c.iv, (c.aad_n != 0U) ? c.aad : NULL, c.aad_n,
                                                        c.sifreli, c.n, c.etiket, duz));
        if (c.n != 0U)
        {
            TEST_ASSERT_EQUAL_HEX8_ARRAY(c.duz, duz, c.n);
        }
    }
    TEST_ASSERT_EQUAL_UINT32(VEKTOR_SAYISI, g_kripto.open);
}

/* Etiket, sifreli metin, AAD, nonce ya da anahtarin tek biti degisince
 * cozme reddedilir ve duz metin tamponuna hicbir sey yazilmaz. */
static void test_kurcalama_reddedilir(void)
{
    cozulmus_t c;
    uint8_t duz[128];
    uint8_t yanlis[16];
    uint32_t tur;

    coz(&vektorler[3], &c);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(c.anahtar));
    for (tur = 0U; tur < 4U; tur++)
    {
        cozulmus_t k = c;

        switch (tur)
        {
        case 0U: k.etiket[15] ^= 0x01U; break;
        case 1U: k.sifreli[0] ^= 0x80U; break;
        case 2U: k.aad[19] ^= 0x01U; break;
        default: k.iv[11] ^= 0x01U; break;
        }
        memset(duz, 0x5A, sizeof(duz));
        TEST_ASSERT_EQUAL(KRIPTO_ETIKET, crypto_gcm_open(k.iv, k.aad, k.aad_n, k.sifreli, k.n,
                                                         k.etiket, duz));
        TEST_ASSERT_EACH_EQUAL_HEX8(0x5A, duz, sizeof(duz));
    }
    /* yanlis anahtar */
    memcpy(yanlis, c.anahtar, 16U);
    yanlis[0] ^= 0x01U;
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(yanlis));
    TEST_ASSERT_EQUAL(KRIPTO_ETIKET, crypto_gcm_open(c.iv, c.aad, c.aad_n, c.sifreli, c.n, c.etiket, duz));
    TEST_ASSERT_EQUAL_UINT32(5U, g_kripto.etiket_hatasi);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.open);
}

/* Kendi sifreledigini cozer; 0..128 bayt her uzunluk, AAD'li ve AAD'siz. */
static void test_gidis_donus(void)
{
    static const uint8_t anahtar[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    uint8_t nonce[12] = { 0 };
    uint8_t duz[128];
    uint8_t sifreli[128];
    uint8_t geri[128];
    uint8_t etiket[16];
    uint8_t aad[14];
    uint32_t n;

    for (n = 0U; n < sizeof(duz); n++)
    {
        duz[n] = (uint8_t)(n * 7U);
    }
    memset(aad, 0x33, sizeof(aad));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(anahtar));
    for (n = 0U; n <= KRIPTO_AZAMI_VERI; n++)
    {
        nonce[11] = (uint8_t)n;
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_seal(nonce, aad, (n % 2U) * 14U, duz, n, sifreli, etiket));
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_open(nonce, aad, (n % 2U) * 14U, sifreli, n, etiket, geri));
        if (n != 0U)
        {
            TEST_ASSERT_EQUAL_HEX8_ARRAY(duz, geri, n);
        }
    }
}

static void test_gecersiz_cagrilar(void)
{
    static const uint8_t anahtar[16] = { 0 };
    uint8_t nonce[12] = { 0 };
    uint8_t tampon[KRIPTO_AZAMI_VERI + 1U] = { 0 };
    uint8_t etiket[16] = { 0 };

    /* anahtar yok */
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(nonce, NULL, 0U, tampon, 1U, tampon, etiket));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_open(nonce, NULL, 0U, tampon, 1U, etiket, tampon));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, kripto_anahtar_yaz(NULL));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(anahtar));
    /* boyut ve NULL */
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(nonce, NULL, 0U, tampon, KRIPTO_AZAMI_VERI + 1U, tampon, etiket));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(nonce, NULL, 4U, tampon, 1U, tampon, etiket));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(NULL, NULL, 0U, tampon, 1U, tampon, etiket));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_open(nonce, NULL, 0U, NULL, 1U, etiket, tampon));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(nonce, tampon, KRIPTO_AZAMI_AAD + 1U, NULL, 0U, NULL, etiket));
    /* silinen anahtar */
    kripto_anahtar_sil();
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(nonce, NULL, 0U, NULL, 0U, NULL, etiket));
    TEST_ASSERT_EQUAL_UINT32(9U, g_kripto.hata);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.seal);
}

/* Anahtar degisince eski anahtarla yapilan sifreleme acilmaz (reboot
 * sonrasi yeni oturum anahtari: HNG-SEC-02). */
static void test_anahtar_degisimi(void)
{
    static const uint8_t a1[16] = { 0x11 };
    static const uint8_t a2[16] = { 0x22 };
    uint8_t nonce[12] = { 0 };
    uint8_t duz[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    uint8_t sifreli[8];
    uint8_t etiket[16];

    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(a1));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_seal(nonce, NULL, 0U, duz, 8U, sifreli, etiket));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(a2));
    TEST_ASSERT_EQUAL(KRIPTO_ETIKET, crypto_gcm_open(nonce, NULL, 0U, sifreli, 8U, etiket, duz));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(a1));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_open(nonce, NULL, 0U, sifreli, 8U, etiket, duz));
}

static void test_hkdf_rfc5869(void)
{
    uint8_t ikm[22];
    uint8_t tuz[13];
    uint8_t bilgi[10];
    uint8_t okm[32];
    uint8_t beklenen[32];
    uint32_t i;

    memset(ikm, 0x0B, sizeof(ikm));
    for (i = 0U; i < sizeof(tuz); i++)
    {
        tuz[i] = (uint8_t)i;
    }
    for (i = 0U; i < sizeof(bilgi); i++)
    {
        bilgi[i] = (uint8_t)(0xF0U + i);
    }
    hex("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf", beklenen, 32U);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_hkdf(ikm, sizeof(ikm), tuz, sizeof(tuz), bilgi, sizeof(bilgi),
                                                okm, sizeof(okm)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, okm, 32U);
    /* 16 bayt istenince ilk 16 bayt (HKDF-Expand onek ozelligi) */
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_hkdf(ikm, sizeof(ikm), tuz, sizeof(tuz), bilgi, sizeof(bilgi),
                                                okm, 16U));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, okm, 16U);
    TEST_ASSERT_EQUAL(KRIPTO_HATA, kripto_hkdf(ikm, sizeof(ikm), tuz, sizeof(tuz), bilgi, sizeof(bilgi),
                                               okm, 33U));
    /* RFC 5869 A.3: tuz ve bilgi bos (tuz = 32 sifir bayt) */
    hex("8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d", beklenen, 32U);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_hkdf(ikm, sizeof(ikm), NULL, 0U, NULL, 0U, okm, 32U));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, okm, 32U);
}

static void test_esit_sabit_sure(void)
{
    static const uint8_t a[4] = { 1, 2, 3, 4 };
    static const uint8_t b[4] = { 1, 2, 3, 5 };

    TEST_ASSERT_EQUAL_UINT32(1U, kripto_esit(a, a, 4U));
    TEST_ASSERT_EQUAL_UINT32(0U, kripto_esit(a, b, 4U));
    TEST_ASSERT_EQUAL_UINT32(1U, kripto_esit(a, b, 3U));
    TEST_ASSERT_EQUAL(KRIPTO_YAZILIM, kripto_arka_uc());
}

/* Acilis oz testinin vektorleri (kartta CRYP'i acan denetim) yazilim arka
 * ucuyla gecmeli: vektorlerin kendisi boylece host'ta dogrulanir. PC'de
 * CRYP yok; donanim oz testi 1 doner ve arka uc yazilimda kalir. Oz test
 * arayuz sayaclarini artirmaz. */
static void test_oz_test(void)
{
    TEST_ASSERT_EQUAL_UINT32(0U, kripto_oz_test(KRIPTO_YAZILIM));
    TEST_ASSERT_EQUAL_UINT32(1U, kripto_oz_test(KRIPTO_DONANIM));
    TEST_ASSERT_EQUAL(KRIPTO_YAZILIM, kripto_arka_uc());
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.seal);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.open);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.etiket_hatasi);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.hata);
}

/* Oz test anahtari siler: sonraki seal anahtar yok hatasi verir. */
static void test_oz_test_anahtari_siler(void)
{
    static const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU] = { 0 };
    static const uint8_t nonce[KRIPTO_NONCE_BOYU] = { 0 };
    uint8_t etiket[KRIPTO_ETIKET_BOYU];

    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_anahtar_yaz(anahtar));
    TEST_ASSERT_EQUAL_UINT32(0U, kripto_oz_test(KRIPTO_YAZILIM));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, crypto_gcm_seal(nonce, NULL, 0U, NULL, 0U, NULL, etiket));
}

/* PC'de olcum blogu: CRYP yok, oz test denenmedi, olcum yok. */
static void test_olcum_blogu(void)
{
    uint16_t r[KRIPTO_OLCUM_BOYU];
    uint32_t i;

    kripto_olcum_kodla(r);
    TEST_ASSERT_EQUAL_UINT16(KRIPTO_CRYP_YOK, r[KO_CRYP_DURUM]);
    TEST_ASSERT_EQUAL_UINT16(KRIPTO_OZ_TEST_YOK, r[KO_OZ_TEST]);
    TEST_ASSERT_EQUAL_UINT16(0U, r[KO_TEKRAR]);
    for (i = KO_SURE; i < KRIPTO_OLCUM_BOYU; i++)
    {
        TEST_ASSERT_EQUAL_UINT16(0U, r[i]);
    }
    TEST_ASSERT_EQUAL_UINT32(KRIPTO_OLCUM_BOYU, KO_SURE + (4U * 2U * KRIPTO_OLCUM_IS));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nist_sifreleme);
    RUN_TEST(test_nist_cozme);
    RUN_TEST(test_kurcalama_reddedilir);
    RUN_TEST(test_gidis_donus);
    RUN_TEST(test_gecersiz_cagrilar);
    RUN_TEST(test_anahtar_degisimi);
    RUN_TEST(test_hkdf_rfc5869);
    RUN_TEST(test_esit_sabit_sure);
    RUN_TEST(test_oz_test);
    RUN_TEST(test_oz_test_anahtari_siler);
    RUN_TEST(test_olcum_blogu);
    return UNITY_END();
}
