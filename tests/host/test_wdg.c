/* wdg.c testleri: check-in slotlari, takilma tespiti ve <= 500 ms butcesi,
 * slot adlari, boot dongusu sayaci. */
#include "unity.h"
#include "wdg.h"
#include "hangar_types.h"

#include <string.h>

#define TUR_MS              100U    /* WdgMgr */
#define IWDG_EN_UZUN_MS     286U    /* reload 250, LSI 28 kHz */

void setUp(void)
{
    wdg_baslat();
}

void tearDown(void) {}

static void test_zaman_asimlari(void)
{
    TEST_ASSERT_EQUAL_UINT16(150U, g_wdg[WDG_SAFETY].timeout_ms);
    TEST_ASSERT_EQUAL_UINT16(300U, g_wdg[WDG_TMRSVC].timeout_ms);
    TEST_ASSERT_EQUAL_UINT16(3000U, g_wdg[WDG_MODBUS].timeout_ms);
    TEST_ASSERT_EQUAL_UINT16(150U, g_wdg[WDG_DISPATCHER].timeout_ms);
    TEST_ASSERT_EQUAL_UINT16(150U, g_wdg[WDG_ROBOT0].timeout_ms);
    TEST_ASSERT_EQUAL_UINT16(150U, g_wdg[WDG_ROBOT0 + 15].timeout_ms);
    TEST_ASSERT_EQUAL_UINT16(150U, g_wdg[WDG_PLANLAYICI].timeout_ms);
    TEST_ASSERT_EQUAL_UINT32(25U, (uint32_t)WDG_SLOT);
}

static void test_checkin_sifira_donmez(void)
{
    g_wdg[WDG_LOGGER].alive = 0xFFFFFFFFUL;
    wdg_checkin(WDG_LOGGER);
    TEST_ASSERT_EQUAL_UINT32(1U, g_wdg[WDG_LOGGER].alive);
    wdg_checkin((wdg_id_t)WDG_SLOT);        /* gecersiz: yok sayilir */
}

static void test_hic_gelmeyen_izlenmez(void)
{
    uint32_t t;

    /* SAFE modda robotlar hic baslamaz: takilma sayilmamali */
    for (t = 0U; t < 5000U; t += TUR_MS)
    {
        TEST_ASSERT_EQUAL_HEX32(0U, wdg_tara(t));
    }
}

static void test_duzenli_checkin_takilmaz(void)
{
    uint32_t t;

    for (t = 0U; t < 3000U; t += 50U)
    {
        wdg_checkin(WDG_ROBOT0);
        wdg_checkin(WDG_DISPATCHER);
        if ((t % TUR_MS) == 0U)
        {
            TEST_ASSERT_EQUAL_HEX32(0U, wdg_tara(t));
        }
    }
}

/* Robot c anindaki son check-in'den sonra takilir; WdgMgr her 100 ms tarar
 * ve takilan yoksa IWDG'yi besler. Reset = son besleme + IWDG suresi. */
static uint32_t takilma_reset_ms(uint32_t c)
{
    uint32_t son_besleme = 0U;
    uint32_t t;
    uint32_t sonuc = 0U;

    for (t = 0U; (t < 5000U) && (sonuc == 0U); t += 10U)
    {
        if ((t <= c) && ((t % 50U) == 0U))
        {
            wdg_checkin(WDG_ROBOT0);        /* 50 ms'lik robot dongusu */
        }
        if ((t % TUR_MS) == 0U)
        {
            uint32_t const takilan = wdg_tara(t);

            if (takilan == 0U)
            {
                son_besleme = t;
            }
            else
            {
                TEST_ASSERT_EQUAL_HEX32(1UL << WDG_ROBOT0, takilan);
                sonuc = son_besleme + IWDG_EN_UZUN_MS;
            }
        }
    }
    return sonuc - c;
}

/* Deadlock: Dispatcher c'de, Robot10 c + d'de (d <= 70 ms: 20 ms bekleme ve
 * robotun 50 ms'lik turu) son kez check-in yapar. WdgMgr ilk tespitte IWDG'yi
 * birakir; IWDG en erken son besleme + 222 ms'de resetler, araya bir tarama
 * daha girer. Iki gorev de resetten onceki maskede olmali (kartta ilk
 * denemede yalnizca Dispatcher kaydedilmisti: maske ilk tespitte donuyordu). */
#define IWDG_EN_KISA_MS     222U    /* reload 250, LSI 36 kHz */

static uint32_t deadlock_maskesi(uint32_t c, uint32_t d)
{
    uint32_t son_besleme = 0U;
    uint32_t maske = 0U;
    uint32_t reset = 0xFFFFFFFFUL;
    uint32_t t;

    for (t = 0U; t < reset; t += 10U)
    {
        if ((t <= c) && ((t % 50U) == 0U))
        {
            wdg_checkin(WDG_DISPATCHER);
        }
        if ((t <= (c + d)) && ((t % 50U) == 0U))
        {
            wdg_checkin(WDG_ROBOT0);
        }
        if ((t % TUR_MS) == 0U)
        {
            uint32_t const takilan = wdg_tara(t);

            if ((takilan == 0U) && (maske == 0U))
            {
                son_besleme = t;
            }
            else if (maske == 0U)
            {
                maske = takilan;            /* ilk tespit: besleme biter */
                reset = son_besleme + IWDG_EN_KISA_MS;
            }
            else
            {
                maske |= takilan;           /* wdg_mgr.c: fault_iwdg_maske_ekle */
            }
        }
    }
    return maske;
}

