/*
 * test_posta.c - guvenli oturum ve posta kutusu (sec/oturum, sec/posta_kutusu)
 *
 * Dokuman "Test stratejisi": tag hatasi; replay reddi. Kabul kriteri:
 * "Replay ve kurcalama girisimleri reddediliyor".
 *
 * Birlikte calisma vektoru Python cryptography (AESGCM, HKDF) ile C'den
 * bagimsiz uretildi: PSK 00..0F, SESSION_ID 01..08, Unit ID 1, CTR 1,
 * MODE_SET (40) depo 1 mod 2. GUI (AesGcm) ve araclar ayni cerceveyi uretir.
 */
#include <string.h>

#include "unity.h"
#include "kilit.h"
#include "kripto.h"
#include "posta_kutusu.h"
#include "hangar_types.h"
#include "log_kayit.h"
#include "telemetri.h"
#include "frame.h"

static const uint8_t psk[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
static const uint8_t sid[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

static const uint8_t vektor_istek[25] =
{
    0x01, 0x01, 0x00, 0x00, 0x00, 0x01, 0x42, 0x9E, 0x74, 0x69, 0x47, 0x90, 0x94,
    0x63, 0xDB, 0x38, 0xE3, 0x96, 0xE7, 0x50, 0x00, 0xAE, 0x99, 0x75, 0xC1
};
static const uint8_t vektor_yanit[25] =
{
    0x01, 0x02, 0x00, 0x00, 0x00, 0x01, 0x3B, 0x91, 0xBF, 0x79, 0xCA, 0x2A, 0x14,
    0x38, 0xC1, 0xAA, 0x97, 0x87, 0x71, 0xFD, 0xAD, 0xE2, 0xF8, 0xCA, 0x8F
};

/* Telemetri GMAC: 30 baytlik ornek cerceve (0..29), sayac 0x00010002;
 * etiket Python cryptography ile hesaplandi (tools/hangar_guvenli.py). */
static const uint8_t vektor_tlm_etiket[16] =
{
    0x88, 0x34, 0x78, 0x55, 0xE7, 0x33, 0x18, 0xD9, 0x98, 0x4A, 0xE8, 0xCB, 0xD1, 0x32, 0x82, 0xFC
};

static posta_kutusu_t p;
static regmap_ayarlar_t a;

/* Cerceve -> FC16 register'lari (boy + paketli baytlar). Register sayisi. */
static uint16_t paketle(const uint8_t *c, uint32_t n, uint16_t *regs)
{
    uint32_t i;

    regs[0] = (uint16_t)n;
    for (i = 0U; i < ((n + 1U) / 2U); i++)
    {
        uint16_t const ust = c[2U * i];
        uint16_t const alt = ((2U * i) + 1U < n) ? c[(2U * i) + 1U] : 0U;

        regs[1U + i] = (uint16_t)((ust << 8U) | alt);
    }
    return (uint16_t)(1U + ((n + 1U) / 2U));
}

static posta_sonuc_t gonder_ham(const uint8_t *c, uint32_t n, uint8_t birim)
{
    uint16_t regs[REG_HR_SECURE_REQ_BOYU + 2U];
    uint16_t const adet = paketle(c, n, regs);

    return posta_isle(&p, &a, birim, regs, adet);
}

/* GUI'nin yaptigini C'de yapar: duz metni oturum anahtariyla muhurler. */
static uint32_t muhurle(uint32_t sayac, uint8_t birim, const uint8_t *duz, uint32_t n, uint8_t *c)
{
    uint8_t nonce[KRIPTO_NONCE_BOYU];
    uint8_t aad[OTURUM_AAD_BOYU];

    oturum_nonce(&p.oturum, OTURUM_YON_ISTEK, sayac, nonce);
    oturum_aad(&p.oturum, OTURUM_YON_ISTEK, sayac, birim, aad);
    memcpy(c, aad, POSTA_BASLIK_BOYU);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_seal(nonce, aad, OTURUM_AAD_BOYU, duz, n,
                                                    &c[POSTA_BASLIK_BOYU], &c[POSTA_BASLIK_BOYU + n]));
    return POSTA_BASLIK_BOYU + n + KRIPTO_ETIKET_BOYU;
}

static posta_sonuc_t gonder(uint32_t sayac, const uint8_t *duz, uint32_t n)
{
    uint8_t c[POSTA_CERCEVE_AZAMI];
    uint32_t const boy = muhurle(sayac, 1U, duz, n, c);

    return gonder_ham(c, boy, 1U);
}

/* Yanitin dogrulanmasi (GUI tarafi): ACK, tip, sonuc. */
static void yanit_bekle(uint32_t sayac, uint8_t tip, posta_sonuc_t s)
{
    uint8_t nonce[KRIPTO_NONCE_BOYU];
    uint8_t aad[OTURUM_AAD_BOYU];
    uint8_t duz[3];

    TEST_ASSERT_EQUAL_UINT16(25U, p.yanit_boyu);
    TEST_ASSERT_EQUAL_HEX8(OTURUM_YON_YANIT, p.yanit[1]);
    oturum_nonce(&p.oturum, OTURUM_YON_YANIT, sayac, nonce);
    oturum_aad(&p.oturum, OTURUM_YON_YANIT, sayac, 1U, aad);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(aad, p.yanit, POSTA_BASLIK_BOYU);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, crypto_gcm_open(nonce, aad, OTURUM_AAD_BOYU, &p.yanit[6], 3U,
                                                    &p.yanit[9], duz));
    TEST_ASSERT_EQUAL_HEX8(HNG_TIP_ACK, duz[0]);
    TEST_ASSERT_EQUAL_HEX8(tip, duz[1]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)s, duz[2]);
}

