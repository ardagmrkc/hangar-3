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
    r.pkg_id = (uint16_t)(30U + k);
    r.hedef_dugum = (uint16_t)(0x0100U + k);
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
    TEST_ASSERT_EQUAL_UINT16(2U, a.telem_periyot_ms);      /* 500 Hz */
    TEST_ASSERT_EQUAL_UINT16(HNG_LOG_INFO, a.log_seviyesi);
    TEST_ASSERT_EQUAL_UINT32(0U, a.rng_tohumu);
    TEST_ASSERT_EQUAL_UINT8(0U, a.estop_istendi);
    TEST_ASSERT_EQUAL_UINT8(1U, a.telemetri_acik);
    TEST_ASSERT_EQUAL_UINT8(1U, a.log_akisi_acik);     /* F5 */
    TEST_ASSERT_EQUAL_UINT8(1U, a.otomatik_stok);
    TEST_ASSERT_EQUAL_UINT8(0U, a.siparis_sku);
    TEST_ASSERT_EQUAL_UINT16(REG_KM_VARSAYILAN, a.siparis_km);
    TEST_ASSERT_EQUAL_UINT8(0U, a.komut);
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT8(0U, a.enjeksiyon_izinli);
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
        0x0000U, 0x1194U, 0x5202U, 1002U, 9U, 1234U, 32U, 0x0102U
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
    uint16_t r[REG_IN_TIMING_TABLE_BOYU];      /* uc blogun en buyugu */
    uint16_t sifir[REG_IN_TIMING_TABLE_BOYU];

    _Static_assert(REG_IN_TIMING_TABLE_BOYU >= REG_IN_SECURE_RESP_BOYU, "r yeterli");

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
        { 350U, 7U }, { 399U, 1U }, { 431U, 2U }, { 432U, 1U }, { 499U, 1U }, { 499U, 2U },
        { 475U, 1U }, { 1999U, 1U }, { 2071U, 2U }, { 2072U, 1U }, { 0xFFFFU, 1U },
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
    regmap_ayarlar_t once;

    /* Duz yol: TELEM ve LOG yazilir; RNG_SEED (F7) yalnizca posta kutusundan */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_yaz(&a, 0U, 2U, yeni));
    TEST_ASSERT_EQUAL_UINT16(250U, a.telem_periyot_ms);
    TEST_ASSERT_EQUAL_UINT16(HNG_LOG_DEBUG, a.log_seviyesi);
    once = a;
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_yaz(&a, 0U, REG_HR_SAYISI, yeni));
    TEST_ASSERT_EQUAL_MEMORY(&once, &a, sizeof(a));     /* atomik: hicbiri */

    /* Guvenli yol: filo yeniden uretimi izinliyse (debug, simulator) */
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_RNG_SEED, 2U, &yeni[2]));
    a.filo_uretimi_izinli = 1U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, 0U, REG_HR_SAYISI, yeni));
    TEST_ASSERT_EQUAL_HEX32(0xCAFEF00DU, a.rng_tohumu);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_oku(&a, 0U, REG_HR_SAYISI, r));
    TEST_ASSERT_EQUAL_HEX16_ARRAY(yeni, r, REG_HR_SAYISI);

    /* Tohumun yarilari ayri ayri yazilabilir. */
    r[0] = 0x0001U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_RNG_SEED + 1U, 1U, r));
    TEST_ASSERT_EQUAL_HEX32(0xCAFE0001U, a.rng_tohumu);
    r[0] = 0x0000U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_RNG_SEED, 1U, r));
    TEST_ASSERT_EQUAL_HEX32(0x00000001U, a.rng_tohumu);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_oku(&a, REG_HR_RNG_SEED + 1U, 1U, r));
    TEST_ASSERT_EQUAL_HEX16(0x0001U, r[0]);
}

