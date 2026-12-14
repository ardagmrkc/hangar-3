/* modlar.c testleri: caps_valid, mod x robot tipi matrisi (dokuman "Modlar"),
 * SysEvents mod bitleri, Safety durum makinesi (E-STOP, MODE_SET,
 * CAPS_OVERRIDE NACK). */
#include "unity.h"
#include "modlar.h"
#include "fleet_gen.h"
#include "hangar_types.h"

#include <string.h>

#define M   HNG_CAP_MOVE
#define S   HNG_CAP_SCAN
#define D   HNG_CAP_DETECT
#define C   HNG_CAP_CARRY
#define H   HNG_CAP_HEAVY
#define Z   HNG_CAP_HAZMAT
#define N   HNG_CAP_COUNT
#define I   HNG_CAP_INSPECT
#define L   HNG_CAP_LOAD
#define V   HNG_CAP_SERVIS

void setUp(void) {}
void tearDown(void) {}

static void test_caps_valid(void)
{
    TEST_ASSERT_TRUE(caps_valid(0U));
    TEST_ASSERT_TRUE(caps_valid(HNG_CAP_HEPSI));
    TEST_ASSERT_TRUE(caps_valid(M | C));
    TEST_ASSERT_TRUE(caps_valid(M | C | H | Z));
    TEST_ASSERT_TRUE(caps_valid(S | D | N | I | L));
    TEST_ASSERT_FALSE(caps_valid(C));               /* CARRY -> MOVE gerekir */
    TEST_ASSERT_FALSE(caps_valid(C | H));
    TEST_ASSERT_FALSE(caps_valid(M | H));           /* HEAVY -> CARRY gerekir */
    TEST_ASSERT_FALSE(caps_valid(M | Z));           /* HAZMAT -> CARRY gerekir */
    TEST_ASSERT_FALSE(caps_valid((uint16_t)(HNG_CAP_HEPSI & ~M)));
    TEST_ASSERT_FALSE(caps_valid((uint16_t)(HNG_CAP_HEPSI & ~C)));
}

/* Beklenen efektif yetenekler, tip x mod; elle yazildi (formulden degil).
 * YUKLEYICI dokumandaki gibi MOVE'suz (fleet_gen.c notu). */
static const uint16_t beklenen[HNG_ROBOT_TIP_SAYISI][MOD_SAYISI] =
{
    /*              NORMAL            YANGIN     SIZINTI           BAKIM */
    /* GEZGIN    */ { M | S | D,         M | S | D, 0U,               0U },
    /* TASIYICI  */ { M | S | C,         M | S,     0U,               0U },
    /* AGIR      */ { M | C | H,         M,         0U,               0U },
    /* HAZMAT    */ { M | S | C | Z | D, M | S | D, M | S | C | Z | D, 0U },
    /* SAYIM     */ { M | S | N,         M | S,     0U,               0U },
    /* KONTROL   */ { S | I,             S,         0U,               0U },
    /* YUKLEYICI */ { C | L,             0U,        0U,               0U },
    /* SERVIS    */ { M | V,             M,         0U,               0U },     /* F6 */
};

static void test_mod_matrisi(void)
{
    uint8_t tip;
    uint8_t mod;

    for (tip = 0U; tip < HNG_ROBOT_TIP_SAYISI; tip++)
    {
        for (mod = 0U; mod < MOD_SAYISI; mod++)
        {
            robot_t r;
            uint8_t modlar[HNG_DEPO_SAYISI] = { HNG_MOD_NORMAL, HNG_MOD_NORMAL, HNG_MOD_NORMAL };

            (void)memset(&r, 0, sizeof(r));
            r.type = tip;
            r.depot = 1U;
            r.caps = filo_tip_yetenekleri(tip);
            r.caps_override = HNG_CAP_HEPSI;
            modlar[1] = mod;
            TEST_ASSERT_EQUAL_HEX16_MESSAGE(beklenen[tip][mod], etkin_yetenek_hesapla(&r, modlar),
                                            "tip x mod");

            /* Baska deponun modu etkilemez */
            modlar[1] = HNG_MOD_NORMAL;
            modlar[0] = mod;
            modlar[2] = mod;
            TEST_ASSERT_EQUAL_HEX16(beklenen[tip][HNG_MOD_NORMAL], etkin_yetenek_hesapla(&r, modlar));
        }
    }
}

