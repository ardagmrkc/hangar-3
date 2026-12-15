/*
 * bus_router.c - BusRouter gorevi: robot otobusu
 *
 * HNG-R-01: sonsuz bekleme yok (BusQueue en fazla 100 ms beklenir; inbox ve
 * TxQueue'ya yazma beklemez). HNG-R-02: gorev ve kuyruk statik.
 * F5: her turda watchdog check-in (otobus bos olsa da 100 ms'de bir).
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "gorev_tablosu.h"
#include "bus_router.h"
#include "net_tx.h"
#include "filo.h"
#include "robot_gorevi.h"
#include "wdg.h"
#include "wcet.h"

#define BEKLEME_MS          100U    /* WDG_BUSROUTER zaman asimi 300 ms */
#define YIGIN_OLCUM_MESAJI  256U

bus_durumu_t g_bus;

static StackType_t   bus_yigini[YIGIN_BUSROUTER];
static StaticTask_t  bus_tcb;

static StaticQueue_t bus_kuyrugu_tcb;
static __no_init uint8_t bus_kuyrugu_alani[BUS_KUYRUK_DERINLIGI * sizeof(bus_mesaj_t)] @ ".axi_sram";
static QueueHandle_t bus_kuyrugu;

static void aynala(const bus_mesaj_t *m)
{
    net_tx_oge_t oge;
    size_t yazilan = 0U;

    if (bus_kodla(m, oge.veri, sizeof(oge.veri), &yazilan) == CERCEVE_TAMAM)
    {
        oge.hedef = NET_TX_HEDEF_BUS;
        oge.rsv = 0U;
        oge.boy = (uint16_t)yazilan;
        if (net_tx_gonder(&oge) == 0U)
        {
            g_bus.ayna_dusen++;
        }
    }
}

static void dagit(const bus_mesaj_t *m)
{
    uint8_t depolar[HNG_AZAMI_ROBOT];
    uint8_t tipler[HNG_AZAMI_ROBOT];
    uint8_t const adet = filo_depolari(depolar);
    uint32_t alicilar = bus_alicilar(m->hedef, depolar, adet);
    uint8_t k;

    /* F6: servis robotlari hatti dinler (kabul filtresi). */
    alicilar |= bus_dinleyenler(m->tip, m->kaynak, tipler, filo_tipleri(tipler));

    if ((m->tip == HNG_TIP_HEARTBEAT) && (m->hedef == HNG_DUGUM_STM32) &&
        (m->kaynak >= HNG_DUGUM_ROBOT_ILK) && (m->kaynak <= HNG_DUGUM_ROBOT_SON))
    {
        filo_hb_kaydet((uint8_t)(m->kaynak - HNG_DUGUM_ROBOT_ILK));
        g_bus.heartbeat++;
    }

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        if (((alicilar >> k) & 1U) != 0U)
        {
            if (robot_inbox_gonder(k, m) != 0U)
            {
                g_bus.teslim++;
            }
            else
            {
                g_bus.inbox_dolu++;
            }
        }
    }
}

static void bus_router_gorevi(void *parametre)
{
    (void)parametre;

    for (;;)
    {
        bus_mesaj_t m;

        uint32_t alindi;

        wdg_checkin(WDG_BUSROUTER);
        WCET_IS_BITIR(WCET_BUSROUTER);
        alindi = (xQueueReceive(bus_kuyrugu, &m, pdMS_TO_TICKS(BEKLEME_MS)) == pdPASS) ? 1U : 0U;
        WCET_IS_BASLA(WCET_BUSROUTER);
        if (alindi != 0U)
        {
            g_bus.alinan++;
            dagit(&m);
            aynala(&m);

            if ((g_bus.alinan % YIGIN_OLCUM_MESAJI) == 0U)
            {
                g_bus.en_az_yigin = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
            }
        }
    }
}

void bus_router_init(void)
{
    TaskHandle_t h;

    bus_kuyrugu = xQueueCreateStatic(BUS_KUYRUK_DERINLIGI, sizeof(bus_mesaj_t),
                                     bus_kuyrugu_alani, &bus_kuyrugu_tcb);
    configASSERT(bus_kuyrugu != NULL);
    vQueueAddToRegistry(bus_kuyrugu, "BusQueue");

    h = xTaskCreateStatic(bus_router_gorevi, "BusRouter", YIGIN_BUSROUTER, NULL,
                          ONCELIK_BUSROUTER, bus_yigini, &bus_tcb);
    configASSERT(h != NULL);
    wcet_kaydet(h, WCET_BUSROUTER);
}

uint32_t bus_gonder(const bus_mesaj_t *m)
{
    uint32_t kondu = 0U;

    if ((m != NULL) && (bus_kuyrugu != NULL) && (xQueueSend(bus_kuyrugu, m, 0U) == pdPASS))
    {
        kondu = 1U;
    }
    return kondu;
}
