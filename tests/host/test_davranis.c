/* davranis.c testleri: devriye her tipte fiziksel sinirlar icinde kalir,
 * E-STOP robotu ayni adimda durdurur, MOVE'u olmayan robot yatayda gitmez,
 * batarya yolla azalir, ayni tohum ayni hareketi verir. */
#include "unity.h"
#include "davranis.h"
#include "fleet_gen.h"

#include <stdlib.h>
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

#define DT          KIN_ADIM_MS
#define DV          ((KIN_A_MAX * KIN_ADIM_MS) / 1000U)
#define ON_DAKIKA   (10U * 60U * 1000U / KIN_ADIM_MS)      /* 12000 adim */

typedef struct
{
    uint32_t yatay_yol_mm;
    int32_t  z_en_cok;
    uint32_t durum_goruldu;     /* bit: HNG_RDURUM_* */
} ozet_t;

static robot_t robot_kur(uint8_t tip, uint8_t depo, uint8_t satir, uint8_t sutun)
{
    robot_t r;

    (void)memset(&r, 0, sizeof(r));
    r.id = 0x13U;
    r.type = tip;
    r.depot = depo;
    r.state = HNG_RDURUM_IDLE;
    r.caps = filo_tip_yetenekleri(tip);
    r.caps_override = HNG_CAP_HEPSI;
    r.pos = yol_dugum_konumu(yol_hucre(depo, satir, sutun));
    r.battery_pct = 100U;
    return r;
}

/* adim kadar surer, her adimda fiziksel sinirlari denetler. */
static ozet_t surdur(davranis_t *d, robot_t *r, uint32_t adim, uint32_t izin)
{
    dv_tip_t const t = davranis_tip(r->type);
    int32_t const depo_x = (int32_t)r->depot * HNG_DEPO_ARALIGI_MM;
    ozet_t o;
    uint32_t i;

    (void)memset(&o, 0, sizeof(o));
    for (i = 0U; i < adim; i++)
    {
        robot_t const once = *r;
        uint32_t yatay;
        int32_t dx;
        int32_t dy;

        davranis_adim(d, r, (uint16_t)(r->caps & r->caps_override), izin, DT);

        /* kendi deposunun icinde */
        TEST_ASSERT_TRUE(r->pos.x_mm >= depo_x);
        TEST_ASSERT_TRUE(r->pos.x_mm < (depo_x + 24000));
        TEST_ASSERT_TRUE(r->pos.y_mm >= 0);
        TEST_ASSERT_TRUE(r->pos.y_mm < 24000);
        TEST_ASSERT_TRUE(r->pos.z_mm >= 0);
        TEST_ASSERT_TRUE(r->pos.z_mm <= t.z_azami);

        /* hiz sinirlari: yatay ve dikey ayri parcalarda */
        yatay = kin_karekok((uint64_t)((int64_t)r->vx * r->vx + (int64_t)r->vy * r->vy));
        TEST_ASSERT_TRUE(yatay <= t.v_yatay);
        TEST_ASSERT_TRUE((uint32_t)abs(r->vz) <= t.v_dikey);

        /* a_max: her bilesen adim basina en fazla dv (+1 yuvarlama) */
        TEST_ASSERT_TRUE((uint32_t)abs(r->vx - once.vx) <= DV + 1U);
        TEST_ASSERT_TRUE((uint32_t)abs(r->vy - once.vy) <= DV + 1U);
        TEST_ASSERT_TRUE((uint32_t)abs(r->vz - once.vz) <= DV + 1U);

        /* konum degisimi hizla tutarli: adimda en fazla v_max * dt */
        dx = abs(r->pos.x_mm - once.pos.x_mm);
        dy = abs(r->pos.y_mm - once.pos.y_mm);
        TEST_ASSERT_TRUE((uint32_t)(dx + dy) <= ((((uint32_t)t.v_yatay * DT) / 1000U) * 2U) + 2U);
        TEST_ASSERT_TRUE((uint32_t)abs(r->pos.z_mm - once.pos.z_mm) <= (((uint32_t)t.v_dikey * DT) / 1000U) + 1U);

        o.yatay_yol_mm += (uint32_t)(dx + dy);
        if (r->pos.z_mm > o.z_en_cok)
        {
            o.z_en_cok = r->pos.z_mm;
        }
        o.durum_goruldu |= 1UL << r->state;
    }
    return o;
}

