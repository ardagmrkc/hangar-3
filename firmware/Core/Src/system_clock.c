#include "system_clock.h"
#include "stm32h7xx.h"

/* NUCLEO-H753ZI (MB1364): HSE, ST-LINK'in MCO cikisindan gelen 8 MHz saattir
 * (kart uzerinde kristal degil, hazir saat sinyali) -> HSE "bypass" modunda.
 *
 * PLL1 (HSE ile):
 *   ref    = HSE / M  = 8 MHz / 1     =   8 MHz  (PLL1RGE: 8..16 MHz araligi)
 *   VCO    = ref * N  = 8 MHz * 120   = 960 MHz  (genis VCO: 192..960 MHz)
 *   pll1_p = VCO / P  = 960 MHz / 2   = 480 MHz  -> SYSCLK
 *   pll1_q = VCO / Q  = 960 MHz / 4   = 240 MHz  (SPI/SDMMC vb. icin hazir)
 *   pll1_r = VCO / R  = 960 MHz / 2   = 480 MHz
 *
 * HSI yedegi: 64 MHz / 4 = 16 MHz, 16 MHz * 60 = 960 MHz -> ayni cikislar.
 */
#define PLL1_HSE_M          1U
#define PLL1_HSE_N          120U
#define PLL1_HSI_M          4U
#define PLL1_HSI_N          60U
#define PLL1_P              2U
#define PLL1_Q              4U
#define PLL1_R              2U
#define PLL1_RGE_8_16MHZ    3U      /* PLL1 giris (ref) frekans araligi: 8..16 MHz */

/* RM0433 FLASH bekleme tablosu, VOS0, HCLK 225..240 MHz:
 * LATENCY = 4 WS, WRHIGHFREQ = 2. */
#define FLASH_GECIKME_WS    4U
#define FLASH_WRHIGHFREQ    2U

/* VOS alani kodlamasi: 11b = VOS1 (VOS0'a VOS1 + ODEN ile gecilir). */
#define PWR_VOS1            3U

/* HSERDY icin bekleme sayaci. Bypass modunda HSE hemen hazir olur; bu sure
 * yalnizca ST-LINK MCO'su yoksa HSI yedegine gecmek icindir (~birkac ms). */
#define HSE_ZAMAN_ASIMI     200000UL