void setUp(void)
{
    kilit_baslat();
    memset(&g_kripto, 0, sizeof(g_kripto));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, kripto_baslat());
    regmap_ayarlar_varsayilan(&a);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, posta_baslat(&p, sid, psk));
}

void tearDown(void)
{
    kripto_anahtar_sil();
    TEST_ASSERT_EQUAL_UINT32(0U, g_kripto.calloc_red);
    TEST_ASSERT_EQUAL_UINT32(0U, kilit_tutulan());
}

static void test_oturum_id_ve_nonce(void)
{
    uint16_t reg[4];
    uint8_t nonce[12];
    uint8_t aad[15];
    static const uint8_t beklenen_nonce[12] = { 1, 2, 3, 4, 5, 6, 7, 0x03, 0x12, 0x34, 0x56, 0x78 };
    static const uint8_t beklenen_aad[15] = { 1, 2, 0, 0, 0, 9, 1, 1, 2, 3, 4, 5, 6, 7, 8 };

    oturum_id_reg(sid, reg);
    TEST_ASSERT_EQUAL_HEX16(0x0102U, reg[0]);
    TEST_ASSERT_EQUAL_HEX16(0x0708U, reg[3]);
    oturum_nonce(&p.oturum, OTURUM_YON_TELEMETRI, 0x12345678U, nonce);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen_nonce, nonce, 12U);
    oturum_aad(&p.oturum, OTURUM_YON_YANIT, 9U, 1U, aad);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen_aad, aad, 15U);
    TEST_ASSERT_EQUAL_UINT8(1U, p.oturum.hazir);
}

/* Python'un muhurledigi istek kabul edilir; yanit Python'unkiyle ayni bayt. */
static void test_vektor_birlikte_calisma(void)
{
    TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_MOD, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT16(1U, a.sys_arg1);
    TEST_ASSERT_EQUAL_UINT16(2U, a.sys_arg2);
    TEST_ASSERT_EQUAL_UINT32(1U, p.son_sayac);
    TEST_ASSERT_EQUAL_UINT32(1U, p.kabul);
    TEST_ASSERT_EQUAL_UINT16(sizeof(vektor_yanit), p.yanit_boyu);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(vektor_yanit, p.yanit, sizeof(vektor_yanit));
    yanit_bekle(1U, HNG_TIP_MODE_SET, POSTA_TAMAM);
}