#define GORULDU(o, d)   (((o).durum_goruldu & (1UL << (d))) != 0U)

static void test_gezgin_devriye(void)
{
    robot_t r = robot_kur(HNG_ROBOT_GEZGIN, 0U, 2U, 3U);
    davranis_t d;
    ozet_t o;

    davranis_baslat(&d, &r, 12345U);
    o = surdur(&d, &r, ON_DAKIKA, 1U);
    TEST_ASSERT_TRUE(o.yatay_yol_mm > 100000U);     /* 10 dakikada 100 m'den fazla */
    TEST_ASSERT_EQUAL_INT32(0, o.z_en_cok);
    TEST_ASSERT_TRUE(GORULDU(o, HNG_RDURUM_MOVING));
    TEST_ASSERT_TRUE(GORULDU(o, HNG_RDURUM_IDLE));
}

static void test_catalli_tipler_raf_seviyesine_kalkar(void)
{
    static const uint8_t tipler[] = { HNG_ROBOT_TASIYICI, HNG_ROBOT_AGIR, HNG_ROBOT_HAZMAT };
    size_t i;

    for (i = 0U; i < sizeof(tipler); i++)
    {
        robot_t r = robot_kur(tipler[i], 1U, 0U, 0U);
        davranis_t d;
        ozet_t o;

        davranis_baslat(&d, &r, 777U + (uint32_t)i);
        o = surdur(&d, &r, ON_DAKIKA, 1U);
        TEST_ASSERT_TRUE(o.yatay_yol_mm > 20000U);
        TEST_ASSERT_TRUE(o.z_en_cok >= 1500);
        TEST_ASSERT_TRUE(GORULDU(o, HNG_RDURUM_WORKING));
    }
}

static void test_drone_ucus_yuksekligine_cikar(void)
{
    robot_t r = robot_kur(HNG_ROBOT_SAYIM, 2U, 5U, 5U);
    davranis_t d;
    ozet_t o;

    davranis_baslat(&d, &r, 99U);
    o = surdur(&d, &r, ON_DAKIKA, 1U);
    TEST_ASSERT_EQUAL_INT32(6000, o.z_en_cok);
    TEST_ASSERT_TRUE(o.yatay_yol_mm > 100000U);
    TEST_ASSERT_TRUE(GORULDU(o, HNG_RDURUM_WORKING));       /* sayim */
}

static void test_move_olmayan_yatayda_gitmez(void)
{
    robot_t r = robot_kur(HNG_ROBOT_YUKLEYICI, 0U, 0U, 3U);
    robot_t k = robot_kur(HNG_ROBOT_KONTROL, 1U, 3U, 3U);
    pos_t const r0 = r.pos;
    pos_t const k0 = k.pos;
    davranis_t d;
    davranis_t dk;
    ozet_t o;

    davranis_baslat(&d, &r, 5U);
    o = surdur(&d, &r, ON_DAKIKA, 1U);
    TEST_ASSERT_EQUAL_UINT32(0U, o.yatay_yol_mm);
    TEST_ASSERT_EQUAL_INT32(r0.x_mm, r.pos.x_mm);
    TEST_ASSERT_EQUAL_INT32(r0.y_mm, r.pos.y_mm);
    TEST_ASSERT_EQUAL_INT32(1500, o.z_en_cok);              /* asansor calisir */

    davranis_baslat(&dk, &k, 6U);
    o = surdur(&dk, &k, ON_DAKIKA, 1U);
    TEST_ASSERT_EQUAL_UINT32(0U, o.yatay_yol_mm);
    TEST_ASSERT_EQUAL_INT32(k0.x_mm, k.pos.x_mm);
    TEST_ASSERT_EQUAL_INT32(0, o.z_en_cok);
    TEST_ASSERT_TRUE(GORULDU(o, HNG_RDURUM_WORKING));       /* denetim */

    /* MOVE override ile kaldirilmis GEZGIN de gitmez */
    {
        robot_t g = robot_kur(HNG_ROBOT_GEZGIN, 2U, 1U, 1U);
        davranis_t dg;

        g.caps_override = (uint16_t)~HNG_CAP_MOVE;
        davranis_baslat(&dg, &g, 7U);
        o = surdur(&dg, &g, 2000U, 1U);
        TEST_ASSERT_EQUAL_UINT32(0U, o.yatay_yol_mm);
    }
}

