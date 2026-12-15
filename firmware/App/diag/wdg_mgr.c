/*
 * wdg_mgr.c - WdgMgr gorevi, IWDG1 ve aclik denetcisi (bkz. wdg_mgr.h)
 */
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "gorev_tablosu.h"
#include "wdg_mgr.h"
#include "wdg.h"
#include "fault.h"
#include "zaman.h"
#include "log_kayit.h"
#include "hangar_types.h"
#include "wcet.h"

#include <string.h>

#define IWDG_ANAHTAR_BASLAT     0xCCCCU
#define IWDG_ANAHTAR_YAZ        0x5555U
#define IWDG_ANAHTAR_BESLE      0xAAAAU
#define IWDG_SR_BEKLEME         100000U

wdg_mgr_durumu_t g_wdg_mgr;

static StackType_t   wdg_yigini[YIGIN_WDGMGR];
static StaticTask_t  wdg_tcb;
static StaticTimer_t tmr_tcb;
static TimerHandle_t tmr_h;

static volatile uint32_t son_tur_us;
static volatile uint8_t  wdg_basladi;
static volatile uint8_t  aclik_kaydedildi;

static void iwdg_baslat(void)
{
#if HNG_IWDG_ENABLE
    uint32_t n;

    IWDG1->KR = IWDG_ANAHTAR_BASLAT;        /* LSI'yi de acar */
    IWDG1->KR = IWDG_ANAHTAR_YAZ;
    IWDG1->PR = WDG_IWDG_ON_BOLUCU;
    IWDG1->RLR = WDG_IWDG_RELOAD;
    for (n = 0U; (n < IWDG_SR_BEKLEME) && (IWDG1->SR != 0U); n++)
    {
        /* PVU / RVU: yeni degerler LSI alanina gecene kadar */
    }
    IWDG1->KR = IWDG_ANAHTAR_BESLE;
    g_wdg_mgr.iwdg_acik = 1U;
#endif
}

static void iwdg_besle(void)
{
#if HNG_IWDG_ENABLE
    IWDG1->KR = IWDG_ANAHTAR_BESLE;
#endif
    g_wdg_mgr.besleme++;
}

/* Tmr Svc check-in'i (geri cagirma Tmr Svc gorevinde calisir). */
static void tmr_checkin_cb(TimerHandle_t t)
{
    (void)t;
    wdg_checkin(WDG_TMRSVC);
}

static void takilma_bildir(uint32_t maske)
{
    uint8_t a[LOG_ARG_BOYU];

    fault_iwdg_kaydet(maske, NULL);
    (void)memset(a, 0, sizeof(a));
    log_arg32(a, 0U, maske);
    log_olay(LOG_SRC_WDG, HNG_LOG_ERROR, EVT_WDG_STUCK, a, 4U);
}

static void wdg_mgr_gorevi(void *parametre)
{
    TickType_t son = xTaskGetTickCount();

    (void)parametre;

    iwdg_baslat();                          /* dokuman: gorevin icinde */
    son_tur_us = zaman_us();
    wdg_basladi = 1U;

    for (;;)
    {
        uint32_t takilan;

        WCET_IS_BITIR(WCET_SLOT_WDGMGR);
        vTaskDelayUntil(&son, pdMS_TO_TICKS(WDG_TUR_MS));
        WCET_IS_BASLA(WCET_SLOT_WDGMGR);
        son_tur_us = zaman_us();
        g_wdg_mgr.tur++;
        if ((aclik_kaydedildi != 0U) && (g_wdg_mgr.takilan == 0U))
        {
            /* Gecici gecikmeydi (WdgMgr yine calisti): aclik kaydi gecersiz. */
            fault_iwdg_iptal();
            aclik_kaydedildi = 0U;
        }

        takilan = wdg_tara((uint32_t)pdTICKS_TO_MS(xTaskGetTickCount()));
        if ((takilan == 0U) && (g_wdg_mgr.takilan == 0U))
        {
            iwdg_besle();
        }
        else if (g_wdg_mgr.takilan == 0U)
        {
            g_wdg_mgr.takilan = takilan;    /* kilitli: bir daha beslenmez */
            takilma_bildir(takilan);
        }
        else
        {
            /* IWDG reseti bekleniyor. Bu arada takilan baska gorev olursa
             * (deadlock'un ikinci tarafi) kayda eklenir. */
            uint32_t const yeni = takilan & ~g_wdg_mgr.takilan;

            if (yeni != 0U)
            {
                g_wdg_mgr.takilan |= yeni;
                fault_iwdg_maske_ekle(yeni);
            }
        }
    }
}

/* Aclik denetcisi: FreeRTOS API'si yok (yalnizca calisan TCB'nin adi okunur). */
void TIM2_IRQHandler(void);

void TIM2_IRQHandler(void)
{
    if ((TIM2->SR & TIM_SR_CC1IF) != 0U)
    {
        TIM2->SR = ~TIM_SR_CC1IF;
        TIM2->CCR1 = TIM2->CCR1 + WDG_ACLIK_PERIYOT_US;

        if ((wdg_basladi != 0U) && (aclik_kaydedildi == 0U) &&
            ((zaman_us() - son_tur_us) > WDG_ACLIK_US))
        {
            TaskHandle_t const t = xTaskGetCurrentTaskHandle();
            uint32_t const maske = wdg_takilan_maske((uint32_t)pdTICKS_TO_MS(xTaskGetTickCount()));

            aclik_kaydedildi = 1U;
            g_wdg_mgr.aclik++;
            fault_iwdg_kaydet(maske, (t != NULL) ? pcTaskGetName(t) : "?");
        }
    }
}

void wdg_mgr_init(void)
{
    TaskHandle_t h;

#if HNG_IWDG_ENABLE
    /* Debugger cekirdegi durdurunca IWDG de dursun (adim adim calisma). */
    DBGMCU->APB4FZ1 |= DBGMCU_APB4FZ1_DBG_IWDG1;
#endif

    wdg_baslat();

    tmr_h = xTimerCreateStatic("WdgTmr", pdMS_TO_TICKS(WDG_TUR_MS), pdTRUE, NULL,
                               tmr_checkin_cb, &tmr_tcb);
    configASSERT(tmr_h != NULL);
    (void)xTimerStart(tmr_h, 0U);

    h = xTaskCreateStatic(wdg_mgr_gorevi, "WdgMgr", YIGIN_WDGMGR, NULL, ONCELIK_WDGMGR,
                          wdg_yigini, &wdg_tcb);
    configASSERT(h != NULL);
    wcet_kaydet(h, WCET_SLOT_WDGMGR);

    /* TIM2 CC1: 50 ms'de bir aclik denetimi (TIM2 zaman_baslat ile calisiyor). */
    TIM2->CCR1 = zaman_us() + WDG_ACLIK_PERIYOT_US;
    TIM2->SR = ~TIM_SR_CC1IF;
    TIM2->DIER |= TIM_DIER_CC1IE;
    NVIC_SetPriority(TIM2_IRQn, WDG_ACLIK_ONCELIK);
    NVIC_ClearPendingIRQ(TIM2_IRQn);
    NVIC_EnableIRQ(TIM2_IRQn);
}
