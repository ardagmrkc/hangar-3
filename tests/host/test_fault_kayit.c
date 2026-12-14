/* fault_kayit.c testleri: CRC-32, muhur, gorev adi, Modbus 400-431 kodlamasi;
 * reset_nedeni_kesinlestir (fault reseti SW'den ayrilir). */
#include "unity.h"
#include "fault_kayit.h"
#include "reset_nedeni.h"
#include "hangar_types.h"

#include <string.h>

static fault_record_t f;

void setUp(void)
{
    (void)memset(&f, 0, sizeof(f));
}

void tearDown(void) {}

static void test_crc32_bilinen_deger(void)
{
    /* CRC-32/ISO-HDLC kontrol degeri */
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926UL, crc32_hesapla("123456789", 9U));
    TEST_ASSERT_EQUAL_HEX32(0x00000000UL, crc32_hesapla("", 0U));
    TEST_ASSERT_EQUAL_HEX32(0x00000000UL, crc32_hesapla(NULL, 4U));
}

static void test_muhur_ve_gecerlilik(void)
{
    f.type = FAULT_USAGE;
    f.pc = 0x08001234UL;
    TEST_ASSERT_EQUAL_UINT32(0U, fault_gecerli(&f));
    fault_muhurle(&f);
    TEST_ASSERT_EQUAL_HEX32(FAULT_MAGIC, f.magic);
    TEST_ASSERT_EQUAL_UINT32(1U, fault_gecerli(&f));

    f.pc ^= 1U;                         /* tek bit bozulma */
    TEST_ASSERT_EQUAL_UINT32(0U, fault_gecerli(&f));
    f.pc ^= 1U;
    TEST_ASSERT_EQUAL_UINT32(1U, fault_gecerli(&f));

    f.magic = 0U;                       /* acilista silinen kayit */
    TEST_ASSERT_EQUAL_UINT32(0U, fault_gecerli(&f));
    TEST_ASSERT_EQUAL_UINT32(0U, fault_gecerli(NULL));
}

static void test_gorev_adi(void)
{
    fault_gorev_adi_yaz(&f, "Dispatcher");
    TEST_ASSERT_EQUAL_STRING("Dispatcher", f.task);

    fault_gorev_adi_yaz(&f, "CokUzunBirGorevAdi_XYZ");    /* 15 karakter + NUL */
    TEST_ASSERT_EQUAL_UINT32(15U, (uint32_t)strlen(f.task));
    TEST_ASSERT_EQUAL_CHAR('\0', f.task[FAULT_GOREV_ADI - 1U]);

    fault_gorev_adi_yaz(&f, NULL);
    TEST_ASSERT_EQUAL_STRING("?", f.task);
}

static void test_regmap_kodlama(void)
{
    uint16_t r[FREG_BOYU];

    f.type = FAULT_ASSERT;
    f.boot_fail_count = 2U;
    f.pc = 0x0800ABCDUL;
    f.lr = 0x08001111UL;
    f.cfsr = 0x02000000UL;              /* DIVBYZERO */
    f.hfsr = 0x40000000UL;
    f.mmfar = 0x11223344UL;
    f.bfar = 0x55667788UL;
    f.wdg_maske = (1UL << 5) | (1UL << 8);
    f.tick = 123456UL;
    f.line = 321U;
    f.xpsr = 0x61000000UL;
    f.exc_return = 0xFFFFFFFDUL;
    fault_gorev_adi_yaz(&f, "Robot10");

    fault_regmap_kodla(&f, r);
    TEST_ASSERT_EQUAL_UINT16(FAULT_ASSERT, r[FREG_TIP]);
    TEST_ASSERT_EQUAL_UINT16(2U, r[FREG_ARDISIK]);
    TEST_ASSERT_EQUAL_HEX16(0x0800U, r[FREG_PC]);
    TEST_ASSERT_EQUAL_HEX16(0xABCDU, r[FREG_PC + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0x0800U, r[FREG_LR]);
    TEST_ASSERT_EQUAL_HEX16(0x0200U, r[FREG_CFSR]);
    TEST_ASSERT_EQUAL_HEX16(0x4000U, r[FREG_HFSR]);
    TEST_ASSERT_EQUAL_HEX16(0x3344U, r[FREG_MMFAR + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0x5566U, r[FREG_BFAR]);
    TEST_ASSERT_EQUAL_HEX16(0x0120U, r[FREG_WDG_MASKE + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0x0001U, r[FREG_TICK]);
    TEST_ASSERT_EQUAL_HEX16(0xE240U, r[FREG_TICK + 1U]);
    TEST_ASSERT_EQUAL_UINT16(321U, r[FREG_SATIR + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0x526FU, r[FREG_GOREV]);          /* 'R' 'o' */
    TEST_ASSERT_EQUAL_HEX16(0x7431U, r[FREG_GOREV + 2U]);     /* 't' '1' */
    TEST_ASSERT_EQUAL_HEX16(0x3000U, r[FREG_GOREV + 3U]);     /* '0' NUL */
    TEST_ASSERT_EQUAL_HEX16(0x0000U, r[FREG_GOREV + 4U]);
    TEST_ASSERT_EQUAL_HEX16(0x6100U, r[FREG_XPSR]);
    TEST_ASSERT_EQUAL_HEX16(0xFFFDU, r[FREG_EXC_RETURN + 1U]);
}

static void test_regmap_bos_ve_doyma(void)
{
    uint16_t r[FREG_BOYU];
    uint32_t i;

    (void)memset(r, 0xA5, sizeof(r));
    fault_regmap_kodla(NULL, r);
    for (i = 0U; i < FREG_BOYU; i++)
    {
        TEST_ASSERT_EQUAL_HEX16(0U, r[i]);
    }

    f.type = FAULT_HARD;
    f.boot_fail_count = 70000UL;
    (void)memset(f.task, 'A', sizeof(f.task));                 /* NUL yok */
    fault_regmap_kodla(&f, r);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, r[FREG_ARDISIK]);
    TEST_ASSERT_EQUAL_HEX16(0x4100U, r[FREG_GOREV + 7U]);     /* son karakter 0 */
}

static void test_fault_reseti_kesinlestirme(void)
{
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_FAULT, reset_nedeni_kesinlestir(HNG_RESET_SW, FAULT_MEM));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_FAULT, reset_nedeni_kesinlestir(HNG_RESET_SW, FAULT_ASSERT));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_SW, reset_nedeni_kesinlestir(HNG_RESET_SW, FAULT_YOK));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_SW, reset_nedeni_kesinlestir(HNG_RESET_SW, FAULT_IWDG));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_IWDG, reset_nedeni_kesinlestir(HNG_RESET_IWDG, FAULT_IWDG));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_POR, reset_nedeni_kesinlestir(HNG_RESET_POR, FAULT_HARD));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc32_bilinen_deger);
    RUN_TEST(test_muhur_ve_gecerlilik);
    RUN_TEST(test_gorev_adi);
    RUN_TEST(test_regmap_kodlama);
    RUN_TEST(test_regmap_bos_ve_doyma);
    RUN_TEST(test_fault_reseti_kesinlestirme);
    return UNITY_END();
}
