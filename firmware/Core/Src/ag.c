/* Ag (FreeRTOS-Plus-TCP) kurulumu ve yiginin uygulamadan istedigi fonksiyonlar.
 *
 * - Statik IPv4 ve sabit MAC: ag.h (tasarim dokumani "Ag kurulumu").
 * - Rastgele sayi: donanim RNG (HSI48 saatiyle). UDP kaynak portu, IP kimlik
 *   alani, TCP baslangic sira numarasi, filo tohumu ve SESSION_ID icin.
 * - EMAC gorevinin onceligi surucu olusturur olusturmaz 12'den 11'e indirilir
 *   (gorev_tablosu.h, ONCELIK_EMAC notu).
 * - Ag olaylari (hazir / koptu) g_ag_durumu'na islenir; F5'te Logger'a
 *   LINK_UP / LINK_DOWN olayi olarak da yazilacak. */
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_IP.h"
#include "FreeRTOS_Routing.h"
#include "gorev_tablosu.h"
#include "ag.h"
#include "udp_echo.h"
#include "modbus_srv.h"
#include "net_tx.h"
#include "log_kayit.h"
#include "hangar_types.h"
#include "wcet.h"
#include <string.h>

/* STM32 NetworkInterface.c icinde tanimli; Plus-TCP basliklarinda bildirimi yok. */
extern NetworkInterface_t *pxSTM32_FillInterfaceDescriptor(BaseType_t xEMACIndex,
                                                           NetworkInterface_t *pxInterface);

/* Surucunun EMAC gorev adi (NetworkInterface.c: niEMAC_TASK_NAME). */
#define EMAC_GOREV_ADI       "EMAC_STM32"

#define RNG_BEKLEME_SINIRI   10000U    /* DRDY icin dongu sayisi (~onlarca us)  */
#define HSI48_BEKLEME_SINIRI 100000U

ag_durumu_t g_ag_durumu;

static NetworkInterface_t ag_arayuzu;
static NetworkEndPoint_t  ag_uc_noktasi;

/* Surucunun asil arayuz baslatma fonksiyonu (arayuz_init sarmalar). */
static NetworkInterfaceInitialiseFunction_t surucu_init;

/* ------------------------------------------------------------------------- */
/* Donanim RNG                                                                */
/* ------------------------------------------------------------------------- */
static void rng_init(void)
{
    uint32_t bekleme = HSI48_BEKLEME_SINIRI;

    /* RNG cekirdek saati: HSI48 (RCC_D2CCIP2R.RNGSEL = 00, reset degeri). */
    RCC->CR |= RCC_CR_HSI48ON;
    while (((RCC->CR & RCC_CR_HSI48RDY) == 0U) && (bekleme > 0U))
    {
        bekleme--;
    }
    configASSERT((RCC->CR & RCC_CR_HSI48RDY) != 0U);

    RCC->D2CCIP2R &= ~RCC_D2CCIP2R_RNGSEL;
    RCC->AHB2ENR |= RCC_AHB2ENR_RNGEN;
    (void)RCC->AHB2ENR;

    /* CED = 0: saat hatasi algilama acik. 48 MHz > HCLK/32 (7.5 MHz) sarti saglanir. */
    RNG->CR = RNG_CR_RNGEN;
}

/* Tohum/saat hatasindan sonra RNG'yi yeniden baslat (RM0433 "RNG error management"). */
static void rng_hata_temizle(void)
{
    RNG->CR &= ~RNG_CR_RNGEN;
    RNG->SR = 0U;                 /* SEIS ve CEIS: 0 yazilarak temizlenir */
    RNG->CR |= RNG_CR_RNGEN;
}

/* Plus-TCP istegi: 32 bitlik rastgele sayi. Basarisizsa pdFALSE (yigin
 * daha sonra tekrar dener). */
BaseType_t xApplicationGetRandomNumber(uint32_t *pulNumber)
{
    BaseType_t sonuc = pdFALSE;
    uint32_t bekleme = RNG_BEKLEME_SINIRI;

    while (((RNG->SR & RNG_SR_DRDY) == 0U) && (bekleme > 0U))
    {
        bekleme--;
    }

    if (((RNG->SR & RNG_SR_DRDY) != 0U) && ((RNG->SR & (RNG_SR_SECS | RNG_SR_CECS)) == 0U))
    {
        uint32_t const sayi = RNG->DR;

        /* Okuma sirasinda tohum hatasi olustuysa sayi gecersizdir. */
        if ((RNG->SR & RNG_SR_SECS) == 0U)
        {
            *pulNumber = sayi;
            sonuc = pdTRUE;
        }
    }

    if (sonuc == pdFALSE)
    {
        rng_hata_temizle();
    }

    return sonuc;
}

/* Plus-TCP istegi (ipconfigUSE_TCP = 1): yeni bir TCP baglantisinin baslangic
 * sira numarasi (ISN). RFC 6528 tahmin edilmesi zor bir deger ister; donanim
 * RNG'nin ciktisi dogrudan kullanilir. 0 donerse yigin baglantiyi kurmaz. */
