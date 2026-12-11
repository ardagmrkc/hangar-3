/* reset_nedeni.c testleri: LAST_RESET_CAUSE kodlamasi. Bayrak kumeleri
 * RM0433'teki tipik reset senaryolaridir. */
#include "unity.h"
#include "reset_nedeni.h"
#include "hangar_types.h"

void setUp(void) {}
void tearDown(void) {}

#define CPURSTF (1UL << 17)
#define D1RSTF  (1UL << 19)
#define D2RSTF  (1UL << 20)

static void test_guc_acilisi(void)
{
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_POR, reset_nedeni_coz(RSR_PORRSTF | RSR_BORRSTF | RSR_PINRSTF |
                                                             CPURSTF | D1RSTF | D2RSTF));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_POR, reset_nedeni_coz(RSR_BORRSTF | RSR_PINRSTF));
}

static void test_reset_dugmesi(void)
{
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_PIN, reset_nedeni_coz(RSR_PINRSTF | CPURSTF));
}

static void test_yazilim_reseti(void)
{
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_SW, reset_nedeni_coz(RSR_SFTRSTF | RSR_PINRSTF | CPURSTF));
}

static void test_watchdog_en_oncelikli(void)
{
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_IWDG, reset_nedeni_coz(RSR_IWDG1RSTF | RSR_PINRSTF | CPURSTF));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_IWDG, reset_nedeni_coz(RSR_WWDG1RSTF | RSR_PINRSTF));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_IWDG, reset_nedeni_coz(RSR_IWDG1RSTF | RSR_SFTRSTF | RSR_PORRSTF));
}

static void test_bayrak_yoksa_por(void)
{
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_POR, reset_nedeni_coz(0U));
    TEST_ASSERT_EQUAL_UINT16(HNG_RESET_POR, reset_nedeni_coz(CPURSTF));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_guc_acilisi);
    RUN_TEST(test_reset_dugmesi);
    RUN_TEST(test_yazilim_reseti);
    RUN_TEST(test_watchdog_en_oncelikli);
    RUN_TEST(test_bayrak_yoksa_por);
    return UNITY_END();
}