static void test_estop_ayni_adimda_durdurur(void)
{
    robot_t r = robot_kur(HNG_ROBOT_SAYIM, 0U, 0U, 0U);
    davranis_t d;
    uint32_t i;
    uint32_t hareketli = 0U;
    pos_t donmus;

    davranis_baslat(&d, &r, 4242U);
    /* hareket halindeyken yakala */
    for (i = 0U; (i < 4000U) && (hareketli == 0U); i++)
    {
        davranis_adim(&d, &r, r.caps, 1U, DT);
        if ((r.vx != 0) || (r.vy != 0) || (r.vz != 0))
        {
            hareketli = 1U;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1U, hareketli);
    for (i = 0U; i < 10U; i++)
    {
        davranis_adim(&d, &r, r.caps, 1U, DT);
    }

    davranis_adim(&d, &r, r.caps, 0U, DT);
    donmus = r.pos;
    TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_STOPPED, r.state);
    TEST_ASSERT_EQUAL_INT16(0, r.vx);
    TEST_ASSERT_EQUAL_INT16(0, r.vy);
    TEST_ASSERT_EQUAL_INT16(0, r.vz);
    for (i = 0U; i < 100U; i++)
    {
        davranis_adim(&d, &r, r.caps, 0U, DT);
        TEST_ASSERT_EQUAL_INT32(donmus.x_mm, r.pos.x_mm);
        TEST_ASSERT_EQUAL_INT32(donmus.y_mm, r.pos.y_mm);
        TEST_ASSERT_EQUAL_INT32(donmus.z_mm, r.pos.z_mm);
        TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_STOPPED, r.state);
    }

    /* izin donunce (F7: guvenli E-STOP kaldirma) sifir hizdan devam */
    davranis_adim(&d, &r, r.caps, 1U, DT);
    TEST_ASSERT_TRUE(r.state != HNG_RDURUM_STOPPED);
    (void)surdur(&d, &r, 2000U, 1U);
}

static void test_arizali_robot_hareket_etmez(void)
{
    robot_t r = robot_kur(HNG_ROBOT_GEZGIN, 0U, 0U, 0U);
    pos_t const p0 = r.pos;
    davranis_t d;
    uint32_t i;

    davranis_baslat(&d, &r, 1U);
    r.state = HNG_RDURUM_FAULT;
    for (i = 0U; i < 2000U; i++)
    {
        davranis_adim(&d, &r, r.caps, 1U, DT);
    }
    TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_FAULT, r.state);
    TEST_ASSERT_EQUAL_INT32(p0.x_mm, r.pos.x_mm);
    TEST_ASSERT_EQUAL_INT32(p0.y_mm, r.pos.y_mm);
}

static void test_batarya_yolla_azalir_dusukte_durur(void)
{
    robot_t r = robot_kur(HNG_ROBOT_GEZGIN, 0U, 0U, 0U);
    davranis_t d;
    ozet_t o;
    uint32_t beklenen;

    davranis_baslat(&d, &r, 31U);
    o = surdur(&d, &r, ON_DAKIKA, 1U);
    beklenen = o.yatay_yol_mm / DV_MESAFE_BASINA_YUZDE;
    TEST_ASSERT_TRUE(abs((int)(100U - r.battery_pct) - (int)beklenen) <= 1);

    /* %20'nin altina inince yeni devriye baslamaz */
    r.battery_pct = DV_DUSUK_BATARYA - 1U;
    (void)surdur(&d, &r, 1200U, 1U);                        /* elindeki is biter */
    {
        pos_t const p = r.pos;

        o = surdur(&d, &r, ON_DAKIKA, 1U);
        TEST_ASSERT_EQUAL_UINT32(0U, o.yatay_yol_mm);
        TEST_ASSERT_EQUAL_INT32(p.x_mm, r.pos.x_mm);
        TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_IDLE, r.state);
    }
}

