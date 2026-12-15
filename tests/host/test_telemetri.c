/* telemetri.c ve bus.c testleri: 26 baytlik robot kaydi (big-endian,
 * isaretli alanlar), 16 robotluk cerceve 416 bayt yuk, otobus teslim kurali
 * ve dokumandaki ornek E-STOP cercevesi. */
#include "unity.h"
#include "telemetri.h"
#include "bus.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

static uint8_t tampon[TLM_CERCEVE_AZAMI + 8U];

static robot_t ornek_robot(void)
{
    robot_t r;

    (void)memset(&r, 0, sizeof(r));
    r.id = 0x1AU;
    r.type = HNG_ROBOT_SAYIM;
    r.state = HNG_RDURUM_MOVING;
    r.pos.x_mm = 42000;
    r.pos.y_mm = -4000;
    r.pos.z_mm = 1500;
    r.vx = -1500;
    r.vy = 0;
    r.vz = 500;
    r.battery_pct = 87U;
    r.fault_code = 0U;
    r.job_id = 0x1234U;
    r.job_epoch = 7U;
    return r;
}

static void test_robot_kaydi_bayt_duzeni(void)
{
    /* docs/icd.md'deki ornek; GUI ve Lua testleri ayni baytlari kullanir. */
    static const uint8_t beklenen[TLM_ROBOT_BOYU] =
    {
        0x1A, 0x01,
        0x00, 0x00, 0xA4, 0x10,     /* x  42000  */
        0xFF, 0xFF, 0xF0, 0x60,     /* y  -4000  */
        0x00, 0x00, 0x05, 0xDC,     /* z  1500   */
        0xFA, 0x24,                 /* vx -1500  */
        0x00, 0x00,                 /* vy 0      */
        0x01, 0xF4,                 /* vz 500    */
        0x57, 0x00,                 /* %87, ariza 0 */
        0x12, 0x34, 0x00, 0x07      /* is 0x1234, epoch 7 */
    };
    robot_t const r = ornek_robot();
    uint8_t kayit[TLM_ROBOT_BOYU];
    robot_t c;

    tlm_robot_kodla(&r, kayit);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(beklenen, kayit, TLM_ROBOT_BOYU);

    (void)memset(&c, 0, sizeof(c));
    c.type = HNG_ROBOT_GEZGIN;
    tlm_robot_coz(kayit, &c);
    TEST_ASSERT_EQUAL_UINT8(r.id, c.id);
    TEST_ASSERT_EQUAL_UINT8(r.state, c.state);
    TEST_ASSERT_EQUAL_INT32(-4000, c.pos.y_mm);
    TEST_ASSERT_EQUAL_INT16(-1500, c.vx);
    TEST_ASSERT_EQUAL_INT16(500, c.vz);
    TEST_ASSERT_EQUAL_UINT8(87U, c.battery_pct);
    TEST_ASSERT_EQUAL_UINT16(0x1234U, c.job_id);
    TEST_ASSERT_EQUAL_UINT16(7U, c.job_epoch);
    TEST_ASSERT_EQUAL_UINT8(HNG_ROBOT_GEZGIN, c.type);     /* kayitta yok: dokunulmaz */

    tlm_robot_kodla(NULL, kayit);
    tlm_robot_coz(kayit, NULL);
}

static void test_16_robot_416_bayt_tek_pakette(void)
{
    robot_t robotlar[HNG_AZAMI_ROBOT];
    hng_cerceve_t c;
    size_t yazilan = 0U;
    uint8_t k;

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        robotlar[k] = ornek_robot();
        robotlar[k].id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
        robotlar[k].pos.x_mm = (int32_t)k * 1000;
    }

    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM,
        tlm_cerceve_kodla(robotlar, HNG_AZAMI_ROBOT, 513U, 0U, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(430U, yazilan);                /* 12 + 416 + 2 */
    TEST_ASSERT_TRUE(yazilan <= HNG_UDP_AZAMI);

    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, yazilan, &c));
    TEST_ASSERT_EQUAL_UINT8(HNG_TIP_TELEMETRY, c.tip);
    TEST_ASSERT_EQUAL_UINT8(HNG_DUGUM_STM32, c.kaynak);
    TEST_ASSERT_EQUAL_UINT8(HNG_DUGUM_PC, c.hedef);
    TEST_ASSERT_EQUAL_UINT8(0U, c.bayraklar);
    TEST_ASSERT_EQUAL_UINT16(513U, c.sira);
    TEST_ASSERT_EQUAL_UINT16(416U, c.yuk_boyu);
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        robot_t r;

        tlm_robot_coz(&c.yuk[(size_t)k * TLM_ROBOT_BOYU], &r);
        TEST_ASSERT_EQUAL_UINT8(HNG_DUGUM_ROBOT_ILK + k, r.id);
        TEST_ASSERT_EQUAL_INT32((int32_t)k * 1000, r.pos.x_mm);
    }

    /* F7: imzali -> AUTH, etiket yeri sifir (oturum_tlm_imzala doldurur) */
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM,
        tlm_cerceve_kodla(robotlar, HNG_AZAMI_ROBOT, 513U, 1U, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(446U, yazilan);                /* 12 + 416 + 2 + 16 */
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, yazilan, &c));
    TEST_ASSERT_EQUAL_UINT8(HNG_BAYRAK_AUTH, c.bayraklar);
    TEST_ASSERT_EQUAL_UINT8(0U, tampon[445]);

    /* 12 robot: 312 bayt yuk */
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM,
        tlm_cerceve_kodla(robotlar, 12U, 0U, 0U, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(12U + 312U + 2U, yazilan);
}