static void test_holding_deger_sinirlari(void)
{
    uint16_t d[1];

    d[0] = 1U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, d));
    d[0] = 1001U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_holding_yaz(&a, REG_HR_TELEM_PERIOD_MS, 1U, d));
    d[0] = 2U;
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
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 999U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 1070U, 2U, r));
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
    TEST_ASSERT_EQUAL_UINT8(1U, b[3]);              /* AUTO_RESTOCK acilista acik */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_LOG_STREAM_ENABLE, 0U));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_oku(&a, 2U, 1U, b));
    TEST_ASSERT_EQUAL_UINT8(0U, b[0]);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_yaz(&a, REG_COIL_AUTO_RESTOCK, 0U));
    TEST_ASSERT_EQUAL_UINT8(0U, a.otomatik_stok);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_coil_oku(&a, 2U, 2U, b));
    TEST_ASSERT_EQUAL_UINT8(0U, b[1]);

    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_coil_yaz(&a, 1U, 2U));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_yaz(&a, REG_COIL_SAYISI, 1U));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_oku(&a, 3U, 2U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_oku(&a, 0U, 0U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_oku(NULL, 0U, 1U, b));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_coil_yaz(NULL, 0U, 1U));
}

/* F4: siparis komutu 10-12, FC16 ile tek istekte. */
static void test_siparis_komutu(void)
{
    uint16_t const komut[REG_HR_SIPARIS_SAYISI] = { 3U, 120U, DSP_KOMUT_SIPARIS };
    uint16_t r[REG_HR_SIPARIS_SAYISI];
    regmap_ayarlar_t once;

    /* F7: duz Modbus'tan yazilamaz, yalnizca posta kutusundan */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_ORDER_SKU, REG_HR_SIPARIS_SAYISI, komut));
    TEST_ASSERT_EQUAL_UINT8(0U, a.komut);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_ORDER_SKU, REG_HR_SIPARIS_SAYISI, komut));
    TEST_ASSERT_EQUAL_UINT8(3U, a.siparis_sku);
    TEST_ASSERT_EQUAL_UINT16(120U, a.siparis_km);
    TEST_ASSERT_EQUAL_UINT8(DSP_KOMUT_SIPARIS, a.komut);

    /* COMMAND tek seferliktir: her zaman 0 okunur. */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_oku(&a, REG_HR_ORDER_SKU, REG_HR_SIPARIS_SAYISI, r));
    TEST_ASSERT_EQUAL_UINT16(3U, r[0]);
    TEST_ASSERT_EQUAL_UINT16(120U, r[1]);
    TEST_ASSERT_EQUAL_UINT16(0U, r[2]);

    /* Gecersiz degerler: hicbiri yazilmaz. */
    once = a;
    r[0] = ENV_SKU_SAYISI;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_ORDER_SKU, 1U, r));
    r[0] = 0U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_ORDER_KM, 1U, r));
    r[0] = DSP_KM_AZAMI + 1U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_ORDER_KM, 1U, r));
    r[0] = DSP_KOMUT_URUN_GETIR + 1U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_COMMAND, 1U, r));
    r[0] = 1U;
    r[1] = DSP_KM_AZAMI;
    r[2] = 9U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_ORDER_SKU, 3U, r));
    TEST_ASSERT_EQUAL_MEMORY(&once, &a, sizeof(a));

    /* Bloklar arasindaki bosluk ve sinirlar. */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 9U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 3U, 8U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 12U, 2U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_guvenli_yaz(&a, 13U, 1U, r));
}

