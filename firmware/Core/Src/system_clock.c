#include "system_clock.h"
#include "stm32h7xx.h"

/* NUCLEO-H753ZI (MB1364): HSE, ST-LINK'in (STLINK-V3E) MCO cikisindan gelen
 * hazir saat sinyalidir (kartta HSE kristali yok) -> HSE "bypass" modunda.
 *
 * ST-LINK'in fabrika ayari HSI/2 = 8 MHz'dir ve ST-LINK MCU'sunun ic RC
 * osilatorunden uretilir: bu kartta %0,84 hizli olculdu (~8,067 MHz; SYSCLK
 * ~484 MHz, 480 MHz sinirinin ustu). Bu yuzden ST-LINK MCO'su HSE/5 = 5 MHz'e
 * alinir: ST-LINK'in 25 MHz kristalinden, kristal dogrulugunda (ST-LINK
 * yazilimi V3J7M2 ve sonrasi; STM32CubeProgrammer -> Firmware upgrade ->
 * MCO Output; README "Saat").
 *
 * Acilista HSE frekansi olculur (hse_olc). Yalnizca 4,5..5,5 MHz ise HSE
 * kullanilir; baska bir deger (ST-LINK hala 8 MHz'de ya da 6,25 / 8,33 MHz
 * secilmis) bu PLL ayariyla islemciyi sinirin cok ustune (8 MHz -> 768 MHz)
 * cikaracagi icin HSI yedegine gecilir. g_saat_kaynagi ve g_hse_olculen_hz
 * Live Watch'ta hangisinin secildigini gosterir.
 *
 * PLL1 (HSE 5 MHz ile):
 *   ref    = HSE / M  = 5 MHz / 1     =   5 MHz  (PLL1RGE: 4..8 MHz araligi)
 *   VCO    = ref * N  = 5 MHz * 192   = 960 MHz  (genis VCO: 192..960 MHz)
 *   pll1_p = VCO / P  = 960 MHz / 2   = 480 MHz  -> SYSCLK
 *   pll1_q = VCO / Q  = 960 MHz / 4   = 240 MHz  (SPI/SDMMC vb. icin hazir)
 *   pll1_r = VCO / R  = 960 MHz / 2   = 480 MHz
 *
 * HSI yedegi: 64 MHz / 4 = 16 MHz (PLL1RGE: 8..16 MHz), 16 MHz * 60 = 960 MHz
 * -> ayni cikislar (HSI'nin kendi dogrulugunda).
 */
#define PLL1_HSE_M          1U
#define PLL1_HSE_N          192U
#define PLL1_HSI_M          4U
#define PLL1_HSI_N          60U
#define PLL1_P              2U
#define PLL1_Q              4U
#define PLL1_R              2U
#define PLL1_RGE_4_8MHZ     2U      /* PLL1 giris (ref) frekans araligi: 4..8 MHz  */
#define PLL1_RGE_8_16MHZ    3U      /* PLL1 giris (ref) frekans araligi: 8..16 MHz */

/* HSE olcumu (hse_olc). HSI'ya karsi olculur: HSI'nin ~%1'lik dogrulugu 5 MHz'i
 * 6,25 / 8 / 8,33 MHz'den ayirmaya fazlasiyla yeter. Bu bir emniyet
 * denetimidir; HSE'nin ppm duzeyindeki dogrulugunu olcmez. */
#define HSE_BEKLENEN_HZ     5000000UL
#define HSE_ALT_HZ          4500000UL
#define HSE_UST_HZ          5500000UL
#define HSE_OLCUM_DARBE     20000U      /* 5 MHz'de 4 ms                      */
#define HSI_HZ              64000000UL
#define OLCUM_ZAMAN_ASIMI   (HSI_HZ / 50U)  /* 20 ms (SysTick sayisi, HSI'da) */
#define SYSTICK_MASKE       0x00FFFFFFUL
#define LPTIM_MASKE         0x0000FFFFUL
#define CKPERSEL_HSE        2U          /* per_ck = hse_ck                    */
#define LPTIM1SEL_PER_CK    5U          /* LPTIM1 cekirdek saati = per_ck      */