uint32_t ulApplicationGetNextSequenceNumber(uint32_t ulSourceAddress, uint16_t usSourcePort,
                                            uint32_t ulDestinationAddress, uint16_t usDestinationPort)
{
    uint32_t isn = 0U;

    (void)ulSourceAddress;
    (void)usSourcePort;
    (void)ulDestinationAddress;
    (void)usDestinationPort;

    if (xApplicationGetRandomNumber(&isn) == pdFALSE)
    {
        isn = 0U;
    }
    return isn;
}

/* ------------------------------------------------------------------------- */
/* EMAC gorev onceligi                                                        */
/* ------------------------------------------------------------------------- */
static void emac_onceligini_ayarla(void)
{
    static TaskHandle_t emac = NULL;

    if (emac == NULL)
    {
        emac = xTaskGetHandle(EMAC_GOREV_ADI);
        if (emac != NULL)
        {
            vTaskPrioritySet(emac, ONCELIK_EMAC);
            g_ag_durumu.emac_onceligi = (uint32_t)uxTaskPriorityGet(emac);
            wcet_kaydet(emac, WCET_EMAC);       /* F8: otomatik olcum */
        }
    }
}

/* IP gorevi arayuzu acmak icin pfInitialise'i cagirir; basarili olana
 * (link gelene) kadar tekrar eder. Surucu EMAC gorevini ilk denemede, PHY
 * hazir olunca olusturur; bu sarmalayici o cagri biter bitmez gorevin
 * onceligini indirir. Kutuphanede degisiklik yok: NetworkInterface_t'nin
 * pfInitialise alani Plus-TCP'nin acik arayuzudur. */
static BaseType_t arayuz_init(NetworkInterface_t *arayuz)
{
    BaseType_t const sonuc = surucu_init(arayuz);

    emac_onceligini_ayarla();

    return sonuc;
}

/* ------------------------------------------------------------------------- */
/* Kurulum                                                                    */
/* ------------------------------------------------------------------------- */
void ag_init(void)
{
    static uint8_t const ip[4]    = { AG_IP };
    static uint8_t const maske[4] = { AG_MASKE };
    static uint8_t const gecit[4] = { AG_GECIT };
    static uint8_t const dns[4]   = { AG_DNS };
    static uint8_t const mac[6]   = { AG_MAC };
    BaseType_t sonuc;

    rng_init();
    (void)memcpy(g_ag_durumu.mac, mac, sizeof(mac));

    /* Arayuz: STM32 EMAC (eth0). Baslatma fonksiyonu sarmalanir. */
    (void)pxSTM32_FillInterfaceDescriptor(0, &ag_arayuzu);
    surucu_init = ag_arayuzu.pfInitialise;
    configASSERT(surucu_init != NULL);
    ag_arayuzu.pfInitialise = arayuz_init;

    /* Uc nokta: bu arayuzdeki tek IPv4 adresi (statik, DHCP yok). */
    FreeRTOS_FillEndPoint(&ag_arayuzu, &ag_uc_noktasi, ip, maske, gecit, dns, mac);

    /* IP gorevini (statik) ve kuyrugunu olusturur. Ethernet donanimi
     * zamanlayici baslayinca IP gorevinde acilir. */
    sonuc = FreeRTOS_IPInit_Multi();
    configASSERT(sonuc == pdPASS);
    wcet_kaydet(FreeRTOS_GetIPTaskHandle(), WCET_IP);   /* F8: otomatik olcum */
}

/* ------------------------------------------------------------------------- */
/* Plus-TCP geri cagirmalari                                                  */
/* ------------------------------------------------------------------------- */
/* IP gorevinden cagrilir: ag hazir (eNetworkUp: link geldi, adres atandi) veya
 * koptu (eNetworkDown: link gitti; ipconfigSUPPORT_NETWORK_DOWN_EVENT = 1).
 * Kisa tutulur: IP gorevi bu sirada paket islemez. */
void vApplicationIPNetworkEventHook_Multi(eIPCallbackEvent_t eNetworkEvent,
                                          struct xNetworkEndPoint *pxEndPoint)
{
    if (eNetworkEvent == eNetworkUp)
    {
        uint32_t ip;
        uint32_t maske;
        uint32_t gecit;
        uint32_t dns;

        /* Adresler ag bayt sirasinda: bellekteki 4 bayt dogrudan a.b.c.d olur. */
        FreeRTOS_GetEndPointConfiguration(&ip, &maske, &gecit, &dns, pxEndPoint);
        (void)memcpy(g_ag_durumu.ip, &ip, sizeof(g_ag_durumu.ip));
        (void)memcpy(g_ag_durumu.maske, &maske, sizeof(g_ag_durumu.maske));
        (void)memcpy(g_ag_durumu.gecit, &gecit, sizeof(g_ag_durumu.gecit));
        g_ag_durumu.ayakta = 1U;
        g_ag_durumu.ayakta_sayisi++;

        udp_echo_ag_hazir();
        modbus_srv_ag_hazir();
        net_tx_ag_hazir();
        log_olay(LOG_SRC_SISTEM, HNG_LOG_INFO, EVT_LINK_UP, NULL, 0U);
    }
    else
    {
        g_ag_durumu.ayakta = 0U;
        g_ag_durumu.dusme_sayisi++;
        log_olay(LOG_SRC_SISTEM, HNG_LOG_WARN, EVT_LINK_DOWN, NULL, 0U);
    }
}
