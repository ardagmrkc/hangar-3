/* UDP echo sunucusu (F0 test araci): UDP_ECHO_PORT'a gelen her paketi
 * gondericisine geri yollar.
 *
 * Berkeley tarzi FreeRTOS-Plus-TCP soket API'si kullanilir (kopyalayan mod):
 * FreeRTOS_recvfrom() paketi echo_tamponu'na kopyalar, FreeRTOS_sendto()
 * yeni bir ag tamponuna (SRAM1, DMA bolgesi) kopyalayip gonderir. Boylece
 * DMA'nin hic gormedigi DTCM'deki tampon guvenle kullanilir.
 *
 * HNG-R-01/R-02 uyumu: gorev statik (zamanlayicidan once olusur), soket bir
 * kez acilir ve hic kapanmaz, butun beklemeler sonlu. */
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_IP.h"
#include "FreeRTOS_Sockets.h"
#include "NetworkBufferManagement.h"
#include "gorev_tablosu.h"
#include "udp_echo.h"
#include <string.h>

udp_echo_durumu_t g_udp_echo;

#if (UDP_ECHO_AKTIF != 0)

/* En buyuk UDP yuku: MTU 1500 - IPv4 basligi 20 - UDP basligi 8 = 1472 bayt.
 * Daha buyuk paketler IP katmaninda parcalanir; Plus-TCP parcali paketleri
 * varsayilan ayarlarda atar (dokuman, Wireshark deney 7). */
#define UDP_ECHO_TAMPON_BOYUT   (ipconfigNETWORK_MTU - 28U)

/* Ag hazir bildirimi beklerken bayragi yeniden okuma araligi. */
#define AG_BEKLEME_MS           1000U

/* Statik: gorev yiginini buyutmemek icin (yalnizca CPU erisir, DTCM'de durur). */
static uint8_t echo_tamponu[UDP_ECHO_TAMPON_BOYUT] @ ".axi_bss";  /* F8: DTCM kontrole ayrildi */

static StackType_t   echo_yigini[YIGIN_UDP_ECHO] @ ".axi_bss";
static StaticTask_t  echo_tcb;
static TaskHandle_t  echo_gorevi_h;

/* IP gorevi yazar, UdpEcho okur (32 bit: atomik). */
static volatile uint32_t ag_hazir_bayragi;

static Socket_t soket_ac(void)
{
    Socket_t soket;
    struct freertos_sockaddr yerel;
    BaseType_t sonuc;

    /* Soket yapisi Plus-TCP tarafindan heap'ten (AXI SRAM) bir kez ayrilir. */
    soket = FreeRTOS_socket(FREERTOS_AF_INET, FREERTOS_SOCK_DGRAM, FREERTOS_IPPROTO_UDP);
    configASSERT(soket != FREERTOS_INVALID_SOCKET);

    /* 0.0.0.0:5000 adresine bagla (kartin tum IPv4 adresleri). */
    (void)memset(&yerel, 0, sizeof(yerel));
    yerel.sin_len = (uint8_t)sizeof(yerel);
    yerel.sin_family = FREERTOS_AF_INET;
    yerel.sin_port = FreeRTOS_htons(UDP_ECHO_PORT);
    yerel.sin_address.ulIP_IPv4 = FREERTOS_INADDR_ANY;
    sonuc = FreeRTOS_bind(soket, &yerel, (socklen_t)sizeof(yerel));
    configASSERT(sonuc == 0);

    return soket;
}

static void udp_echo_gorevi(void *parametre)
{
    Socket_t soket;

    (void)parametre;

    /* Ag ilk kez hazir olana kadar bekle. Bildirim kacsa bile bayrak her
     * saniye yeniden okunur (sonsuz bekleme yok). */
    while (ag_hazir_bayragi == 0U)
    {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(AG_BEKLEME_MS));
    }

    soket = soket_ac();

    for (;;)
    {
        struct freertos_sockaddr kaynak;
        socklen_t kaynak_boyu = (socklen_t)sizeof(kaynak);
        int32_t alinan;

        /* En fazla ipconfigSOCK_DEFAULT_RECEIVE_BLOCK_TIME (1 s) bekler;
         * zaman asiminda <= 0 doner ve dongu devam eder. Kablo cikip takilsa
         * da soket gecerli kalir. */
        alinan = FreeRTOS_recvfrom(soket, echo_tamponu, sizeof(echo_tamponu), 0,
                                   &kaynak, &kaynak_boyu);
        if (alinan > 0)
        {
            int32_t gonderilen;

            g_udp_echo.alinan++;
            gonderilen = FreeRTOS_sendto(soket, echo_tamponu, (size_t)alinan, 0,
                                         &kaynak, kaynak_boyu);
            if (gonderilen == alinan)
            {
                g_udp_echo.gonderilen++;
            }
            else
            {
                g_udp_echo.gonderme_hatasi++;
            }
        }

        /* Tampon sizintisi olmadigini izlemek icin (dokuman: MIN_FREE_NET_BUFFERS). */
        g_udp_echo.min_bos_tampon = (uint32_t)uxGetMinimumFreeNetworkBuffers();
    }
}

void udp_echo_init(void)
{
    echo_gorevi_h = xTaskCreateStatic(udp_echo_gorevi, "UdpEcho", YIGIN_UDP_ECHO, NULL,
                                      ONCELIK_UDP_ECHO, echo_yigini, &echo_tcb);
    configASSERT(echo_gorevi_h != NULL);
}

void udp_echo_ag_hazir(void)
{
    ag_hazir_bayragi = 1U;
    if (echo_gorevi_h != NULL)
    {
        (void)xTaskNotifyGive(echo_gorevi_h);
    }
}

#else /* UDP_ECHO_AKTIF == 0: Release, port 5000 kapali */

void udp_echo_init(void)
{
}

void udp_echo_ag_hazir(void)
{
}

#endif /* UDP_ECHO_AKTIF */