/* Wireshark deneyi 11: yakalanan FC16 tekrar gonderilir. */
static void test_replay_reddedilir(void)
{
    uint8_t yanit[POSTA_CERCEVE_AZAMI];
    static const uint8_t mod[3] = { HNG_TIP_MODE_SET, 0U, 1U };

    TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    memcpy(yanit, p.yanit, sizeof(yanit));
    a.sys_komut = SYS_KOMUT_YOK;            /* ModbusSrv isledi */

    TEST_ASSERT_EQUAL(POSTA_REPLAY, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);   /* hicbir sey uygulanmadi */
    TEST_ASSERT_EQUAL_UINT32(1U, p.replay);
    TEST_ASSERT_EQUAL_HEX16(EVT_SEC_REPLAY, p.olay);
    TEST_ASSERT_EQUAL_UINT32(1U, p.olay_sayac);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(yanit, p.yanit, sizeof(yanit));  /* yanit degismedi */

    /* Gecerli etiketli ama eski sayac (0) da replay; yeni sayac kabul. */
    TEST_ASSERT_EQUAL(POSTA_REPLAY, gonder(0U, mod, 3U));
    TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(2U, mod, 3U));
    TEST_ASSERT_EQUAL(POSTA_REPLAY, gonder(2U, mod, 3U));
    /* Atlanan sayac kabul edilir (yalnizca artmasi gerekir). */
    TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(100U, mod, 3U));
    TEST_ASSERT_EQUAL(POSTA_REPLAY, gonder(99U, mod, 3U));
    TEST_ASSERT_EQUAL_UINT32(4U, p.replay);
    TEST_ASSERT_EQUAL_UINT32(100U, p.son_sayac);
    TEST_ASSERT_EQUAL_UINT32(0U, p.etiket_hatasi);
}

/* Tek bit degisikligi (sifreli metin, etiket, sayac, Unit ID) ya da baska
 * oturumun / anahtarin cercevesi reddedilir; sayac tuketilmez. */