/* SystemCoreClockUpdate() HSE_VALUE ile hesaplar: olcum penceresiyle ayni olmali. */
#if !defined(HSE_VALUE) || (HSE_VALUE != HSE_BEKLENEN_HZ)
#error "HSE_VALUE (IAR proje ayari) HSE_BEKLENEN_HZ ile ayni olmali"
#endif

volatile uint32_t g_hse_olculen_hz;

/* RM0433 FLASH bekleme tablosu, VOS0, HCLK 225..240 MHz:
 * LATENCY = 4 WS, WRHIGHFREQ = 2. */
#define FLASH_GECIKME_WS    4U
#define FLASH_WRHIGHFREQ    2U

/* VOS alani kodlamasi: 11b = VOS1 (VOS0'a VOS1 + ODEN ile gecilir). */
#define PWR_VOS1            3U

/* HSERDY icin bekleme sayaci. Bypass modunda HSE hemen hazir olur; bu sure
 * yalnizca ST-LINK MCO'su yoksa HSI yedegine gecmek icindir (~birkac ms). */
#define HSE_ZAMAN_ASIMI     200000UL

/* LPTIM sayaci kendi (HSE) saatiyle calisir: guvenilir okuma icin ardisik iki
 * okuma ayni olmali (RM0433, LPTIM_CNT). */
static uint32_t lptim_oku(void)
{
    uint32_t a;
    uint32_t b;

    do
    {
        a = LPTIM1->CNT;
        b = LPTIM1->CNT;
    } while (a != b);
    return a & LPTIM_MASKE;
}

/* HSE frekansini Hz olarak olcer; HSE sayilamazsa 0.
 * LPTIM1 cekirdek saati per_ck = HSE ile HSE darbelerini sayar; ayni sure
 * SysTick ile olculur (islemci henuz HSI'da: SystemInit D1CFGR'yi sifirlar,
 * D1CPRE = /1). f_hse = darbe * f_hsi / systick. Bitince LPTIM1, SysTick ve
 * saat secimleri acilis degerlerine doner. */
static uint32_t hse_olc(void)
{
    uint32_t const hsi_hz = HSI_HZ >> ((RCC->CR & RCC_CR_HSIDIV) >> RCC_CR_HSIDIV_Pos);
    uint32_t hz = 0U;
    uint32_t c0;
    uint32_t c1;
    uint32_t t0;
    uint32_t t1;
    uint32_t gecen = 0U;

    RCC->D1CCIPR = (RCC->D1CCIPR & ~RCC_D1CCIPR_CKPERSEL) | (CKPERSEL_HSE << RCC_D1CCIPR_CKPERSEL_Pos);
    RCC->D2CCIP2R = (RCC->D2CCIP2R & ~RCC_D2CCIP2R_LPTIM1SEL) |
                    (LPTIM1SEL_PER_CK << RCC_D2CCIP2R_LPTIM1SEL_Pos);
    RCC->APB1LENR |= RCC_APB1LENR_LPTIM1EN;
    (void)RCC->APB1LENR;                        /* saat etkinlesme gecikmesi */

    SysTick->LOAD = SYSTICK_MASKE;
    SysTick->VAL = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    t0 = SysTick->VAL;

    /* CFGR yalnizca kapaliyken, ARR yalnizca acikken yazilir. */
    LPTIM1->CFGR = 0U;                          /* ic saat, bolen /1        */
    LPTIM1->CR = LPTIM_CR_ENABLE;
    LPTIM1->ARR = LPTIM_MASKE;
    while (((LPTIM1->ISR & LPTIM_ISR_ARROK) == 0U) && (gecen < OLCUM_ZAMAN_ASIMI))
    {
        gecen = (t0 - SysTick->VAL) & SYSTICK_MASKE;
    }
    LPTIM1->ICR = LPTIM_ICR_ARROKCF;
    LPTIM1->CR = LPTIM_CR_ENABLE | LPTIM_CR_CNTSTRT;

    /* Sayac kipirdayinca olcume basla (baslatma gecikmesi olcume girmesin). */
    c0 = lptim_oku();
    while ((lptim_oku() == c0) && (gecen < OLCUM_ZAMAN_ASIMI))
    {
        gecen = (t0 - SysTick->VAL) & SYSTICK_MASKE;
    }
    c0 = lptim_oku();
    t0 = SysTick->VAL;
    c1 = c0;
    t1 = t0;
    while ((((c1 - c0) & LPTIM_MASKE) < HSE_OLCUM_DARBE) && (gecen < OLCUM_ZAMAN_ASIMI))
    {
        t1 = SysTick->VAL;
        c1 = lptim_oku();
        gecen = (t0 - t1) & SYSTICK_MASKE;
    }

    if ((gecen > 0U) && (gecen < OLCUM_ZAMAN_ASIMI))
    {
        hz = (uint32_t)(((uint64_t)((c1 - c0) & LPTIM_MASKE) * hsi_hz) / gecen);
    }

    SysTick->CTRL = 0U;
    SysTick->VAL = 0U;
    LPTIM1->CR = 0U;
    RCC->APB1LRSTR |= RCC_APB1LRSTR_LPTIM1RST;
    RCC->APB1LRSTR &= ~RCC_APB1LRSTR_LPTIM1RST;
    RCC->APB1LENR &= ~RCC_APB1LENR_LPTIM1EN;
    RCC->D2CCIP2R &= ~RCC_D2CCIP2R_LPTIM1SEL;
    RCC->D1CCIPR &= ~RCC_D1CCIPR_CKPERSEL;
    return hz;
}