static void test_override_ve_sinirlar(void)
{
    robot_t r;
    uint8_t const normal[HNG_DEPO_SAYISI] = { 0U, 0U, 0U };
    uint8_t const gecersiz[HNG_DEPO_SAYISI] = { 9U, 9U, 9U };

    (void)memset(&r, 0, sizeof(r));
    r.caps = filo_tip_yetenekleri(HNG_ROBOT_HAZMAT);
    r.caps_override = (uint16_t)(HNG_CAP_HEPSI & ~Z);
    TEST_ASSERT_EQUAL_HEX16(M | S | C | D, etkin_yetenek_hesapla(&r, normal));
    TEST_ASSERT_EQUAL_HEX16(0U, etkin_yetenek_hesapla(&r, gecersiz));
    TEST_ASSERT_EQUAL_HEX16(0U, mod_maskesi(4U, HNG_CAP_HEPSI));
    r.depot = HNG_DEPO_SAYISI;
    TEST_ASSERT_EQUAL_HEX16(0U, etkin_yetenek_hesapla(&r, normal));
    TEST_ASSERT_EQUAL_HEX16(0U, etkin_yetenek_hesapla(NULL, normal));
}

static void test_mod_bitleri(void)
{
    uint8_t const modlar[HNG_DEPO_SAYISI] = { HNG_MOD_YANGIN, HNG_MOD_NORMAL, HNG_MOD_BAKIM };
    uint8_t geri[HNG_DEPO_SAYISI];
    uint32_t const b = mod_bitleri(modlar);

    /* depo d, mod m -> bit 1 + 3d + (m - 1) */
    TEST_ASSERT_EQUAL_HEX32((1UL << 1) | (1UL << 9), b);
    TEST_ASSERT_EQUAL_HEX32(0U, b & ~MOD_BIT_MASKE);
    mod_bitlerinden(b | 1UL | (1UL << 20), geri);       /* ESTOP ve diger bitler yok sayilir */
    TEST_ASSERT_EQUAL_UINT8_ARRAY(modlar, geri, HNG_DEPO_SAYISI);

    mod_bitlerinden((1UL << 4) | (1UL << 5), geri);     /* depo 1'de iki bit: en kisitlayici */
    TEST_ASSERT_EQUAL_UINT8(HNG_MOD_SIZINTI, geri[1]);
}

static void test_safety_estop(void)
{
    safety_durum_t d;
    safety_msg_t m = { SAFETY_ESTOP, ESTOP_SRC_BUTON, 0U };

    safety_durum_baslat(&d);
    TEST_ASSERT_EQUAL_HEX16(HNG_CAP_HEPSI, d.caps_override[15]);
    TEST_ASSERT_EQUAL_UINT8(SAFETY_TAMAM, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_UINT8(1U, d.estop);
    TEST_ASSERT_EQUAL_UINT8(ESTOP_SRC_BUTON, d.estop_kaynak);
    m.a = ESTOP_SRC_MODBUS;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_DEGISMEDI, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_UINT8(ESTOP_SRC_BUTON, d.estop_kaynak);   /* ilk kaynak kalir */
    TEST_ASSERT_EQUAL_UINT32(1U, d.estop_sayisi);

    m.tur = SAFETY_ESTOP_KALDIR;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_TAMAM, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_UINT8(0U, d.estop);
    TEST_ASSERT_EQUAL_UINT8(SAFETY_DEGISMEDI, safety_isle(&d, &m));
}

static void test_safety_mod_ve_caps(void)
{
    safety_durum_t d;
    safety_msg_t m = { SAFETY_MOD, 2U, HNG_MOD_YANGIN };

    safety_durum_baslat(&d);
    TEST_ASSERT_EQUAL_UINT8(SAFETY_TAMAM, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_UINT8(HNG_MOD_YANGIN, d.depo_modu[2]);
    TEST_ASSERT_EQUAL_UINT8(SAFETY_DEGISMEDI, safety_isle(&d, &m));
    m.a = 3U;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_RED, safety_isle(&d, &m));   /* depo yok */
    m.a = 0U;
    m.b = 4U;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_RED, safety_isle(&d, &m));   /* mod yok */

    m.tur = SAFETY_CAPS;
    m.a = 3U;
    m.b = M | C;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_TAMAM, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_HEX16(M | C, d.caps_override[3]);
    m.b = C | H;                                                /* gecersiz: NACK */
    TEST_ASSERT_EQUAL_UINT8(SAFETY_RED, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_HEX16(M | C, d.caps_override[3]);         /* degismedi */
    TEST_ASSERT_EQUAL_UINT32(1U, d.caps_red);
    m.a = 16U;
    m.b = M;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_RED, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_UINT32(2U, d.caps_red);

    m.tur = 99U;
    TEST_ASSERT_EQUAL_UINT8(SAFETY_RED, safety_isle(&d, &m));
    TEST_ASSERT_EQUAL_UINT8(SAFETY_RED, safety_isle(NULL, &m));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_caps_valid);
    RUN_TEST(test_mod_matrisi);
    RUN_TEST(test_override_ve_sinirlar);
    RUN_TEST(test_mod_bitleri);
    RUN_TEST(test_safety_estop);
    RUN_TEST(test_safety_mod_ve_caps);
    return UNITY_END();
}