static void test_kurcalama_reddedilir(void)
{
    uint8_t c[sizeof(vektor_istek)];
    uint32_t tur;

    for (tur = 0U; tur < 4U; tur++)
    {
        memcpy(c, vektor_istek, sizeof(c));
        switch (tur)
        {
        case 0U: c[6] ^= 0x01U; break;      /* sifreli tip */
        case 1U: c[24] ^= 0x80U; break;     /* etiket */
        case 2U: c[5] = 0x02U; break;       /* CTR (AAD ve nonce) */
        default: c[8] ^= 0x10U; break;      /* sifreli yuk */
        }
        TEST_ASSERT_EQUAL(POSTA_ETIKET, gonder_ham(c, sizeof(c), 1U));
    }
    TEST_ASSERT_EQUAL(POSTA_ETIKET, gonder_ham(vektor_istek, sizeof(vektor_istek), 2U));   /* Unit ID */
    TEST_ASSERT_EQUAL_UINT32(5U, p.etiket_hatasi);
    TEST_ASSERT_EQUAL_HEX16(EVT_SEC_TAG_FAIL, p.olay);
    TEST_ASSERT_EQUAL_UINT32(0U, p.son_sayac);
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT16(0U, p.yanit_boyu);

    /* Reboot: yeni SESSION_ID ile eski cerceve gecmez (HNG-SEC-02). */
    {
        static const uint8_t yeni_sid[8] = { 1, 2, 3, 4, 5, 6, 7, 9 };

        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, posta_baslat(&p, yeni_sid, psk));
        TEST_ASSERT_EQUAL(POSTA_ETIKET, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    }
    /* Yanlis PSK */
    {
        uint8_t yanlis[16];

        memcpy(yanlis, psk, sizeof(yanlis));
        yanlis[15] ^= 0x01U;
        TEST_ASSERT_EQUAL(KRIPTO_TAMAM, posta_baslat(&p, sid, yanlis));
        TEST_ASSERT_EQUAL(POSTA_ETIKET, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    }
}

static void test_bicim_ve_oturum(void)
{
    uint8_t c[sizeof(vektor_istek)];
    uint16_t regs[REG_HR_SECURE_REQ_BOYU + 2U];
    uint16_t adet;

    memcpy(c, vektor_istek, sizeof(c));
    c[0] = 0x02U;                                               /* VER */
    TEST_ASSERT_EQUAL(POSTA_BICIM, gonder_ham(c, sizeof(c), 1U));
    c[0] = 0x01U;
    c[1] = OTURUM_YON_YANIT;                                    /* DIR */
    TEST_ASSERT_EQUAL(POSTA_BICIM, gonder_ham(c, sizeof(c), 1U));
    TEST_ASSERT_EQUAL(POSTA_BICIM, gonder_ham(vektor_istek, 22U, 1U));     /* bos sifreli */

    adet = paketle(vektor_istek, sizeof(vektor_istek), regs);
    TEST_ASSERT_EQUAL(POSTA_BICIM, posta_isle(&p, &a, 1U, regs, (uint16_t)(adet - 1U)));
    TEST_ASSERT_EQUAL(POSTA_BICIM, posta_isle(&p, &a, 1U, regs, (uint16_t)(adet + 1U)));
    regs[0] = POSTA_CERCEVE_AZAMI + 1U;
    TEST_ASSERT_EQUAL(POSTA_BICIM, posta_isle(&p, &a, 1U, regs, 72U));
    TEST_ASSERT_EQUAL_UINT32(6U, p.bicim);
    TEST_ASSERT_EQUAL_UINT8(POSTA_BICIM, p.son_sonuc);

    p.oturum.hazir = 0U;
    TEST_ASSERT_EQUAL(POSTA_OTURUM_YOK, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    TEST_ASSERT_EQUAL_UINT32(0U, p.etiket_hatasi);
}

/* Her komut tipi dogru alanlara cevrilir; gecersiz komutun sayaci yine
 * tuketilir ve dogrulanmis NACK uretilir. */
static void test_komutlar(void)
{
    uint32_t s = 1U;

    {
        static const uint8_t d[2] = { HNG_TIP_ESTOP, 0U };
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 2U));
        TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_ESTOP_KALDIR, a.sys_komut);
        yanit_bekle(s, HNG_TIP_ESTOP, POSTA_TAMAM);
        s++;
    }
    {
        static const uint8_t d[2] = { HNG_TIP_ESTOP, 1U };
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 2U));
        TEST_ASSERT_EQUAL_UINT8(1U, a.estop_istendi);
        s++;
    }
    {
        static const uint8_t d[4] = { HNG_TIP_CAPS_OVERRIDE, 3U, 0x00U, 0x18U };
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 4U));
        TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_CAPS, a.sys_komut);
        TEST_ASSERT_EQUAL_UINT16(3U, a.sys_arg1);
        TEST_ASSERT_EQUAL_HEX16(0x0018U, a.sys_arg2);
        s++;
    }
    {
        static const uint8_t d[5] = { HNG_TIP_ORDER_NEW, 1U, 4U, 0x00U, 0x0AU };
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 5U));
        TEST_ASSERT_EQUAL_UINT8(1U, a.komut);
        TEST_ASSERT_EQUAL_UINT8(4U, a.siparis_sku);
        TEST_ASSERT_EQUAL_UINT16(10U, a.siparis_km);
        a.komut = 0U;
        s++;
    }
    {
        static const uint8_t d[6] = { HNG_TIP_SISTEM, SYS_KOMUT_KARA_KUTU, 0U, 0U, 0U, 0U };
        a.sys_komut = SYS_KOMUT_YOK;
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 6U));
        TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_KARA_KUTU, a.sys_komut);
        a.sys_komut = SYS_KOMUT_YOK;
        s++;
    }
    {
        /* F8: zamanlama tablosunu sifirla (izin bayragi gerekmez) */
        static const uint8_t d[6] = { HNG_TIP_SISTEM, SYS_KOMUT_ZAMANLAMA_SIFIRLA, 0U, 0U, 0U, 0U };
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 6U));
        TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_ZAMANLAMA_SIFIRLA, a.sys_komut);
        a.sys_komut = SYS_KOMUT_YOK;
        s++;
    }
    /* Reddedilenler: dogrulanmis NACK, sayac tuketilir, alan degismez */
    {
        static const uint8_t d[3] = { HNG_TIP_MODE_SET, 3U, 0U };      /* depo 3 */
        TEST_ASSERT_EQUAL(POSTA_DEGER, gonder(s, d, 3U));
        yanit_bekle(s, HNG_TIP_MODE_SET, POSTA_DEGER);
        TEST_ASSERT_EQUAL_UINT32(s, p.son_sayac);
        TEST_ASSERT_EQUAL(POSTA_REPLAY, gonder(s, d, 3U));
        s++;
    }
    {
        static const uint8_t d[5] = { HNG_TIP_ORDER_NEW, 1U, 6U, 0x00U, 0x0AU };  /* sku 6 */
        TEST_ASSERT_EQUAL(POSTA_DEGER, gonder(s, d, 5U));
        s++;
    }
    {
        static const uint8_t d[5] = { HNG_TIP_ORDER_NEW, 0U, 1U, 0x00U, 0x0AU };  /* komut 0 */
        TEST_ASSERT_EQUAL(POSTA_DEGER, gonder(s, d, 5U));
        s++;
    }
    {
        static const uint8_t d[4] = { HNG_TIP_MODE_SET, 0U, 1U, 0U };  /* fazla bayt */
        TEST_ASSERT_EQUAL(POSTA_DEGER, gonder(s, d, 4U));
        s++;
    }
    {
        static const uint8_t d[6] = { HNG_TIP_SISTEM, SYS_KOMUT_MOD, 0U, 0U, 0U, 1U };
        TEST_ASSERT_EQUAL(POSTA_TIP, gonder(s, d, 6U));
        s++;
    }
    {
        static const uint8_t d[1] = { HNG_TIP_TELEMETRY };
        TEST_ASSERT_EQUAL(POSTA_TIP, gonder(s, d, 1U));
        yanit_bekle(s, HNG_TIP_TELEMETRY, POSTA_TIP);
        s++;
    }
    /* Debug komutlari bu derlemede kapali (izin bayraklari 0) */
    {
        static const uint8_t d[6] = { HNG_TIP_SISTEM, SYS_KOMUT_ENJEKSIYON, 0U, 1U, 0U, 0U };
        TEST_ASSERT_EQUAL(POSTA_IZIN, gonder(s, d, 6U));
        s++;
    }
    {
        static const uint8_t d[6] = { HNG_TIP_SISTEM, SYS_KOMUT_ROBOT_ARIZA, 0U, 0U, 0U, 3U };
        TEST_ASSERT_EQUAL(POSTA_IZIN, gonder(s, d, 6U));
        a.robot_ariza_izinli = 1U;
        s++;
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 6U));
        TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_ROBOT_ARIZA, a.sys_komut);
        TEST_ASSERT_EQUAL_UINT16(3U, a.sys_arg2);
        a.sys_komut = SYS_KOMUT_YOK;
        s++;
    }
    {
        static const uint8_t d[5] = { HNG_TIP_FILO_URET, 0x00U, 0x00U, 0x00U, 0x49U };
        uint32_t const eski = a.rng_tohumu;
        TEST_ASSERT_EQUAL(POSTA_IZIN, gonder(s, d, 5U));
        TEST_ASSERT_EQUAL_UINT32(eski, a.rng_tohumu);
        a.filo_uretimi_izinli = 1U;
        s++;
        TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(s, d, 5U));
        TEST_ASSERT_EQUAL_UINT32(73U, a.rng_tohumu);
        s++;
    }
    TEST_ASSERT_EQUAL_UINT32(8U, p.kabul);
    TEST_ASSERT_EQUAL_UINT32(s - 1U, p.son_sayac);
    TEST_ASSERT_EQUAL_UINT32(0U, p.etiket_hatasi);
}