/* F4 ozet / siparis / urun / is bloklari. */
static void test_f4_bloklari(void)
{
    static is_tablosu_t t;
    static urun_t urunler[ENV_URUN_AZAMI];
    dsp_ozet_t o;
    env_ozet_t e;
    regmap_f4_ek_t ek;
    uint16_t r[125];

    (void)memset(&t, 0, sizeof(t));
    (void)memset(urunler, 0, sizeof(urunler));
    (void)memset(&o, 0, sizeof(o));
    (void)memset(&e, 0, sizeof(e));
    (void)memset(&ek, 0, sizeof(ek));

    o.siparis_alinan = 7U;
    o.siparis_teslim = 5U;
    o.teslim_arda = 2U;
    o.teslim_baska = 3U;
    o.en_uzun_bekleme_ms = 61999U;
    o.en_uzun_hazmat_bekleme_ms = 45999U;
    o.yaslanma = 7U;
    o.aktif_is = 9U;
    o.bekleyen_is = 2U;
    o.son_komut_sonucu = DSP_SONUC_DOLU;
    o.otomatik_stok = 1U;
    e.aktif = 20U;
    e.tutarli = 1U;
    e.mevcut[5] = 4U;
    e.sayac.gelen = 25U;
    ek.rampa_bos = 1U;
    ek.sarj_bos[2] = 2U;
    ek.rez_engellenen = 100000U;        /* doyar */
    ek.askiya = 3U;

    t.siparisler[3].id = 41U;
    t.siparisler[3].sku = 2U;
    t.siparisler[3].durum = SIP_TESLIM_EDILDI;
    t.siparisler[3].adim = SIP_ADIM_BITTI;
    t.siparisler[3].km = 70U;
    t.siparisler[3].urun_id = 12U;
    t.siparisler[3].kargo = KARGO_BASKA;
    t.siparisler[3].hasar_sayisi = 1U;
    t.siparisler[3].t_alindi_ms = 1000U;
    t.siparisler[3].t_bitti_ms = 93500U;
    t.siparisler[4].id = 42U;
    t.siparisler[4].durum = SIP_HAZIRLANIYOR;
    t.siparisler[4].t_alindi_ms = 5000U;

    t.isler[10].id = 300U;
    t.isler[10].tur = IS_TUR_TRANSFER;
    t.isler[10].durum = IS_IN_PROGRESS;
    t.isler[10].sahip = 0x1AU;
    t.isler[10].oncelik = IS_ONC_NORMAL;
    t.isler[10].etkin_oncelik = IS_ONC_HAZMAT;     /* yaslandi: 2 -> 1 */
    t.isler[10].siparis_id = 42U;
    t.isler[10].urun_id = 12U;
    t.isler[10].t_olusma_ms = 50000U;
    t.isler[2].id = 301U;
    t.isler[2].tur = IS_TUR_COUNT;
    t.isler[2].durum = IS_PENDING;
    t.isler[2].t_olusma_ms = 90000U;

    urunler[0].id = 12U;
    urunler[0].sku = 2U;
    urunler[0].durum = URUN_TASINIYOR;
    urunler[0].dugum = (dugum_t)HRT_YOK;
    urunler[0].tutan = 0x1AU;
    urunler[0].bayrak = (uint8_t)(ENV_B_BOZUK | ENV_B_PAKETLI);   /* gercek bozukluk gizli */
    urunler[31].id = 13U;
    urunler[31].durum = URUN_RAFTA;
    urunler[31].dugum = 77U;
    urunler[31].bayrak = (uint8_t)(ENV_B_BOZUK | ENV_B_BOZUK_BILINEN);

    regmap_f4_kodla(&g, &o, &t, urunler, &e, &ek, 100000U);

    /* sistem blogu: ACTIVE_JOBS / PENDING_JOBS */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_ACTIVE_JOBS, 2U, r));
    TEST_ASSERT_EQUAL_UINT16(9U, r[0]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[1]);

    /* ozet tek istekte */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_DSP_TABAN, REG_IN_DSP_BOYU, r));
    TEST_ASSERT_EQUAL_UINT16(7U, r[REG_DSP_SIP_ALINAN]);
    TEST_ASSERT_EQUAL_UINT16(5U, r[REG_DSP_SIP_TESLIM]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[REG_DSP_TESLIM_ARDA]);
    TEST_ASSERT_EQUAL_UINT16(3U, r[REG_DSP_TESLIM_BASKA]);
    TEST_ASSERT_EQUAL_UINT16(61U, r[REG_DSP_EN_UZUN_BEKLEME_S]);
    TEST_ASSERT_EQUAL_UINT16(DSP_SONUC_DOLU, r[REG_DSP_SON_SONUC]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DSP_OTOMATIK_STOK]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DSP_RAMPA_BOS]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[REG_DSP_SARJ_BOS_A + 2U]);
    TEST_ASSERT_EQUAL_UINT16(20U, r[REG_DSP_URUN_AKTIF]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DSP_ENV_TUTARLI]);
    TEST_ASSERT_EQUAL_UINT16(25U, r[REG_DSP_URUN_GELEN]);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, r[REG_DSP_REZ_ENGELLENEN]);
    TEST_ASSERT_EQUAL_UINT16(4U, r[REG_DSP_STOK + 5U]);
    TEST_ASSERT_EQUAL_UINT16(3U, r[REG_DSP_ASKIYA]);
    TEST_ASSERT_EQUAL_UINT16(7U, r[REG_DSP_YASLANMA]);
    TEST_ASSERT_EQUAL_UINT16(45U, r[REG_DSP_EN_UZUN_HAZMAT_S]);

    /* siparis tablosu tek istekte (112) */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_SIPARIS_TABAN, REG_IN_SIPARIS_BOYU, r));
    TEST_ASSERT_EQUAL_UINT16(0U, r[0]);
    TEST_ASSERT_EQUAL_UINT16(41U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_ID]);
    TEST_ASSERT_EQUAL_HEX16(0x0204U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_SKU_DURUM]);
    TEST_ASSERT_EQUAL_HEX16(0x0500U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_ADIM_NEDEN]);
    TEST_ASSERT_EQUAL_UINT16(70U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_KM]);
    TEST_ASSERT_EQUAL_UINT16(12U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_URUN]);
    TEST_ASSERT_EQUAL_HEX16(0x0201U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_KARGO_HASAR]);
    TEST_ASSERT_EQUAL_UINT16(92U, r[(3U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_SURE_S]);   /* bitti: toplam */
    TEST_ASSERT_EQUAL_UINT16(95U, r[(4U * REG_SIPARIS_BLOK_BOYU) + REG_SIPARIS_SURE_S]);   /* suruyor */

    /* urun tablosu iki istekte (64 + 64) */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_URUN_TABAN, 64U, r));
    TEST_ASSERT_EQUAL_UINT16(12U, r[REG_URUN_ID]);
    TEST_ASSERT_EQUAL_HEX16(0x0202U, r[REG_URUN_SKU_DURUM]);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, r[REG_URUN_DUGUM]);
    TEST_ASSERT_EQUAL_HEX16((uint16_t)((ENV_B_PAKETLI << 8U) | 0x1AU), r[REG_URUN_BAYRAK_TUTAN]);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_URUN_TABAN + 64U, 64U, r));
    TEST_ASSERT_EQUAL_UINT16(13U, r[60U + REG_URUN_ID]);
    TEST_ASSERT_EQUAL_UINT16(77U, r[60U + REG_URUN_DUGUM]);
    TEST_ASSERT_EQUAL_HEX16((uint16_t)(ENV_B_BOZUK_BILINEN << 8U), r[60U + REG_URUN_BAYRAK_TUTAN]);

    /* is tablosu: sayi + bos olmayan isler tablo sirasiyla */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_IS_TABAN, 125U, r));
    TEST_ASSERT_EQUAL_UINT16(2U, r[0]);
    TEST_ASSERT_EQUAL_UINT16(301U, r[1U + REG_IS_ID]);
    TEST_ASSERT_EQUAL_HEX16((uint16_t)((IS_TUR_COUNT << 8U) | IS_PENDING), r[1U + REG_IS_TUR_DURUM]);
    TEST_ASSERT_EQUAL_UINT16(10U, r[1U + REG_IS_YAS_S]);
    TEST_ASSERT_EQUAL_UINT16(300U, r[7U + REG_IS_ID]);
    /* sahip | temel oncelik (ust 4 bit) | etkin oncelik (alt 4 bit) */
    TEST_ASSERT_EQUAL_HEX16((uint16_t)((0x1AU << 8U) | (IS_ONC_NORMAL << REG_IS_ONCELIK_KAYMA) | IS_ONC_HAZMAT),
                            r[7U + REG_IS_SAHIP_ONCELIK]);
    TEST_ASSERT_EQUAL_UINT16(42U, r[7U + REG_IS_SIPARIS]);
    TEST_ASSERT_EQUAL_UINT16(12U, r[7U + REG_IS_URUN]);
    TEST_ASSERT_EQUAL_UINT16(50U, r[7U + REG_IS_YAS_S]);
    TEST_ASSERT_EQUAL_UINT16(0U, r[13U + REG_IS_ID]);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_IS_TABAN + 260U, 125U, r));

    /* bloklar arasi bosluklar */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 480U, 1U, r));
    /* F8: zamanlama tablosu 1700-1819; 500-599 artik bos */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 500U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 599U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 1699U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, 1819U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 1819U, 2U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 1820U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 648U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 640U, 20U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 762U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, 1199U, 1U, r));       /* son urun (99) */
    TEST_ASSERT_EQUAL_UINT16(0U, r[0]);
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 1199U, 2U, r));  /* urun|is siniri */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 1585U, 1U, r));

    /* kopya yoksa (NULL) blok sifirlanir */
    regmap_f4_kodla(&g, NULL, NULL, NULL, NULL, NULL, 0U);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_IS_TABAN, 1U, r));
    TEST_ASSERT_EQUAL_UINT16(0U, r[0]);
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

