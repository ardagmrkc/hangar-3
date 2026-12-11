#ifndef AG_H
#define AG_H

#include <stdint.h>

/* HANGAR-3 ag kurulumu (tasarim dokumani "Ag kurulumu"): PC ile kart arasinda
 * dogrudan kablo, statik IP, DHCP yok.
 *   PC     192.168.10.1/24  (Windows "Ozel/Private" ag profili)
 *   STM32  192.168.10.2/24
 *   Yayin  192.168.10.255   (F3: robot otobusu aynasi, UDP 5002) */
#define AG_IP           192U, 168U, 10U, 2U
#define AG_MASKE        255U, 255U, 255U, 0U
#define AG_GECIT        192U, 168U, 10U, 1U     /* PC; tek alt ag, yonlendirme yok */
#define AG_DNS          0U, 0U, 0U, 0U          /* DNS kullanilmiyor               */
#define AG_PC           192U, 168U, 10U, 1U     /* telemetri (5001) ve log (5003)  */
#define AG_YAYIN        192U, 168U, 10U, 255U   /* otobus aynasi (5002)            */

/* Sabit MAC 02:48:4E:47:00:01. 0x02 = yerel yonetilen + tekil (unicast)
 * adres; 48 4E 47 = "HNG". Ayni aga ikinci kart baglanirsa son bayt
 * degistirilmeli. */
#define AG_MAC          0x02U, 0x48U, 0x4EU, 0x47U, 0x00U, 0x01U

/* Debugger'da (Live Watch) izlemek icin ag durumu. Yalnizca IP gorevi yazar. */
typedef struct
{
    uint8_t  mac[6];
    uint8_t  ip[4];           /* gecerli IPv4 adresi                             */
    uint8_t  maske[4];
    uint8_t  gecit[4];
    uint32_t ayakta;          /* 1: ag hazir, 0: kablo yok / link kopuk          */
    uint32_t ayakta_sayisi;   /* kac kez "ag hazir" olayi geldi                 */
    uint32_t dusme_sayisi;    /* kac kez "ag koptu" olayi geldi (link down)     */
    uint32_t emac_onceligi;   /* EMAC gorevinin gercek onceligi (11 beklenir)   */
} ag_durumu_t;

extern ag_durumu_t g_ag_durumu;

/* RNG, ag arayuzu ve uc noktayi hazirlar, IP gorevini (statik) olusturur.
 * Saat, MPU ve cache ayarlarindan sonra, vTaskStartScheduler()'dan once
 * cagrilir. Ethernet donanimi zamanlayici baslayinca IP gorevinde acilir. */
void ag_init(void);

#endif /* AG_H */