/* En uzun duz metin (118) gecer, 119 sigmaz. */
static void test_azami_boy(void)
{
    uint8_t duz[POSTA_DUZ_AZAMI + 1U];
    uint8_t c[POSTA_CERCEVE_AZAMI + 1U];
    uint16_t regs[REG_HR_SECURE_REQ_BOYU + 2U];
    uint16_t adet;

    memset(duz, 0, sizeof(duz));
    duz[0] = HNG_TIP_STATS;
    TEST_ASSERT_EQUAL(POSTA_TIP, gonder(1U, duz, POSTA_DUZ_AZAMI));     /* dogrulandi, tip bilinmiyor */
    adet = paketle(c, muhurle(2U, 1U, duz, POSTA_DUZ_AZAMI, c), regs);
    TEST_ASSERT_EQUAL_UINT16(REG_HR_SECURE_REQ_BOYU, adet);             /* 1000-1070 tam */
    TEST_ASSERT_EQUAL(POSTA_TIP, posta_isle(&p, &a, 1U, regs, adet));
    TEST_ASSERT_EQUAL_UINT32(0U, p.bicim);
}

/* Duz Modbus yolu: korumali register'lar ve posta kutusu yazilamaz. */
static void test_duz_yollar_kapali(void)
{
    static const uint16_t tohum[2] = { 0U, 73U };
    static const uint16_t siparis[3] = { 1U, 10U, 1U };
    static const uint16_t sys[3] = { SYS_KOMUT_ESTOP_KALDIR, 0U, 0U };
    static const uint16_t periyot[1] = { 200U };
    uint16_t regs[3] = { 1U, 2U, 3U };

    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_RNG_SEED, 2U, tohum));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_RNG_SEED + 1U, 1U, &tohum[1]));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_ORDER_SKU, 3U, siparis));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_COMMAND, 1U, &siparis[2]));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_SYS_KOMUT, 3U, sys));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_SECURE_REQ, 3U, regs));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_guvenli_yaz(&a, REG_HR_SECURE_REQ, 3U, regs));
    TEST_ASSERT_EQUAL_UINT8(0U, a.komut);
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);
    /* ayarlar acik */
    TEST_ASSERT_EQUAL(REG_TAMAM, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, periyot));
    /* okumalar acik; posta kutusu 0 okunur */
    TEST_ASSERT_EQUAL(REG_TAMAM, regmap_holding_oku(&a, REG_HR_SECURE_REQ, 3U, regs));
    TEST_ASSERT_EQUAL_UINT16(0U, regs[0]);
    TEST_ASSERT_EQUAL(REG_TAMAM, regmap_holding_oku(&a, REG_HR_SYS_KOMUT, 3U, regs));
}