/* ---- F5: fault kaydi (400-431), guvenlik blogu (440-471), sistem komutu -- */

static void test_fault_ve_guvenlik_bloklari(void)
{
    fault_record_t f;
    uint16_t r[REG_IN_GUVENLIK_BOYU];
    uint32_t i;

    (void)memset(&f, 0, sizeof(f));
    f.type = FAULT_MEM;
    f.pc = 0x08012345UL;
    fault_gorev_adi_yaz(&f, "Robot10");
    fault_regmap_kodla(&f, g.fault);
    for (i = 0U; i < REG_IN_GUVENLIK_BOYU; i++)
    {
        g.guvenlik[i] = (uint16_t)(0x1000U + i);
    }

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_FAULT_RECORD, REG_IN_FAULT_RECORD_BOYU, r));
    TEST_ASSERT_EQUAL_UINT16(FAULT_MEM, r[FREG_TIP]);
    TEST_ASSERT_EQUAL_HEX16(0x0801U, r[FREG_PC]);
    TEST_ASSERT_EQUAL_HEX16(0x2345U, r[FREG_PC + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0x526FU, r[FREG_GOREV]);

    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_GUVENLIK_TABAN, REG_IN_GUVENLIK_BOYU, r));
    TEST_ASSERT_EQUAL_HEX16(0x1000U, r[REG_GV_SON_KOMUT]);
    TEST_ASSERT_EQUAL_HEX16(0x101FU, r[REG_IN_GUVENLIK_BOYU - 1U]);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_GUVENLIK_TABAN + REG_GV_LOG_DROPS, 2U, r));
    TEST_ASSERT_EQUAL_HEX16(0x100CU, r[0]);

    /* blok disi: 432-439 ve 472 */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 436U, 1U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 471U, 2U, r));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_input_oku(&g, 472U, 1U, r));
}