static void test_ayni_tohum_ayni_hareket(void)
{
    robot_t a = robot_kur(HNG_ROBOT_TASIYICI, 1U, 2U, 2U);
    robot_t b = a;
    davranis_t da;
    davranis_t db;
    uint32_t i;

    davranis_baslat(&da, &a, 2024U);
    davranis_baslat(&db, &b, 2024U);
    for (i = 0U; i < 6000U; i++)
    {
        davranis_adim(&da, &a, a.caps, 1U, DT);
        davranis_adim(&db, &b, b.caps, 1U, DT);
    }
    TEST_ASSERT_EQUAL_MEMORY(&a, &b, sizeof(a));

    /* farkli tohum farkli yol */
    davranis_baslat(&db, &b, 2025U);
    for (i = 0U; i < 6000U; i++)
    {
        davranis_adim(&db, &b, b.caps, 1U, DT);
    }
    TEST_ASSERT_TRUE((a.pos.x_mm != b.pos.x_mm) || (a.pos.y_mm != b.pos.y_mm));
}

static void test_butun_filo_sinirlar_icinde(void)
{
    robot_t robotlar[HNG_AZAMI_ROBOT];
    davranis_t d[HNG_AZAMI_ROBOT];
    uint32_t tohum;

    for (tohum = 1U; tohum <= 5U; tohum++)
    {
        uint8_t const adet = filo_uret(tohum * 7919U, robotlar);
        uint8_t k;

        for (k = 0U; k < adet; k++)
        {
            davranis_baslat(&d[k], &robotlar[k], tohum);
            (void)surdur(&d[k], &robotlar[k], 3000U, 1U);
        }
    }
}

static void test_parametreler(void)
{
    robot_t r = robot_kur(HNG_ROBOT_GEZGIN, 0U, 0U, 0U);
    davranis_t d;

    TEST_ASSERT_EQUAL_UINT16(2000U, davranis_tip(HNG_ROBOT_GEZGIN).v_yatay);
    TEST_ASSERT_EQUAL_UINT16(800U, davranis_tip(HNG_ROBOT_AGIR).v_yatay);
    TEST_ASSERT_EQUAL_INT32(6000, davranis_tip(HNG_ROBOT_SAYIM).z_azami);
    TEST_ASSERT_EQUAL_INT32(1500, davranis_tip(HNG_ROBOT_YUKLEYICI).z_azami);
    TEST_ASSERT_EQUAL_UINT16(0U, davranis_tip(HNG_ROBOT_TIP_SAYISI).v_yatay);

    davranis_baslat(NULL, &r, 1U);
    davranis_baslat(&d, NULL, 1U);
    davranis_adim(NULL, &r, 0U, 1U, DT);
    davranis_adim(&d, NULL, 0U, 1U, DT);
    davranis_baslat(&d, &r, 0U);        /* tohum 0 ve id karisimi 0 olmasin */
    TEST_ASSERT_TRUE(d.rng != 0U);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_gezgin_devriye);
    RUN_TEST(test_catalli_tipler_raf_seviyesine_kalkar);
    RUN_TEST(test_drone_ucus_yuksekligine_cikar);
    RUN_TEST(test_move_olmayan_yatayda_gitmez);
    RUN_TEST(test_estop_ayni_adimda_durdurur);
    RUN_TEST(test_arizali_robot_hareket_etmez);
    RUN_TEST(test_batarya_yolla_azalir_dusukte_durur);
    RUN_TEST(test_ayni_tohum_ayni_hareket);
    RUN_TEST(test_butun_filo_sinirlar_icinde);
    RUN_TEST(test_parametreler);
    return UNITY_END();
}