/* F7 telemetri GMAC (oturum.h madde 5): Python'la ayni etiket; bir bit,
 * sayac ya da oturum degisirse dogrulanmaz; etiket disinda cerceveye
 * dokunulmaz (Wireshark'ta okunur kalir). */
static void test_telemetri_gmac(void)
{
    uint8_t c[46];
    uint8_t ilk[30];
    oturum_t baska;
    uint32_t i;

    for (i = 0U; i < 30U; i++)
    {
        c[i] = (uint8_t)i;
    }
    memset(&c[30], 0, 16U);
    memcpy(ilk, c, sizeof(ilk));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, oturum_tlm_imzala(&p.oturum, 0x00010002U, c, sizeof(c)));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(vektor_tlm_etiket, &c[30], 16U);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(ilk, c, sizeof(ilk));
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, oturum_tlm_dogrula(&p.oturum, 0x00010002U, c, sizeof(c)));

    TEST_ASSERT_EQUAL(KRIPTO_ETIKET, oturum_tlm_dogrula(&p.oturum, 0x00010003U, c, sizeof(c)));
    TEST_ASSERT_EQUAL(KRIPTO_ETIKET, oturum_tlm_dogrula(&p.oturum, 0x00000002U, c, sizeof(c)));
    for (i = 0U; i < sizeof(c); i++)
    {
        c[i] ^= 0x01U;
        TEST_ASSERT_EQUAL(KRIPTO_ETIKET, oturum_tlm_dogrula(&p.oturum, 0x00010002U, c, sizeof(c)));
        c[i] ^= 0x01U;
    }
    /* SESSION_ID nonce'un ilk 7 baytidir: baska oturumun nonce'u tutmaz */
    baska = p.oturum;
    baska.id[0] ^= 0x80U;
    TEST_ASSERT_EQUAL(KRIPTO_ETIKET, oturum_tlm_dogrula(&baska, 0x00010002U, c, sizeof(c)));

    /* Hatali girdiler: oturum kapali, boy, NULL; etiket alanina dokunulmaz */
    baska = p.oturum;
    baska.hazir = 0U;
    memset(&c[30], 0xEE, 16U);
    TEST_ASSERT_EQUAL(KRIPTO_HATA, oturum_tlm_imzala(&baska, 1U, c, sizeof(c)));
    TEST_ASSERT_EQUAL_HEX8(0xEEU, c[30]);
    TEST_ASSERT_EQUAL(KRIPTO_HATA, oturum_tlm_imzala(&p.oturum, 1U, c, 16U));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, oturum_tlm_imzala(&p.oturum, 1U, NULL, sizeof(c)));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, oturum_tlm_imzala(NULL, 1U, c, sizeof(c)));
    TEST_ASSERT_EQUAL(KRIPTO_HATA, oturum_tlm_imzala(&p.oturum, 1U, c, KRIPTO_AZAMI_AAD + 17U));
}