static void test_sistem_komutu(void)
{
    uint16_t const mod[3] = { SYS_KOMUT_MOD, 2U, HNG_MOD_YANGIN };
    uint16_t const caps[3] = { SYS_KOMUT_CAPS, 15U, 0x0009U };
    uint16_t r[3];
    uint16_t d[3];

    /* F7: duz Modbus'tan yazilamaz, yalnizca posta kutusundan */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_yaz(&a, REG_HR_SYS_KOMUT, 3U, mod));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);

    /* Uc register tek istekte: komut ve argumanlar birlikte */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, mod));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_MOD, a.sys_komut);
    TEST_ASSERT_EQUAL_UINT16(2U, a.sys_arg1);
    TEST_ASSERT_EQUAL_UINT16(HNG_MOD_YANGIN, a.sys_arg2);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_holding_oku(&a, REG_HR_SYS_KOMUT, 3U, r));
    TEST_ASSERT_EQUAL_UINT16(0U, r[0]);                 /* komut okunurken 0 */
    TEST_ASSERT_EQUAL_UINT16(2U, r[1]);

    /* Argumanlar once, komut sonra (FC06): saklanan argumanlarla denetlenir */
    a.sys_komut = SYS_KOMUT_YOK;
    d[0] = 15U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_ARG1, 1U, d));
    d[0] = SYS_KOMUT_CAPS;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 1U, d));
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, caps));
    /* Gecersiz maske regmap'te reddedilmez: Safety NACK eder ve sayar */
    d[0] = SYS_KOMUT_CAPS; d[1] = 3U; d[2] = 0x0018U;   /* CARRY | HEAVY, MOVE yok */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));

    /* F8: zamanlama tablosunu sifirla (argumansiz) */
    a.sys_komut = SYS_KOMUT_YOK;
    d[0] = SYS_KOMUT_ZAMANLAMA_SIFIRLA; d[1] = 0U; d[2] = 0U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_ZAMANLAMA_SIFIRLA, a.sys_komut);

    /* Gecersiz degerler: hicbiri yazilmaz */
    a.sys_komut = SYS_KOMUT_YOK;
    d[0] = SYS_KOMUT_SAYISI; d[1] = 0U; d[2] = 0U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[0] = SYS_KOMUT_MOD; d[1] = HNG_DEPO_SAYISI; d[2] = HNG_MOD_NORMAL;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[1] = 0U; d[2] = HNG_MOD_BAKIM + 1U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[0] = SYS_KOMUT_CAPS; d[1] = HNG_AZAMI_ROBOT; d[2] = 0U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_YOK, a.sys_komut);

    /* FAULT_INJECT yalnizca izin varken (debug derlemesi) */
    d[0] = SYS_KOMUT_ENJEKSIYON; d[1] = ENJ_NULL_YAZ; d[2] = 0U;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    a.enjeksiyon_izinli = 1U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[1] = ENJ_SAYISI;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[1] = ENJ_YOK;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));

    /* F6 robot arizasi: izin (debug / simulator), robot ve kod sinirlari;
     * kod 0 onarim */
    TEST_ASSERT_EQUAL_UINT8(0U, a.robot_ariza_izinli);
    d[0] = SYS_KOMUT_ROBOT_ARIZA; d[1] = 3U; d[2] = HNG_ARIZA_COMM;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    a.robot_ariza_izinli = 1U;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    TEST_ASSERT_EQUAL_UINT8(SYS_KOMUT_ROBOT_ARIZA, a.sys_komut);
    d[2] = HNG_ARIZA_YOK;
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[2] = HNG_ARIZA_SAYISI;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[2] = HNG_ARIZA_COMM | HNG_ARIZA_KALICI;          /* kalici ariza */
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[2] = HNG_ARIZA_KALICI;                            /* kalici onarim yok */
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[2] = HNG_ARIZA_SAYISI | HNG_ARIZA_KALICI;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[2] = 0x0100U | HNG_ARIZA_MOTOR;                   /* ust bayt */
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));
    d[1] = HNG_AZAMI_ROBOT; d[2] = HNG_ARIZA_MOTOR;
    TEST_ASSERT_EQUAL_INT(REG_HATA_DEGER, regmap_guvenli_yaz(&a, REG_HR_SYS_KOMUT, 3U, d));

    /* Blok disi */
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_guvenli_yaz(&a, REG_HR_SYS_ARG2, 2U, d));
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES, regmap_holding_oku(&a, 19U, 2U, r));
}

