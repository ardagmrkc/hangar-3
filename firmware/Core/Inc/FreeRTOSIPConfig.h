/* FreeRTOS-Plus-TCP V4.4.2 yapilandirmasi - HANGAR-3 F0 (ag temeli).
 * IPv4 + UDP, statik IP (DHCP yok), ping cevabi. TCP F2'de (Modbus) acilacak.
 *
 * Burada sadece varsayilandan farkli olan ayarlar, tasarim dokumaninin
 * "FreeRTOSIPConfig kritik ayarlar" listesi ve STM32 Ethernet surucusunun
 * zorunlu kildiklari var. Tum ayarlarin aciklamasi ve varsayilan degerleri:
 *   Middlewares/FreeRTOS-Plus-TCP/source/include/FreeRTOSIPConfigDefaults.h
 *
 * Bu dosya FreeRTOS_IP.h tarafindan FreeRTOSConfig.h'den sonra eklenir. */
#ifndef FREERTOS_IP_CONFIG_H
#define FREERTOS_IP_CONFIG_H

#include "gorev_tablosu.h"

/* ------------------------------------------------------------------------- */
/* Protokoller                                                                */
/* ------------------------------------------------------------------------- */
#define ipconfigUSE_IPv4                     1
#define ipconfigUSE_IPv6                     0   /* IPv6 (ND, RA, DHCPv6) yok    */
#define ipconfigUSE_RA                       0
#define ipconfigUSE_TCP                      0   /* F2: Modbus TCP icin 1 olacak */
#define ipconfigUSE_DNS                      0   /* isim cozumleme gerekmiyor    */
#define ipconfigREPLY_TO_INCOMING_PINGS      1   /* F0 kabul: 1000 ping kayipsiz */

/* Statik IP (ag.h): kart PC'ye dogrudan kabloyla bagli, DHCP sunucusu yok. */
#define ipconfigUSE_DHCP                     0

/* Yeni (V4) API: arayuz + uc nokta (endpoint). FreeRTOS_IPInit_Multi() kullanilir. */
#define ipconfigIPv4_BACKWARD_COMPATIBLE     0

/* Cortex-M7 little-endian. */
#define ipconfigBYTE_ORDER                   pdFREERTOS_LITTLE_ENDIAN

/* ------------------------------------------------------------------------- */
/* Gorevler ve olaylar                                                        */
/* ------------------------------------------------------------------------- */
/* IP gorevi 10, EMAC 11 (gorev_tablosu.h). Ag kullanan uygulama gorevleri
 * IP gorevinden dusuk oncelikli olmalidir. Yigin dokumandaki gibi 768 kelime;
 * statik ayrilir (configSUPPORT_STATIC_ALLOCATION = 1). */
#define ipconfigIP_TASK_PRIORITY             ONCELIK_IP
#define ipconfigIP_TASK_STACK_SIZE_WORDS     YIGIN_IP

/* Ag olaylari uygulamaya bildirilir (vApplicationIPNetworkEventHook_Multi):
 * "ag hazir" ve "ag koptu". Kablo cikinca surucunun FreeRTOS_NetworkDown()
 * cagirmasi icin NETWORK_DOWN_EVENT da acik olmali (varsayilan kapali);
 * aksi halde link kopmasi hic bildirilmez. */
#define ipconfigUSE_NETWORK_EVENT_HOOK       1
#define ipconfigSUPPORT_NETWORK_DOWN_EVENT   1

/* HNG-R-01: sonsuz bekleme yok. Soketlerde varsayilan zaman asimlari sonlu
 * (Plus-TCP'nin varsayilani portMAX_DELAY). Alma: 1 s (gorev duzenli doner,
 * F5'te watchdog check-in yapabilir). Gonderme: bos ag tamponu beklemesi. */
#define ipconfigSOCK_DEFAULT_RECEIVE_BLOCK_TIME   pdMS_TO_TICKS( 1000U )
#define ipconfigSOCK_DEFAULT_SEND_BLOCK_TIME      pdMS_TO_TICKS( 10U )

/* ------------------------------------------------------------------------- */
/* Tamponlar                                                                  */
/* ------------------------------------------------------------------------- */
/* BufferAllocation_1: tamponlar statik ve surucunun .EthBuffersSection
 * bolumunde (SRAM1 DMA bolgesi, MPU ile onbelleksiz). Her biri 1568 bayt
 * (1522 bayt cerceve + 10 bayt dolgu, 32'ye yuvarlanmis):
 * 24 x 1568 = 37632 bayt; DMA bolgesinde tamponlara ayrilan alan 127 KB.
 * 4 tanesi surekli RX tanimlayicilarinda durur (ETH_RX_DESC_CNT). */
#define ipconfigNUM_NETWORK_BUFFER_DESCRIPTORS   24
#define ipconfigNETWORK_MTU                      1500

/* Tek bir UDP soketi kuyrugunda en fazla 8 paket: yogun trafik tum
 * tamponlari tuketip ARP/ICMP'yi durdurmasin. */
#define ipconfigUDP_MAX_RX_PACKETS               8U

/* ------------------------------------------------------------------------- */
/* STM32 surucusunun zorunlu/onerilen ayarlari                                */
/* ------------------------------------------------------------------------- */
/* Zorunlu: surucu tamponlari kopyalamadan DMA'ya verir. */
#define ipconfigZERO_COPY_TX_DRIVER              1
#define ipconfigZERO_COPY_RX_DRIVER              1

/* IP/UDP/ICMP saglama toplamlarini MAC donanimi hesaplar/denetler.
 * Wireshark'ta PC'nin gonderdigi paketlerde "checksum incorrect" gorulmesi
 * PC'nin kendi offload'undandir, hata degildir (dokuman, Wireshark deney 8). */
#define ipconfigDRIVER_INCLUDED_TX_IP_CHECKSUM   1
#define ipconfigDRIVER_INCLUDED_RX_IP_CHECKSUM   1

/* Onerilen: ayni anda gelen paketler IP gorevine tek olayla zincir halinde verilir. */
#define ipconfigUSE_LINKED_RX_MESSAGES           1

/* Bilincli olarak kapali: acik olsaydi surucu IPv6'yi engellemek icin MAC'in
 * L3 filtresini kurardi; Plus-TCP icindeki ST ETH kopyasi (Drivers/H7) bu
 * filtrenin IPv6 adres registerlarini hatali yaziyor. Cerceve turu
 * filtrelemesini IP gorevi yazilimda yapar (eConsiderFrameForProcessing). */
#define ipconfigETHERNET_DRIVER_FILTERS_FRAME_TYPES   0

/* Yukaridaki tek bilincli tercih icin surucunun "Consider enabling ..."
 * #warning'ini bastir (diger uc oneri zaten acik). */
#define ipconfigPORT_SUPPRESS_WARNING            1

#endif /* FREERTOS_IP_CONFIG_H */