static void test_deadlock_iki_gorev_de_maskede(void)
{
    uint32_t c;
    uint32_t d;

    for (c = 1000U; c < 1100U; c += 50U)
    {
        for (d = 0U; d <= 70U; d += 10U)
        {
            wdg_baslat();
            TEST_ASSERT_EQUAL_HEX32((1UL << WDG_DISPATCHER) | (1UL << WDG_ROBOT0), deadlock_maskesi(c, d));
        }
    }
}

static void test_takilma_500ms_icinde(void)
{
    uint32_t c;

    for (c = 1000U; c < 1100U; c += 50U)
    {
        wdg_baslat();
        TEST_ASSERT_LESS_OR_EQUAL_UINT32(500U, takilma_reset_ms(c));
    }
}

static void test_takilan_maske_durumu_degistirmez(void)
{
    wdg_checkin(WDG_DISPATCHER);
    (void)wdg_tara(0U);
    TEST_ASSERT_EQUAL_HEX32(0U, wdg_takilan_maske(150U));
    TEST_ASSERT_EQUAL_HEX32(1UL << WDG_DISPATCHER, wdg_takilan_maske(151U));
    TEST_ASSERT_EQUAL_UINT32(0U, g_wdg[WDG_DISPATCHER].last_change_ms);
    TEST_ASSERT_EQUAL_HEX32(1UL << WDG_DISPATCHER, wdg_tara(200U));
}

static void test_slot_adlari(void)
{
    TEST_ASSERT_EQUAL_STRING("Safety", wdg_slot_adi(WDG_SAFETY));
    TEST_ASSERT_EQUAL_STRING("Dispatcher", wdg_slot_adi(WDG_DISPATCHER));
    TEST_ASSERT_EQUAL_STRING("Monitor", wdg_slot_adi(WDG_MONITOR));
    TEST_ASSERT_EQUAL_STRING("Robot10", wdg_slot_adi(WDG_ROBOT0));
    TEST_ASSERT_EQUAL_STRING("Robot1F", wdg_slot_adi(WDG_ROBOT0 + 15));
    TEST_ASSERT_EQUAL_STRING("Planlayici", wdg_slot_adi(WDG_PLANLAYICI));
    TEST_ASSERT_EQUAL_STRING("?", wdg_slot_adi(WDG_SLOT));
    TEST_ASSERT_EQUAL_STRING("?", wdg_slot_adi(31U));
    /* deadlock: Dispatcher + Robot10 -> ilk ad Dispatcher */
    TEST_ASSERT_EQUAL_STRING("Dispatcher", wdg_ilk_ad((1UL << WDG_DISPATCHER) | (1UL << WDG_ROBOT0)));
    TEST_ASSERT_NULL(wdg_ilk_ad(0U));
}

static void test_boot_dongusu(void)
{
    acilis_kaydi_t a;

    (void)memset(&a, 0x5A, sizeof(a));      /* guc acilisi: rastgele RAM */
    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_POR));
    TEST_ASSERT_EQUAL_UINT32(0U, a.ardisik);
    TEST_ASSERT_EQUAL_UINT32(1U, a.acilis_sayisi);

    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_FAULT));
    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_SW));      /* sayac ayni */
    TEST_ASSERT_EQUAL_UINT32(1U, a.ardisik);
    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_IWDG));
    TEST_ASSERT_EQUAL_UINT32(1U, acilis_karar(&a, HNG_RESET_FAULT));   /* 3. ardisik -> SAFE */
    TEST_ASSERT_EQUAL_UINT32(3U, a.ardisik);
    TEST_ASSERT_EQUAL_UINT32(1U, acilis_karar(&a, HNG_RESET_SW));      /* hala SAFE */

    acilis_basarili(&a);                    /* 60 s basarili calisma */
    TEST_ASSERT_EQUAL_UINT32(0U, a.ardisik);
    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_FAULT));
    TEST_ASSERT_EQUAL_UINT32(1U, a.ardisik);

    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_PIN));     /* RESET dugmesi */
    TEST_ASSERT_EQUAL_UINT32(0U, a.ardisik);
    TEST_ASSERT_EQUAL_UINT32(8U, a.acilis_sayisi);

    a.ardisik = 5U;                         /* CRC bozuk: sifirdan */
    TEST_ASSERT_EQUAL_UINT32(0U, acilis_karar(&a, HNG_RESET_FAULT));
    TEST_ASSERT_EQUAL_UINT32(1U, a.ardisik);
    TEST_ASSERT_EQUAL_UINT32(1U, a.acilis_sayisi);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_zaman_asimlari);
    RUN_TEST(test_checkin_sifira_donmez);
    RUN_TEST(test_hic_gelmeyen_izlenmez);
    RUN_TEST(test_duzenli_checkin_takilmaz);
    RUN_TEST(test_takilma_500ms_icinde);
    RUN_TEST(test_deadlock_iki_gorev_de_maskede);
    RUN_TEST(test_takilan_maske_durumu_degistirmez);
    RUN_TEST(test_slot_adlari);
    RUN_TEST(test_boot_dongusu);
    return UNITY_END();
}