/* Gercek telemetri cercevesi: 16 robot, AUTH, 446 bayt, CRC'den sonra etiket */
static void test_telemetri_cercevesi_imzali(void)
{
    robot_t r[HNG_AZAMI_ROBOT];
    uint8_t c[TLM_CERCEVE_AZAMI];
    size_t n = 0U;
    hng_cerceve_t coz;
    uint32_t k;

    memset(r, 0, sizeof(r));
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        r[k].id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
    }
    TEST_ASSERT_EQUAL(CERCEVE_TAMAM, tlm_cerceve_kodla(r, HNG_AZAMI_ROBOT, 0xBEEFU, 1U, c, sizeof(c), &n));
    TEST_ASSERT_EQUAL_size_t(446U, n);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, oturum_tlm_imzala(&p.oturum, 0x0003BEEFU, c, (uint32_t)n));
    TEST_ASSERT_EQUAL(CERCEVE_TAMAM, cerceve_coz(c, n, &coz));
    TEST_ASSERT_EQUAL_HEX8(HNG_BAYRAK_AUTH, coz.bayraklar);
    TEST_ASSERT_EQUAL_UINT16(0xBEEFU, coz.sira);
    TEST_ASSERT_TRUE(coz.etiket == &c[430]);
    TEST_ASSERT_EQUAL(KRIPTO_TAMAM, oturum_tlm_dogrula(&p.oturum, 0x0003BEEFU, c, (uint32_t)n));

    /* AUTH bayragini silip etiketi atmak (duz telemetri gibi gostermek)
     * CRC'yi de bozar; bayragi silinmis ama etiketi duran cerceve tutmaz */
    c[6] = 0U;
    TEST_ASSERT_EQUAL(KRIPTO_ETIKET, oturum_tlm_dogrula(&p.oturum, 0x0003BEEFU, c, (uint32_t)n));
}