saat_kaynagi_t system_clock_config(void)
{
    saat_kaynagi_t kaynak = SAAT_KAYNAGI_HSE;
    uint32_t pll_m = PLL1_HSE_M;
    uint32_t pll_n = PLL1_HSE_N;
    uint32_t sayac = 0U;

    /* 1) Besleme: STM32H753'te SMPS yok, cekirdek dahili LDO'dan beslenir.
     *    PWR_CR3 her power-on sonrasi yalnizca BIR KEZ yazilabilir (SCUEN=0
     *    olunca kilitlenir); debugger reset'inde tekrar yazmak zararsizdir. */
    PWR->CR3 = (PWR->CR3 & ~(PWR_CR3_SCUEN | PWR_CR3_LDOEN | PWR_CR3_BYPASS)) |
               PWR_CR3_LDOEN;
    while ((PWR->CSR1 & PWR_CSR1_ACTVOSRDY) == 0U)
    {
        /* bekle */
    }

    /* 2) Gerilim olcekleme: 480 MHz yalnizca VOS0'da mumkundur.
     *    VOS0 = VOS1 + SYSCFG "overdrive" (ODEN). ODEN yalnizca rev V
     *    silikonda vardir (guncel NUCLEO-H753ZI kartlari rev V'dir). */
    PWR->D3CR = (PWR->D3CR & ~PWR_D3CR_VOS) | (PWR_VOS1 << PWR_D3CR_VOS_Pos);
    while ((PWR->D3CR & PWR_D3CR_VOSRDY) == 0U)
    {
        /* bekle */
    }

    RCC->APB4ENR |= RCC_APB4ENR_SYSCFGEN;
    (void)RCC->APB4ENR;                         /* saat etkinlesme gecikmesi */
    SYSCFG->PWRCR |= SYSCFG_PWRCR_ODEN;         /* VOS1 + ODEN = VOS0 */
    (void)SYSCFG->PWRCR;
    while ((PWR->D3CR & PWR_D3CR_VOSRDY) == 0U)
    {
        /* bekle */
    }

    /* 3) HSE'yi bypass modunda ac (HSEBYP, HSEON'dan once ayarlanmali). */
    RCC->CR |= RCC_CR_HSEBYP;
    RCC->CR |= RCC_CR_HSEON;
    while (((RCC->CR & RCC_CR_HSERDY) == 0U) && (sayac < HSE_ZAMAN_ASIMI))
    {
        sayac++;
    }

    if ((RCC->CR & RCC_CR_HSERDY) == 0U)
    {
        /* ST-LINK MCO saati gelmiyor (kopru ayari degismis, harici besleme vb.):
         * HSE'yi kapat, PLL1'i HSI 64 MHz ile besle. */
        RCC->CR &= ~RCC_CR_HSEON;
        RCC->CR &= ~RCC_CR_HSEBYP;
        kaynak = SAAT_KAYNAGI_HSI;
        pll_m = PLL1_HSI_M;
        pll_n = PLL1_HSI_N;
    }

    /* 4) PLL1 yapilandirmasi (PLL kapaliyken yazilmali; reset sonrasi kapali). */
    RCC->PLLCKSELR = (RCC->PLLCKSELR & ~(RCC_PLLCKSELR_PLLSRC | RCC_PLLCKSELR_DIVM1)) |
                     ((kaynak == SAAT_KAYNAGI_HSE) ? RCC_PLLCKSELR_PLLSRC_HSE
                                                   : RCC_PLLCKSELR_PLLSRC_HSI) |
                     (pll_m << RCC_PLLCKSELR_DIVM1_Pos);

    /* PLL1VCOSEL = 0 -> genis VCO araligi; FRACEN = 0 -> tam sayi mod. */
    RCC->PLLCFGR = (RCC->PLLCFGR & ~(RCC_PLLCFGR_PLL1RGE | RCC_PLLCFGR_PLL1VCOSEL |
                                     RCC_PLLCFGR_PLL1FRACEN)) |
                   (PLL1_RGE_8_16MHZ << RCC_PLLCFGR_PLL1RGE_Pos) |
                   RCC_PLLCFGR_DIVP1EN | RCC_PLLCFGR_DIVQ1EN | RCC_PLLCFGR_DIVR1EN;

    RCC->PLL1DIVR = ((pll_n  - 1U) << RCC_PLL1DIVR_N1_Pos) |
                    ((PLL1_P - 1U) << RCC_PLL1DIVR_P1_Pos) |
                    ((PLL1_Q - 1U) << RCC_PLL1DIVR_Q1_Pos) |
                    ((PLL1_R - 1U) << RCC_PLL1DIVR_R1_Pos);
    RCC->PLL1FRACR = 0U;

    RCC->CR |= RCC_CR_PLL1ON;
    while ((RCC->CR & RCC_CR_PLL1RDY) == 0U)
    {
        /* bekle */
    }

    /* 5) Flash bekleme durumu: frekans ARTIRILMADAN ONCE ayarlanmali. */
    FLASH->ACR = (FLASH_GECIKME_WS << FLASH_ACR_LATENCY_Pos) |
                 (FLASH_WRHIGHFREQ << FLASH_ACR_WRHIGHFREQ_Pos);
    while ((FLASH->ACR & FLASH_ACR_LATENCY) != (FLASH_GECIKME_WS << FLASH_ACR_LATENCY_Pos))
    {
        /* bekle */
    }

    /* 6) Veri yolu bolucileri:
     *    D1CPRE = /1 -> CPU 480 MHz
     *    HPRE   = /2 -> AXI/AHB 240 MHz (maks. 240 MHz)
     *    D1PPRE, D2PPRE1, D2PPRE2, D3PPRE = /2 -> APB3/1/2/4 = 120 MHz (maks. 120 MHz)
     *    RCC_CFGR.TIMPRE = 0 (SystemInit sifirlar) -> zamanlayici saati 2 x PCLK = 240 MHz */
    RCC->D1CFGR = RCC_D1CFGR_D1CPRE_DIV1 | RCC_D1CFGR_HPRE_DIV2 | RCC_D1CFGR_D1PPRE_DIV2;
    RCC->D2CFGR = RCC_D2CFGR_D2PPRE1_DIV2 | RCC_D2CFGR_D2PPRE2_DIV2;
    RCC->D3CFGR = RCC_D3CFGR_D3PPRE_DIV2;

    /* 7) Sistem saatini PLL1'e gecir. */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL1;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL1)
    {
        /* bekle */
    }

    /* CMSIS SystemCoreClock degiskenini guncelle (480000000 olmali).
     * HSE_VALUE=8000000 proje ayarlarinda tanimli. */
    SystemCoreClockUpdate();

    return kaynak;
}

void system_clock_mco2_enable(void)
{
    /* MCO2 kaynagi = SYSCLK (MCO2[2:0] = 000), bolen = 15 -> 480 / 15 = 32 MHz.
     * Bolen, pin AF'e alinmadan once ayarlanir. */
    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_MCO2 | RCC_CFGR_MCO2PRE)) |
                (0U << RCC_CFGR_MCO2_Pos) | (15U << RCC_CFGR_MCO2PRE_Pos);

    RCC->AHB4ENR |= RCC_AHB4ENR_GPIOCEN;
    (void)RCC->AHB4ENR;

    /* PC9 -> AF0 (MCO2), cok yuksek hiz. */
    GPIOC->OSPEEDR |= (3U << (9U * 2U));
    GPIOC->AFR[1]   = (GPIOC->AFR[1] & ~(0xFU << ((9U - 8U) * 4U)));
    GPIOC->MODER    = (GPIOC->MODER & ~(3U << (9U * 2U))) | (2U << (9U * 2U));
}
