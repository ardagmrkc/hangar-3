/*
 * net_tx.c - NetTx gorevi: tek UDP soketinin sahibi
 *
 * HNG-R-01: sonsuz bekleme yok (gonderme en fazla 2 ms ag tamponu bekler,
 * alma beklemez). HNG-R-02: gorev ve kuyruk statik; soket Plus-TCP'nin
 * heap'inden.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "FreeRTOS_IP.h"
#include "FreeRTOS_Sockets.h"
#include "gorev_tablosu.h"
#include "ag.h"
#include "net_tx.h"
#include "telemetri.h"
#include "modbus_srv.h"
#include "oturum.h"
#include "filo.h"
#include "logger.h"
#include "wdg.h"
#include "wcet.h"

#include <string.h>

#define AG_BEKLEME_MS       1000U
#define GONDERME_BEKLEME_MS 2U
#define GELEN_TUR_AZAMI     4U
#define YIGIN_OLCUM_TURU    100U    /* her 1 s'de bir yigin dip olcumu */

net_tx_durumu_t g_net_tx;

static StackType_t   net_tx_yigini[YIGIN_NETTX];
static StaticTask_t  net_tx_tcb;
static TaskHandle_t  net_tx_gorevi_h;
static volatile uint32_t ag_hazir_bayragi;

/* Kuyruk alani AXI SRAM'de (dokuman: "AXI SRAM: FreeRTOS heap, robot ve
 * is tablolari"); DTCM yiginlara kalir. Yalnizca CPU erisir, DMA yok. */
static StaticQueue_t tx_kuyrugu_tcb;
static __no_init uint8_t tx_kuyrugu_alani[NET_TX_KUYRUK_DERINLIGI * sizeof(net_tx_oge_t)] @ ".axi_sram";
static QueueHandle_t tx_kuyrugu;

static Socket_t      soket;
static struct freertos_sockaddr pc_telemetri;
static struct freertos_sockaddr yayin_bus;
static struct freertos_sockaddr pc_log;

static robot_t       tlm_robotlar[HNG_AZAMI_ROBOT];
static uint8_t       tlm_cerceve[TLM_CERCEVE_AZAMI];

static void adres_kur(struct freertos_sockaddr *a, const uint8_t ip[4], uint16_t port)
{
    (void)memset(a, 0, sizeof(*a));
    a->sin_len = (uint8_t)sizeof(*a);
    a->sin_family = FREERTOS_AF_INET;
    a->sin_port = FreeRTOS_htons(port);
    a->sin_address.ulIP_IPv4 = FreeRTOS_inet_addr_quick(ip[0], ip[1], ip[2], ip[3]);
}

static void soket_ac(void)
{
    static uint8_t const pc[4] = { AG_PC };
    static uint8_t const yayin[4] = { AG_YAYIN };
    struct freertos_sockaddr yerel;
    TickType_t const gonderme = pdMS_TO_TICKS(GONDERME_BEKLEME_MS);
    TickType_t const alma = 0U;
    UBaseType_t const gelen_azami = 1U;
    BaseType_t sonuc;

    soket = FreeRTOS_socket(FREERTOS_AF_INET, FREERTOS_SOCK_DGRAM, FREERTOS_IPPROTO_UDP);
    configASSERT(soket != FREERTOS_INVALID_SOCKET);

    (void)FreeRTOS_setsockopt(soket, 0, FREERTOS_SO_SNDTIMEO, &gonderme, sizeof(gonderme));
    (void)FreeRTOS_setsockopt(soket, 0, FREERTOS_SO_RCVTIMEO, &alma, sizeof(alma));
    /* Bu sokete gelen paket beklenmiyor: en fazla 1 tanesi tampon tutsun. */
    (void)FreeRTOS_setsockopt(soket, 0, FREERTOS_SO_UDP_MAX_RX_PACKETS, &gelen_azami, sizeof(gelen_azami));

    (void)memset(&yerel, 0, sizeof(yerel));
    yerel.sin_len = (uint8_t)sizeof(yerel);
    yerel.sin_family = FREERTOS_AF_INET;
    yerel.sin_port = FreeRTOS_htons(NET_TX_PORT_TELEMETRI);
    yerel.sin_address.ulIP_IPv4 = FREERTOS_INADDR_ANY;
    sonuc = FreeRTOS_bind(soket, &yerel, (socklen_t)sizeof(yerel));
    configASSERT(sonuc == 0);

    adres_kur(&pc_telemetri, pc, NET_TX_PORT_TELEMETRI);
    adres_kur(&yayin_bus, yayin, NET_TX_PORT_BUS);
    adres_kur(&pc_log, pc, NET_TX_PORT_LOG);
}