static void test_telemetri_hatali_girdiler(void)
{
    robot_t robotlar[HNG_AZAMI_ROBOT + 1U];
    size_t yazilan = 0U;

    (void)memset(robotlar, 0, sizeof(robotlar));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE,
        tlm_cerceve_kodla(robotlar, 0U, 0U, 0U, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE,
        tlm_cerceve_kodla(robotlar, HNG_AZAMI_ROBOT + 1U, 0U, 0U, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE,
        tlm_cerceve_kodla(NULL, 1U, 0U, 0U, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_YER,
        tlm_cerceve_kodla(robotlar, 16U, 0U, 0U, tampon, 429U, &yazilan));
    /* F7 AUTH: etiket yeri dahil 446 bayt gerekir */
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_YER,
        tlm_cerceve_kodla(robotlar, 16U, 0U, 1U, tampon, 445U, &yazilan));
}

static void test_otobus_teslim_kurali(void)
{
    static const uint8_t depolar[HNG_AZAMI_ROBOT] =
        { 0, 0, 1, 1, 2, 2, 0, 1, 2, 0, 1, 2, 2, 2, 0, 1 };

    TEST_ASSERT_EQUAL_HEX32(0xFFFFU, bus_alicilar(HNG_HEDEF_HERKES, depolar, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0FFFU, bus_alicilar(HNG_HEDEF_HERKES, depolar, 12U));
    TEST_ASSERT_EQUAL_HEX32(0xFFFFU, bus_alicilar(HNG_HEDEF_HERKES, depolar, 200U));
    /* A: 0,1,6,9,14 */
    TEST_ASSERT_EQUAL_HEX32(0x4243U, bus_alicilar(HNG_HEDEF_DEPO_A, depolar, 16U));
    /* C: 4,5,8,11,12,13 ama yalnizca ilk 12 robot filoda */
    TEST_ASSERT_EQUAL_HEX32(0x0930U, bus_alicilar(HNG_HEDEF_DEPO_C, depolar, 12U));
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_alicilar(HNG_HEDEF_DEPO_B, NULL, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0008U, bus_alicilar(0x13U, depolar, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x8000U, bus_alicilar(0x1FU, depolar, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_alicilar(0x1FU, depolar, 12U));  /* filoda yok */
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_alicilar(HNG_DUGUM_STM32, depolar, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_alicilar(HNG_DUGUM_PC, depolar, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_alicilar(0x20U, depolar, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_alicilar(0xFDU, depolar, 16U));
}

/* F6: dinleyici servis robotlari (kabul filtresi) */
static void test_dinleyici_servis_robotlari(void)
{
    uint8_t tipler[HNG_AZAMI_ROBOT];
    uint8_t k;

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        tipler[k] = HNG_ROBOT_TASIYICI;
    }
    tipler[13] = HNG_ROBOT_SERVIS;
    tipler[14] = HNG_ROBOT_SERVIS;
    tipler[15] = HNG_ROBOT_SERVIS;
    TEST_ASSERT_EQUAL_HEX32(0xE000U, bus_dinleyenler(HNG_TIP_HEARTBEAT, 0x12U, tipler, 16U));
    TEST_ASSERT_EQUAL_HEX32(0xE000U, bus_dinleyenler(HNG_TIP_FAULT_REPORT, 0x12U, tipler, 16U));
    TEST_ASSERT_EQUAL_HEX32(0xA000U, bus_dinleyenler(HNG_TIP_SERVIS, 0x1EU, tipler, 16U)); /* gonderen haric */
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_dinleyenler(HNG_TIP_TASK_ASSIGN, 0x01U, tipler, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_dinleyenler(HNG_TIP_PROGRESS, 0x12U, tipler, 16U));
    TEST_ASSERT_EQUAL_HEX32(0x2000U, bus_dinleyenler(HNG_TIP_HEARTBEAT, 0x12U, tipler, 14U)); /* filo 14 */
    TEST_ASSERT_EQUAL_HEX32(0x0000U, bus_dinleyenler(HNG_TIP_HEARTBEAT, 0x12U, NULL, 16U));
}

static void test_dokumandaki_estop_cercevesi(void)
{
    /* Dokuman: "Ornek otobus E-STOP'u (SEQ 42, payload 00 = global)" */
    static const uint8_t dokuman[] =
        { 0xA5, 0x5A, 0x02, 0x7F, 0x01, 0xFF, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x01, 0x00, 0xEE, 0x34 };
    bus_mesaj_t m;
    size_t yazilan = 0U;

    TEST_ASSERT_EQUAL_size_t(64U, sizeof(bus_mesaj_t));
    bus_estop_hazirla(&m, 42U);
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, bus_kodla(&m, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(sizeof(dokuman), yazilan);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(dokuman, tampon, sizeof(dokuman));
}

static void test_heartbeat_ve_kodlama_sinirlari(void)
{
    robot_t r = ornek_robot();
    bus_mesaj_t m;
    hng_cerceve_t c;
    size_t yazilan = 0U;

    r.state = HNG_RDURUM_WORKING;
    r.fault_code = 3U;
    bus_hb_hazirla(&m, &r, 0x0123U, 0xBEEFU);
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, bus_kodla(&m, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(12U + 6U + 2U, yazilan);
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, cerceve_coz(tampon, yazilan, &c));
    TEST_ASSERT_EQUAL_UINT8(HNG_TIP_HEARTBEAT, c.tip);
    TEST_ASSERT_EQUAL_UINT8(0x1AU, c.kaynak);
    TEST_ASSERT_EQUAL_UINT8(HNG_DUGUM_STM32, c.hedef);
    TEST_ASSERT_EQUAL_UINT16(0xBEEFU, c.sira);
    TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_WORKING, c.yuk[0]);
    TEST_ASSERT_EQUAL_UINT8(87U, c.yuk[1]);
    TEST_ASSERT_EQUAL_UINT8(3U, c.yuk[2]);
    TEST_ASSERT_EQUAL_UINT8(0U, c.yuk[3]);
    TEST_ASSERT_EQUAL_UINT8(0x01U, c.yuk[4]);     /* F6: dugum, big-endian */
    TEST_ASSERT_EQUAL_UINT8(0x23U, c.yuk[5]);

    /* AUTH bayragi F7'ye kadar dusurulur (etiketsiz cerceve) */
    m.bayraklar = HNG_BAYRAK_AUTH | HNG_BAYRAK_ACK_REQ;
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, bus_kodla(&m, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_HEX8(HNG_BAYRAK_ACK_REQ, tampon[HNG_OFS_FLAGS]);

    /* sifir yuk ve sinir disi yuk */
    m.yuk_boyu = 0U;
    TEST_ASSERT_EQUAL_INT(CERCEVE_TAMAM, bus_kodla(&m, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_size_t(14U, yazilan);
    m.yuk_boyu = BUS_YUK_AZAMI + 1U;
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, bus_kodla(&m, tampon, sizeof(tampon), &yazilan));
    TEST_ASSERT_EQUAL_INT(CERCEVE_HATA_PARAMETRE, bus_kodla(NULL, tampon, sizeof(tampon), &yazilan));
    bus_hb_hazirla(NULL, &r, 0U, 0U);
    bus_hb_hazirla(&m, NULL, 0U, 0U);
    bus_estop_hazirla(NULL, 0U);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_robot_kaydi_bayt_duzeni);
    RUN_TEST(test_16_robot_416_bayt_tek_pakette);
    RUN_TEST(test_telemetri_hatali_girdiler);
    RUN_TEST(test_otobus_teslim_kurali);
    RUN_TEST(test_dinleyici_servis_robotlari);
    RUN_TEST(test_dokumandaki_estop_cercevesi);
    RUN_TEST(test_heartbeat_ve_kodlama_sinirlari);
    return UNITY_END();
}