static void test_kodla(void)
{
    regmap_goruntu_t g;
    uint16_t oku[REG_IN_SECURE_RESP_BOYU];
    static const uint8_t mod[3] = { HNG_TIP_MODE_SET, 0U, 1U };
    static const uint8_t yanlis[1] = { HNG_TIP_STATS };

    memset(&g, 0, sizeof(g));
    TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    TEST_ASSERT_EQUAL(POSTA_REPLAY, gonder_ham(vektor_istek, sizeof(vektor_istek), 1U));
    TEST_ASSERT_EQUAL(POSTA_TAMAM, gonder(0x00012345U, mod, 3U));
    TEST_ASSERT_EQUAL(POSTA_TIP, gonder(0x00012346U, yanlis, 1U));
    posta_kodla(&p, 0xA1B2C3D4U, 1U, g.guvenli_yanit, g.guvenli_sayac);

    TEST_ASSERT_EQUAL(REG_TAMAM, regmap_input_oku(&g, REG_IN_SECURE_RESP, REG_IN_SECURE_RESP_BOYU, oku));
    TEST_ASSERT_EQUAL_UINT16(25U, oku[0]);
    TEST_ASSERT_EQUAL_HEX16(0x0102U, oku[1]);       /* VER, DIR */
    TEST_ASSERT_EQUAL_HEX16(0x0001U, oku[2]);       /* CTR ust */
    TEST_ASSERT_EQUAL_HEX16(0x2346U, oku[3]);       /* CTR alt */
    TEST_ASSERT_EQUAL_HEX16((uint16_t)(p.yanit[24] << 8U), oku[13]);   /* tek bayt: alt yari 0 */
    TEST_ASSERT_EQUAL_UINT16(0U, oku[14]);

    TEST_ASSERT_EQUAL(REG_TAMAM, regmap_input_oku(&g, REG_IN_SECURE_STAT, REG_IN_SECURE_STAT_BOYU, oku));
    TEST_ASSERT_EQUAL_HEX16(0x0001U, oku[REG_GS_SON_SAYAC]);
    TEST_ASSERT_EQUAL_HEX16(0x2346U, oku[REG_GS_SON_SAYAC + 1U]);
    TEST_ASSERT_EQUAL_UINT16(2U, oku[REG_GS_KABUL + 1U]);
    TEST_ASSERT_EQUAL_UINT16(0U, oku[REG_GS_ETIKET_HATASI + 1U]);
    TEST_ASSERT_EQUAL_UINT16(1U, oku[REG_GS_REPLAY + 1U]);
    TEST_ASSERT_EQUAL_UINT16(POSTA_TIP, oku[REG_GS_SON_SONUC]);
    TEST_ASSERT_EQUAL_HEX16(HNG_TIP_STATS, oku[REG_GS_SON_TIP]);
    TEST_ASSERT_EQUAL_HEX16(0xA1B2U, oku[REG_GS_TLM_SAYAC]);
    TEST_ASSERT_EQUAL_HEX16(0xC3D4U, oku[REG_GS_TLM_SAYAC + 1U]);
    TEST_ASSERT_EQUAL_UINT16(1U, oku[REG_GS_ARKA_UC]);
    /* blok sinirlari */
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_input_oku(&g, REG_IN_SECURE_RESP + 71U, 2U, oku));
    TEST_ASSERT_EQUAL(REG_HATA_ADRES, regmap_input_oku(&g, REG_IN_SECURE_STAT + 15U, 2U, oku));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_oturum_id_ve_nonce);
    RUN_TEST(test_vektor_birlikte_calisma);
    RUN_TEST(test_replay_reddedilir);
    RUN_TEST(test_kurcalama_reddedilir);
    RUN_TEST(test_bicim_ve_oturum);
    RUN_TEST(test_komutlar);
    RUN_TEST(test_azami_boy);
    RUN_TEST(test_duz_yollar_kapali);
    RUN_TEST(test_kodla);
    RUN_TEST(test_telemetri_gmac);
    RUN_TEST(test_telemetri_cercevesi_imzali);
    return UNITY_END();
}