static uint32_t gonder(const uint8_t *veri, size_t boy, const struct freertos_sockaddr *hedef)
{
    int32_t const sonuc = FreeRTOS_sendto(soket, veri, boy, 0, hedef, (socklen_t)sizeof(*hedef));
    uint32_t tamam = 0U;

    if (sonuc == (int32_t)boy)
    {
        tamam = 1U;
    }
    else
    {
        g_net_tx.gonderme_hatasi++;
    }
    return tamam;
}

/* F7: oturum aciksa cerceve FLAGS.AUTH ve GMAC etiketiyle gider (oturum.h).
 * Sayac her cercevede artar (gonderme basarisiz olsa da): PC'deki SEQ
 * boslugu kaybi gosterir ve ayni anahtarla nonce hicbir zaman tekrar etmez.
 * Etiket hesaplanamazsa cerceve gonderilmez (etiketsiz telemetri PC'de
 * zaten reddedilir). */
static void telemetri_gonder(void)
{
    uint8_t const adet = filo_kopyala(tlm_robotlar);
    const oturum_t *const o = modbus_srv_oturum();
    uint8_t const imzali = ((o != NULL) && (o->hazir != 0U)) ? 1U : 0U;
    uint32_t const sayac = g_net_tx.telemetri_sayac;
    size_t yazilan = 0U;

    if (tlm_cerceve_kodla(tlm_robotlar, adet, (uint16_t)sayac, imzali,
                          tlm_cerceve, sizeof(tlm_cerceve), &yazilan) == CERCEVE_TAMAM)
    {
        g_net_tx.telemetri_sayac = sayac + 1U;
        if ((imzali != 0U) && (oturum_tlm_imzala(o, sayac, tlm_cerceve, (uint32_t)yazilan) != KRIPTO_TAMAM))
        {
            g_net_tx.imza_hatasi++;
        }
        else if (gonder(tlm_cerceve, yazilan, &pc_telemetri) != 0U)
        {
            g_net_tx.telemetri++;
        }
        else
        {
            /* gonderme_hatasi gonder() icinde sayildi */
        }
    }
}

static void kuyrugu_bosalt(void)
{
    uint32_t i;

    for (i = 0U; i < NET_TX_TUR_CERCEVE; i++)
    {
        net_tx_oge_t oge;

        if (xQueueReceive(tx_kuyrugu, &oge, 0U) != pdPASS)
        {
            break;
        }
        if ((oge.hedef == NET_TX_HEDEF_BUS) && (oge.boy <= NET_TX_VERI_AZAMI))
        {
            if (gonder(oge.veri, oge.boy, &yayin_bus) != 0U)
            {
                g_net_tx.ayna++;
            }
        }
        else if (oge.hedef == NET_TX_HEDEF_LOG)
        {
            /* Cerceve Logger'in havuzunda (1300 B, ogeye sigmaz). */
            size_t boy = 0U;
            const uint8_t *const c = logger_cerceve(oge.veri[0], &boy);

            if ((c != NULL) && (gonder(c, boy, &pc_log) != 0U))
            {
                g_net_tx.log++;
            }
            logger_cerceve_birak(oge.veri[0]);
        }
        else
        {
            /* bilinmeyen hedef: at */
        }
    }
    if ((i == NET_TX_TUR_CERCEVE) && (uxQueueMessagesWaiting(tx_kuyrugu) > 0U))
    {
        g_net_tx.tur_siniri++;
    }
}

