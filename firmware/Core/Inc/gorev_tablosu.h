#ifndef GOREV_TABLOSU_H
#define GOREV_TABLOSU_H

/* HANGAR-3 gorev oncelikleri ve yigin boyutlari: TEK KAYNAK.
 * F8: deadline-monotonic sira (configMAX_PRIORITIES = 14 -> 0..13). Tasarim
 * dokumanindaki tablo robotu (o zaman 50 ms) 4'e koyuyordu; robot 2 ms'de
 * bir adim attigi icin (D = 2 ms) kisa D'li gorevler ustte toplandi:
 * kontrol (Robot) planlamanin (Planlayici, D = 2 ms cerceve) ustunde,
 * planlama servislerin (Modbus, BusRouter, Dispatcher: D >= 10 ms) ustunde.
 * D esitliginde kritiklik sirasi: Robot > NetTx > Planlayici. Yigin
 * boyutlari KELIME (word) cinsindendir; xTaskCreateStatic kelime ister.
 *
 * Faz durumu: butun gorevler var (F0 - F5). Mesgul10 yalnizca FAULT_INJECT
 * derlemesinde (debug) olusturulur: askida bekler, enjeksiyonla uyanip
 * CPU'yu yer (aclik denemesi).
 *
 *   Onc. Gorev           Faz  D       Not
 *   13   Safety      (*)  F5  2 ms    tek bilincli istisna: en ustte
 *   12   EMAC_STM32  (*)  F0  1 ms    Plus-TCP surucusu; bkz. ONCELIK_EMAC notu
 *   11   IP-task     (*)  F0  1 ms    Plus-TCP (ipconfigIP_TASK_PRIORITY)
 *   10   Robot x16   (*)  F3  2 ms    kinematik + inbox (F8: BFS yok)
 *   10   Mesgul10    (*)  F5  -       FAULT_INJECT, yalnizca debug
 *    9   NetTx       (*)  F3  2 ms    tek UDP soket sahibi, 500 Hz telemetri
 *    9   UdpEcho     (*)  F0  -       gecici test araci, yalnizca debug derlemesi
 *    8   Planlayici  (*)  F8  2 ms    yol planlama cercevesi, <= 4 arama
 *    7   Tmr Svc     (*)  F0  5 ms    FreeRTOS timer gorevi (configTIMER_TASK_PRIORITY)
 *    6   ModbusSrv   (*)  F2  10 ms   Modbus TCP sunucusu (port 502)
 *    5   BusRouter   (*)  F3  10 ms   robot otobusu, 5002 aynasi
 *    4   Dispatcher  (*)  F4  20 ms   siparisler, is atama, 50 ms + CmdQueue
 *    3   WdgMgr      (*)  F5  100 ms  CPU aclik da yakalanir: WdgMgr calisamaz
 *    2   Logger      (*)  F5
 *    1   Monitor     (*)  F5  CPU yuku, boot sayaci (60 s)
 *    1   Nefes       (*)  F0  kart LED'i, yasam belirtisi
 *    0   IDLE        (*)  F0  FreeRTOS
 */
#include "FreeRTOS.h"

#define ONCELIK_SAFETY          13U

/* Plus-TCP V4.4.2 STM32 surucusu EMAC gorevini sabit olarak
 * configMAX_PRIORITIES - 1 (= 13) ile olusturur (NetworkInterface.c,
 * niEMAC_TASK_PRIORITY; #ifndef korumasi yok, kutuphane degistirilmiyor).
 * 13 Safety'nin oldugu icin ag.c gorev olustugu anda onceligi buraya indirir. */
#define ONCELIK_EMAC            12U
#define ONCELIK_IP              11U
#define ONCELIK_ROBOT           10U
#define ONCELIK_NETTX           9U
#define ONCELIK_UDP_ECHO        9U
#define ONCELIK_PLANLAYICI      8U
#define ONCELIK_TMRSVC          7U
#define ONCELIK_MODBUS          6U
#define ONCELIK_BUSROUTER       5U
#define ONCELIK_DISPATCHER      4U
#define ONCELIK_WDGMGR          3U
#define ONCELIK_LOGGER          2U
#define ONCELIK_MONITOR         1U
#define ONCELIK_NEFES           1U
#define ONCELIK_MESGUL          10U     /* FAULT_INJECT mesgul dongu (debug): robotlarla
                                         * ayni seviye, alttaki her seyi ac birakir */

/* Yiginlar (kelime). EMAC yigini surucude sabit: 4 * configMINIMAL_STACK_SIZE
 * = 1024 kelime (dokumandaki 512'den buyuk; fazlasi zararsiz). */
#define YIGIN_IP                768U
#define YIGIN_TMRSVC            384U
#define YIGIN_MODBUS            1024U   /* dokuman: 1024 (Modbus TCP + GCM) */
#define YIGIN_BUSROUTER         384U
#define YIGIN_NETTX             1024U   /* F7: telemetri GMAC (PSA AEAD baglami yiginda) */
#define YIGIN_DISPATCHER        768U    /* dokuman: 768 */
#define YIGIN_ROBOT             384U    /* her robot; 16 x 1,5 KB */
#define YIGIN_PLANLAYICI        256U    /* F8: BFS alani yuvada/statik, yigin kucuk */
#define YIGIN_UDP_ECHO          512U
#define YIGIN_NEFES             256U
#define YIGIN_SAFETY            256U    /* dokuman: 256 */
#define YIGIN_WDGMGR            256U    /* dokuman: 256 */
#define YIGIN_LOGGER            512U    /* dokuman: 512 */
#define YIGIN_MONITOR           256U
#define YIGIN_MESGUL            128U

/* FreeRTOSConfig.h bu dosyayi icermez (assembler da okur); degerler orada
 * elle yazildi ve burada denetlenir. */
#if (configMAX_PRIORITIES != 14)
#error "Tasarim 14 oncelik seviyesi (0..13) varsayar"
#endif
#if (configTIMER_TASK_PRIORITY != ONCELIK_TMRSVC) || (configTIMER_TASK_STACK_DEPTH != YIGIN_TMRSVC)
#error "configTIMER_TASK_PRIORITY / STACK_DEPTH gorev tablosuyla uyusmuyor"
#endif

#endif /* GOREV_TABLOSU_H */
