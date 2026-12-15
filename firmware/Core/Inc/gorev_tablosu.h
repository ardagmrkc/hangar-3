#ifndef GOREV_TABLOSU_H
#define GOREV_TABLOSU_H

/* HANGAR-3 gorev oncelikleri ve yigin boyutlari: TEK KAYNAK.
 * Tasarim dokumani "Gorev tasarimi" tablosu (deadline-monotonic,
 * configMAX_PRIORITIES = 13 -> 0..12). Yigin boyutlari KELIME (word)
 * cinsindendir; xTaskCreateStatic bayt degil kelime ister.
 *
 * Faz durumu: butun gorevler var (F0 - F5). Mesgul10 yalnizca FAULT_INJECT
 * derlemesinde (debug) olusturulur: askida bekler, enjeksiyonla uyanip
 * CPU'yu yer (aclik denemesi).
 *
 *   Onc. Gorev           Faz  Not
 *   12   Safety      (*)  F5  tek bilincli istisna: en ustte
 *   11   EMAC_STM32  (*)  F0  Plus-TCP surucusu; bkz. ONCELIK_EMAC notu
 *   10   IP-task     (*)  F0  Plus-TCP (ipconfigIP_TASK_PRIORITY)
 *    9   Tmr Svc     (*)  F0  FreeRTOS timer gorevi (configTIMER_TASK_PRIORITY)
 *    8   ModbusSrv   (*)  F2  Modbus TCP sunucusu (port 502)
 *    7   BusRouter   (*)  F3  robot otobusu, 5002 aynasi
 *    6   NetTx       (*)  F3  tek UDP soket sahibi
 *    6   UdpEcho     (*)  F0  gecici test araci, yalnizca debug derlemesi
 *    5   Dispatcher  (*)  F4  siparisler, is atama, 50 ms + CmdQueue
 *    4   Robot x16   (*)  F3  50 ms kinematik + inbox
 *   10   Mesgul10    (*)  F5  FAULT_INJECT, yalnizca debug
 *    3   WdgMgr      (*)  F5  CPU aclik da yakalanir: WdgMgr calisamaz
 *    2   Logger      (*)  F5
 *    1   Monitor     (*)  F5  CPU yuku, boot sayaci (60 s)
 *    1   Nefes       (*)  F0  kart LED'i, yasam belirtisi
 *    0   IDLE        (*)  F0  FreeRTOS
 */
#include "FreeRTOS.h"

#define ONCELIK_SAFETY          12U

/* Plus-TCP V4.4.2 STM32 surucusu EMAC gorevini sabit olarak
 * configMAX_PRIORITIES - 1 (= 12) ile olusturur (NetworkInterface.c,
 * niEMAC_TASK_PRIORITY; #ifndef korumasi yok, kutuphane degistirilmiyor).
 * 12 Safety'nin oldugu icin ag.c gorev olustugu anda onceligi buraya indirir. */
#define ONCELIK_EMAC            11U
#define ONCELIK_IP              10U
#define ONCELIK_TMRSVC          9U
#define ONCELIK_MODBUS          8U
#define ONCELIK_BUSROUTER       7U
#define ONCELIK_NETTX           6U
#define ONCELIK_UDP_ECHO        6U
#define ONCELIK_DISPATCHER      5U
#define ONCELIK_ROBOT           4U
#define ONCELIK_WDGMGR          3U
#define ONCELIK_LOGGER          2U
#define ONCELIK_MONITOR         1U
#define ONCELIK_NEFES           1U
#define ONCELIK_MESGUL          10U     /* FAULT_INJECT mesgul dongu (debug) */

/* Yiginlar (kelime). EMAC yigini surucude sabit: 4 * configMINIMAL_STACK_SIZE
 * = 1024 kelime (dokumandaki 512'den buyuk; fazlasi zararsiz). */
#define YIGIN_IP                768U
#define YIGIN_TMRSVC            384U
#define YIGIN_MODBUS            1024U   /* dokuman: 1024 (Modbus TCP + GCM) */
#define YIGIN_BUSROUTER         384U
#define YIGIN_NETTX             1024U   /* F7: telemetri GMAC (PSA AEAD baglami yiginda) */
#define YIGIN_DISPATCHER        768U    /* dokuman: 768 */
#define YIGIN_ROBOT             384U    /* her robot; 16 x 1,5 KB */
#define YIGIN_UDP_ECHO          512U
#define YIGIN_NEFES             256U
#define YIGIN_SAFETY            256U    /* dokuman: 256 */
#define YIGIN_WDGMGR            256U    /* dokuman: 256 */
#define YIGIN_LOGGER            512U    /* dokuman: 512 */
#define YIGIN_MONITOR           256U
#define YIGIN_MESGUL            128U

/* FreeRTOSConfig.h bu dosyayi icermez (assembler da okur); degerler orada
 * elle yazildi ve burada denetlenir. */
#if (configMAX_PRIORITIES != 13)
#error "Tasarim 13 oncelik seviyesi (0..12) varsayar"
#endif
#if (configTIMER_TASK_PRIORITY != ONCELIK_TMRSVC) || (configTIMER_TASK_STACK_DEPTH != YIGIN_TMRSVC)
#error "configTIMER_TASK_PRIORITY / STACK_DEPTH gorev tablosuyla uyusmuyor"
#endif

#endif /* GOREV_TABLOSU_H */