static void gelenleri_at(void)
{
    uint32_t i;

    for (i = 0U; i < GELEN_TUR_AZAMI; i++)
    {
        uint8_t cop[16];
        struct freertos_sockaddr kimden;
        socklen_t boy = (socklen_t)sizeof(kimden);

        if (FreeRTOS_recvfrom(soket, cop, sizeof(cop), FREERTOS_MSG_DONTWAIT, &kimden, &boy) <= 0)
        {
            break;
        }
        g_net_tx.gelen_atilan++;
    }
}

/* a, b'den once mi (tick tasmasina dayanikli)? */
static int32_t fark(TickType_t a, TickType_t b)
{
    return (int32_t)(a - b);
}

static void net_tx_gorevi(void *parametre)
{
    TickType_t const tur_suresi = pdMS_TO_TICKS(NET_TX_TUR_MS);
    TickType_t tur;
    TickType_t tlm;
    uint32_t sayac = 0U;

    (void)parametre;

    while (ag_hazir_bayragi == 0U)
    {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(AG_BEKLEME_MS));
    }

    soket_ac();
    tur = xTaskGetTickCount();
    tlm = tur;

    for (;;)
    {
        TickType_t simdi = xTaskGetTickCount();
        TickType_t hedef;
        uint16_t periyot_ms = 0U;
        uint8_t acik = 0U;

        wdg_checkin(WDG_NETTX);
        modbus_srv_telemetri_ayari(&acik, &periyot_ms);

        if (acik == 0U)
        {
            tlm = simdi;        /* acilinca hemen ilk cerceve */
        }
        else if (fark(simdi, tlm) >= 0)
        {
            telemetri_gonder();
            tlm += pdMS_TO_TICKS(periyot_ms);
            if (fark(simdi, tlm) >= 0)
            {
                tlm = simdi + pdMS_TO_TICKS(periyot_ms);    /* geride kaldi: yeniden hizala */
            }
        }
        else
        {
            /* telemetri zamani gelmedi */
        }

        if (fark(simdi, tur) >= 0)
        {
            kuyrugu_bosalt();
            gelenleri_at();
            tur += tur_suresi;
            if (fark(simdi, tur) >= 0)
            {
                tur = simdi + tur_suresi;
            }

            sayac++;
            if (sayac >= YIGIN_OLCUM_TURU)
            {
                sayac = 0U;
                g_net_tx.en_az_yigin = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
            }
        }

        /* Bir sonraki olaya (tur ya da telemetri) kadar uyu. */
        hedef = tur;
        if ((acik != 0U) && (fark(tlm, tur) < 0))
        {
            hedef = tlm;
        }
        simdi = xTaskGetTickCount();
        WCET_IS_BITIR(WCET_NETTX);
        if (fark(hedef, simdi) > 0)
        {
            vTaskDelay(hedef - simdi);
        }
        WCET_IS_BASLA(WCET_NETTX);
    }
}

void net_tx_init(void)
{
    tx_kuyrugu = xQueueCreateStatic(NET_TX_KUYRUK_DERINLIGI, sizeof(net_tx_oge_t),
                                    tx_kuyrugu_alani, &tx_kuyrugu_tcb);
    configASSERT(tx_kuyrugu != NULL);
    vQueueAddToRegistry(tx_kuyrugu, "TxQueue");

    net_tx_gorevi_h = xTaskCreateStatic(net_tx_gorevi, "NetTx", YIGIN_NETTX, NULL,
                                        ONCELIK_NETTX, net_tx_yigini, &net_tx_tcb);
    configASSERT(net_tx_gorevi_h != NULL);
    wcet_kaydet(net_tx_gorevi_h, WCET_NETTX);
}

void net_tx_ag_hazir(void)
{
    ag_hazir_bayragi = 1U;
    if (net_tx_gorevi_h != NULL)
    {
        (void)xTaskNotifyGive(net_tx_gorevi_h);
    }
}

uint32_t net_tx_gonder(const net_tx_oge_t *oge)
{
    uint32_t kondu = 0U;

    if ((oge != NULL) && (tx_kuyrugu != NULL) && (xQueueSend(tx_kuyrugu, oge, 0U) == pdPASS))
    {
        kondu = 1U;
    }
    return kondu;
}
