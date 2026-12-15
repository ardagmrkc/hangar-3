/*
 * monitor.c - Monitor gorevi (bkz. monitor.h)
 */
#include "FreeRTOS.h"
#include "task.h"
#include "gorev_tablosu.h"
#include "monitor.h"
#include "fault.h"
#include "wdg.h"
#include "zaman.h"
#include "wcet.h"

volatile monitor_durumu_t g_monitor;

/* F8 adim 5: dusuk oncelikli servis verisi AXI SRAM'de (".axi_bss", acilista
 * sifirlanir, onbellekli); DTCM kontrol ve planlama verisine ayrildi. */
static StackType_t   monitor_yigini[YIGIN_MONITOR] @ ".axi_bss";
static StaticTask_t  monitor_tcb;

static void monitor_gorevi(void *parametre)
{
    TickType_t son = xTaskGetTickCount();
    uint32_t onceki_bos = ulTaskGetIdleRunTimeCounter();
    uint32_t onceki_us = zaman_us();

    (void)parametre;

    for (;;)
    {
        uint32_t bos;
        uint32_t us;
        uint32_t gecen;

        WCET_IS_BITIR(WCET_SLOT_MONITOR);
        vTaskDelayUntil(&son, pdMS_TO_TICKS(MONITOR_TUR_MS));
        WCET_IS_BASLA(WCET_SLOT_MONITOR);
        wdg_checkin(WDG_MONITOR);
        wcet_kutuphane_kaydet();

        bos = ulTaskGetIdleRunTimeCounter();
        us = zaman_us();
        gecen = us - onceki_us;
        if (gecen > 0U)
        {
            uint32_t const bos_pay = (uint32_t)(((uint64_t)(bos - onceki_bos) * 1000U) / gecen);   /* binde */

            g_monitor.cpu_binde = (uint16_t)((bos_pay >= 1000U) ? 0U : (1000U - bos_pay));
            wcet_cpu_bildir(g_monitor.cpu_binde);
        }
        onceki_bos = bos;
        onceki_us = us;

        if ((g_monitor.basari_bildirildi == 0U) &&
            ((uint32_t)pdTICKS_TO_MS(xTaskGetTickCount()) >= ACILIS_BASARI_MS))
        {
            g_monitor.basari_bildirildi = 1U;
            fault_acilis_basarili();
        }
        g_monitor.en_az_yigin = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
        wcet_yigin_olc();
    }
}

void monitor_init(void)
{
    TaskHandle_t const h = xTaskCreateStatic(monitor_gorevi, "Monitor", YIGIN_MONITOR, NULL,
                                             ONCELIK_MONITOR, monitor_yigini, &monitor_tcb);
    configASSERT(h != NULL);
    wcet_kaydet(h, WCET_SLOT_MONITOR);
}