/* F6 devir blogu 1600-1631: sayaclar, maske, robot basina tespit/kod. */
static void test_devir_blogu(void)
{
    dsp_ozet_t o;
    regmap_f4_ek_t ek;
    uint16_t r[REG_IN_DEVIR_BOYU];

    (void)memset(&o, 0, sizeof(o));
    (void)memset(&ek, 0, sizeof(ek));
    o.robot_ariza = 3U;
    o.kira_doldu = 1U;
    o.devir = 2U;
    o.kurtarma = 1U;
    o.devir_tamam = 1U;
    o.devir_basarisiz = 1U;
    o.robot_donen = 2U;
    o.son_devir_ms = 50U;
    o.en_uzun_devir_ms = 70000U;           /* doyar */
    o.arizali_maske = 0x0201U;
    o.ariza_tespit[9] = DSP_TESPIT_HB;
    o.ariza_kod[9] = HNG_ARIZA_COMM;
    ek.fencing_red = 4U;
    ek.robot_ariza_izinli = 1U;
    ek.kendi_toparlama = 5U;
    ek.servis_ustlenme = 3U;
    ek.servis_onarim = 2U;
    ek.en_uzun_servis_ms = 46050U;
    regmap_f4_kodla(&g, &o, NULL, NULL, NULL, &ek, 0U);
    TEST_ASSERT_EQUAL_INT(REG_TAMAM, regmap_input_oku(&g, REG_IN_DEVIR_TABAN, REG_IN_DEVIR_BOYU, r));
    TEST_ASSERT_EQUAL_UINT16(3U, r[REG_DV_ROBOT_ARIZA]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DV_KIRA_DOLDU]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[REG_DV_DEVIR]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DV_KURTARMA]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DV_DEVIR_TAMAM]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DV_DEVIR_BASARISIZ]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[REG_DV_ROBOT_DONEN]);
    TEST_ASSERT_EQUAL_UINT16(50U, r[REG_DV_SON_DEVIR_MS]);
    TEST_ASSERT_EQUAL_UINT16(0xFFFFU, r[REG_DV_EN_UZUN_DEVIR_MS]);
    TEST_ASSERT_EQUAL_UINT16(0x0201U, r[REG_DV_ARIZALI_MASKE]);
    TEST_ASSERT_EQUAL_UINT16(4U, r[REG_DV_STALE]);
    TEST_ASSERT_EQUAL_UINT16(1U, r[REG_DV_ARIZA_IZINLI]);
    TEST_ASSERT_EQUAL_UINT16(5U, r[REG_DV_KENDI_TOPARLAMA]);
    TEST_ASSERT_EQUAL_UINT16(3U, r[REG_DV_SERVIS_USTLENME]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[REG_DV_SERVIS_ONARIM]);
    TEST_ASSERT_EQUAL_UINT16(460U, r[REG_DV_EN_UZUN_SERVIS_DS]);
    TEST_ASSERT_EQUAL_UINT16((DSP_TESPIT_HB << 8U) | HNG_ARIZA_COMM, r[REG_DV_ROBOT + 9U]);
    TEST_ASSERT_EQUAL_UINT16(0U, r[REG_DV_ROBOT]);
    TEST_ASSERT_EQUAL_INT(REG_HATA_ADRES,
                          regmap_input_oku(&g, REG_IN_DEVIR_TABAN + REG_IN_DEVIR_BOYU - 1U, 2U, r));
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
    RUN_TEST(test_siparis_komutu);
    RUN_TEST(test_f4_bloklari);
    RUN_TEST(test_estop_kilitlenir);
    RUN_TEST(test_discrete_inputlar);
    RUN_TEST(test_fault_ve_guvenlik_bloklari);
    RUN_TEST(test_sistem_komutu);
    RUN_TEST(test_devir_blogu);
    return UNITY_END();
}
