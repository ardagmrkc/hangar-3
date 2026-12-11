#include "nefes_led.h"
#include "system_clock.h"
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"
#include "gorev_tablosu.h"
#include <math.h>
#include <stdint.h>

/* ---- Zamanlayici hesaplari ------------------------------------------------
 * TIM3 ve TIM12 APB1 uzerinde: zamanlayici saati 240 MHz.
 *   sayac saati = 240 MHz / (PSC + 1) = 240 MHz / 24 = 10 MHz
 *   PWM frekansi = 10 MHz / (ARR + 1) = 10 MHz / 10000 = 1 kHz
 */
#define TIM_PSC             ((APB1_TIM_HZ / (PWM_FREKANS_HZ * PWM_COZUNURLUK)) - 1UL)
#define TIM_ARR             (PWM_COZUNURLUK - 1UL)

/* Nefes gorevi her tick'te bir adim ilerler: bir nefeste
 * configTICK_RATE_HZ / NEFES_FREKANS_HZ = 1000 adim (1 adim = 1 ms). */
#define NEFES_ADIM          (configTICK_RATE_HZ / NEFES_FREKANS_HZ)
#define NEFES_ADIM_TICK     ((TickType_t)1)

#if ((APB1_TIM_HZ % (PWM_FREKANS_HZ * PWM_COZUNURLUK)) != 0UL)
#error "APB1_TIM_HZ, PWM_FREKANS_HZ * PWM_COZUNURLUK ile tam bolunmeli"
#endif
#if ((TIM_PSC + 1UL) > 65536UL)
#error "TIM_PSC 16 bite sigmiyor: PWM frekansini veya cozunurlugu artirin"
#endif
#if ((configTICK_RATE_HZ % NEFES_FREKANS_HZ) != 0)
#error "NEFES_FREKANS_HZ, configTICK_RATE_HZ'yi tam bolmeli"
#endif

/* Pinler */
#define YESIL_PIN           0U      /* PB0  - TIM3_CH3  */
#define KIRMIZI_PIN         14U     /* PB14 - TIM12_CH1 */
#define SARI_PIN            1U      /* PE1  - yazilim PWM */
#define AF2_TIM3_TIM12      2U

#define SARI_YAK            (1UL << SARI_PIN)
#define SARI_SONDUR         (1UL << (SARI_PIN + 16U))

#define OCM_PWM1            6U      /* OCxM = 0110: PWM mod 1 (CNT < CCR iken aktif) */

/* TIM3 kesme onceligi 1: configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY'den (5)
 * daha yuksek oldugu icin FreeRTOS kritik bolumleri bu kesmeyi hic geciktirmez
 * (sari LED'in yazilim PWM'i titremez). Karsiliginda bu kesme FreeRTOS API'si
 * CAGIRAMAZ; gorevle yalnizca 'hedef_duty' degiskeni uzerinden haberlesir. */
#define TIM3_KESME_ONCELIK  1U

#define NEFES_PI            3.14159265f

/* Gamma duzeltilmis nefes egrisi (duty degerleri, 0..PWM_COZUNURLUK). DTCM'de. */
static uint16_t nefes_tablosu[NEFES_ADIM];

/* Gorev -> kesme: bir sonraki PWM periyodunda uygulanacak duty.
 * 32 bit hizali okuma/yazma Cortex-M7'de atomiktir; kilit gerekmez. */
static volatile uint32_t hedef_duty;

/* Su anki PWM periyodunda gecerli olan duty (yalnizca kesme kullanir). */
static uint32_t gecerli_duty;

/* Gorev yigini ve TCB: statik (DTCM). */
static StackType_t  nefes_yigini[YIGIN_NEFES];
static StaticTask_t nefes_tcb;

static void pin_mod_ayarla(GPIO_TypeDef *port, uint32_t pin, uint32_t mod)
{
    port->MODER = (port->MODER & ~(3UL << (pin * 2U))) | (mod << (pin * 2U));
}

static void pin_af_ayarla(GPIO_TypeDef *port, uint32_t pin, uint32_t af)
{
    uint32_t const reg = pin / 8U;
    uint32_t const kay = (pin % 8U) * 4U;

    port->AFR[reg] = (port->AFR[reg] & ~(0xFUL << kay)) | (af << kay);
    pin_mod_ayarla(port, pin, 2U);              /* 10b: alternatif fonksiyon */
}

static void nefes_tablosu_olustur(void)
{
    uint32_t i;

    for (i = 0U; i < NEFES_ADIM; i++)
    {
        /* faz 0..1 -> (1 - cos) / 2: 0'dan baslar, ortada 1, sonda tekrar 0. */
        float const faz       = (float)i / (float)NEFES_ADIM;
        float const sinus     = 0.5f - 0.5f * cosf(2.0f * NEFES_PI * faz);
        float const parlaklik = powf(sinus, NEFES_GAMMA);

        nefes_tablosu[i] = (uint16_t)((parlaklik * (float)PWM_COZUNURLUK) + 0.5f);
    }
}

static void led_pinleri_ayarla(void)
{
    RCC->AHB4ENR |= RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIOEEN;
    (void)RCC->AHB4ENR;                         /* saat etkinlesme gecikmesi */

    /* Yesil ve kirmizi: zamanlayici cikislari. */
    pin_af_ayarla(GPIOB, YESIL_PIN,   AF2_TIM3_TIM12);
    pin_af_ayarla(GPIOB, KIRMIZI_PIN, AF2_TIM3_TIM12);

    /* Sari: push-pull cikis, sonuk baslar. */
    GPIOE->BSRR = SARI_SONDUR;
    pin_mod_ayarla(GPIOE, SARI_PIN, 1U);        /* 01b: genel amacli cikis */
}