saat_kaynagi_t system_clock_config(void)
{
    saat_kaynagi_t kaynak = SAAT_KAYNAGI_HSE;
    uint32_t pll_m = PLL1_HSE_M;
    uint32_t pll_n = PLL1_HSE_N;
    uint32_t pll_rge = PLL1_RGE_4_8MHZ;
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

    g_hse_olculen_hz = 0U;
    if ((RCC->CR & RCC_CR_HSERDY) != 0U)
    {
        g_hse_olculen_hz = hse_olc();
    }

    if ((g_hse_olculen_hz < HSE_ALT_HZ) || (g_hse_olculen_hz > HSE_UST_HZ))
    {
        /* ST-LINK MCO saati gelmiyor (kopru ayari, harici besleme) ya da
         * 5 MHz degil (ST-LINK MCO ayari degistirilmemis): HSE'yi kapat,
         * PLL1'i HSI 64 MHz ile besle. */
        RCC->CR &= ~RCC_CR_HSEON;
        RCC->CR &= ~RCC_CR_HSEBYP;
        kaynak = SAAT_KAYNAGI_HSI;
        pll_m = PLL1_HSI_M;
        pll_n = PLL1_HSI_N;
        pll_rge = PLL1_RGE_8_16MHZ;
    }

    /* 4) PLL1 yapilandirmasi (PLL kapaliyken yazilmali; reset sonrasi kapali). */
    RCC->PLLCKSELR = (RCC->PLLCKSELR & ~(RCC_PLLCKSELR_PLLSRC | RCC_PLLCKSELR_DIVM1)) |
                     ((kaynak == SAAT_KAYNAGI_HSE) ? RCC_PLLCKSELR_PLLSRC_HSE
                                                   : RCC_PLLCKSELR_PLLSRC_HSI) |
                     (pll_m << RCC_PLLCKSELR_DIVM1_Pos);

    /* PLL1VCOSEL = 0 -> genis VCO araligi; FRACEN = 0 -> tam sayi mod. */
    RCC->PLLCFGR = (RCC->PLLCFGR & ~(RCC_PLLCFGR_PLL1RGE | RCC_PLLCFGR_PLL1VCOSEL |
                                     RCC_PLLCFGR_PLL1FRACEN)) |
                   (pll_rge << RCC_PLLCFGR_PLL1RGE_Pos) |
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
     * HSE_VALUE=5000000 proje ayarlarinda tanimli (HSE_BEKLENEN_HZ ile ayni). */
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