static void zamanlayicilari_ayarla(void)
{
    RCC->APB1LENR |= RCC_APB1LENR_TIM3EN | RCC_APB1LENR_TIM12EN;
    (void)RCC->APB1LENR;

    /* TIM3:
     *   CH3 -> PWM mod 1, preload (PB0 yesil LED)
     *   CH4 -> pine bagli degil (CC4E = 0); yalnizca CNT == CCR4 kesmesi icin
     *          (PE1 sari LED'i periyodun dogru aninda sondurur)
     *   Update kesmesi -> yeni periyot: sari LED'i yak, sonraki duty'yi yaz. */
    TIM3->CR1   = 0U;
    TIM3->PSC   = TIM_PSC;
    TIM3->ARR   = TIM_ARR;
    TIM3->CCR3  = 0U;
    TIM3->CCR4  = 0U;
    TIM3->CCMR2 = (OCM_PWM1 << TIM_CCMR2_OC3M_Pos) | TIM_CCMR2_OC3PE |
                  TIM_CCMR2_OC4PE;              /* OC4M = 0000 (frozen) */
    TIM3->CCER  = TIM_CCER_CC3E;                /* aktif-yuksek cikis */
    TIM3->CR1   = TIM_CR1_ARPE;
    TIM3->EGR   = TIM_EGR_UG;                   /* PSC/ARR/CCR'leri yukle */
    TIM3->SR    = 0U;                           /* UG'nin kurdugu bayraklari sil */
    TIM3->DIER  = TIM_DIER_UIE | TIM_DIER_CC4IE;

    /* TIM12: CH1 -> PWM mod 1, preload (PB14 kirmizi LED). Kesme yok. */
    TIM12->CR1   = 0U;
    TIM12->PSC   = TIM_PSC;
    TIM12->ARR   = TIM_ARR;
    TIM12->CCR1  = 0U;
    TIM12->CCMR1 = (OCM_PWM1 << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE;
    TIM12->CCER  = TIM_CCER_CC1E;
    TIM12->CR1   = TIM_CR1_ARPE;
    TIM12->EGR   = TIM_EGR_UG;
    TIM12->SR    = 0U;

    NVIC_SetPriority(TIM3_IRQn, TIM3_KESME_ONCELIK);
    NVIC_EnableIRQ(TIM3_IRQn);

    /* Iki sayaci art arda baslat (aralarindaki birkac ns'lik fark gorunmez). */
    TIM12->CR1 |= TIM_CR1_CEN;
    TIM3->CR1  |= TIM_CR1_CEN;
}

/* "Nefes" gorevi: her 1 ms'de nefes egrisinde bir adim ilerler.
 * xTaskDelayUntil sabit periyot saglar (gorevin kendi calisma suresi kaymaz),
 * boylece bir nefes tam 1000 tick = 1 s surer. */
static void nefes_gorevi(void *parametre)
{
    TickType_t son_uyanma = xTaskGetTickCount();
    uint32_t indeks = 0U;

    (void)parametre;

    for (;;)
    {
        hedef_duty = nefes_tablosu[indeks];

        indeks++;
        if (indeks >= NEFES_ADIM)
        {
            indeks = 0U;
        }

        (void)xTaskDelayUntil(&son_uyanma, NEFES_ADIM_TICK);
    }
}

void nefes_led_init(void)
{
    TaskHandle_t gorev;

    nefes_tablosu_olustur();
    hedef_duty   = 0U;
    gecerli_duty = 0U;

    led_pinleri_ayarla();
    zamanlayicilari_ayarla();

    gorev = xTaskCreateStatic(nefes_gorevi, "Nefes", YIGIN_NEFES, NULL,
                              ONCELIK_NEFES, nefes_yigini, &nefes_tcb);
    configASSERT(gorev != NULL);
}

/* 1 kHz'de calisir (her PWM periyodunda bir update + bir CC4 kesmesi).
 * Bayraklar "~BAYRAK" yazilarak silinir: SR bitleri rc_w0'dir, 1 yazmak
 * etkisizdir; boylece okuma ile silme arasinda kurulan diger bayrak kaybolmaz. */
void TIM3_IRQHandler(void)
{
    uint32_t const sr = TIM3->SR;

    if ((sr & TIM_SR_UIF) != 0U)
    {
        uint32_t duty;

        TIM3->SR = ~TIM_SR_UIF;

        /* Yeni periyot basladi. Bu periyotta gecerli olan duty, bir onceki
         * kesmede preload'a yazilan degerdir (update aninda devreye girdi). */
        if (gecerli_duty != 0U)
        {
            GPIOE->BSRR = SARI_YAK;
        }

        /* Gorevin biraktigi hedef duty: preload sayesinde bir sonraki update'te
         * uc LED'e birlikte uygulanir, periyot ortasinda glitch olmaz. */
        duty = hedef_duty;
        TIM3->CCR3  = duty;                     /* yesil   */
        TIM12->CCR1 = duty;                     /* kirmizi */
        TIM3->CCR4  = duty;                     /* sari (yazilim PWM sonme ani) */
        gecerli_duty = duty;
    }

    if ((sr & TIM_SR_CC4IF) != 0U)
    {
        TIM3->SR = ~TIM_SR_CC4IF;
        GPIOE->BSRR = SARI_SONDUR;              /* CNT == CCR4: duty suresi bitti */
    }

    /* Bayrak silme yazisi kesme donusunden once tamamlansin; aksi halde
     * Cortex-M7 yazma tamponu yuzunden ayni kesmeye yanlislikla tekrar girilebilir. */
    __DSB();
}
