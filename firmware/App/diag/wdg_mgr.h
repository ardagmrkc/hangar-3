/*
 * wdg_mgr.h - WdgMgr gorevi, IWDG1 ve aclik denetcisi (F5, firmware)
 *
 * Kaynak: tasarim dokumani "Watchdog mimarisi". Slot mantigi wdg.h'de
 * (saf C, PC'de test edilir).
 *
 *  - WdgMgr (oncelik 3, 256 kelime): vTaskDelayUntil 100 ms; wdg_tara ile
 *    takilan slot yoksa IWDG beslenir. Takilan slot varsa IWDG bir daha
 *    beslenmez (kilitli: gorev kendine gelse de reset gelir), fault kaydina
 *    IWDG tipi, takilan maske ve ilk takilan gorevin adi yazilir; reset
 *    IWDG'den gelir. Son beslemeden en erken 222 ms sonra geldigi icin
 *    tespitten sonra bir tur (100 ms) daha taranir; o turda takilan yeni
 *    gorevler (deadlock'un ikinci tarafi) maskeye eklenir. Dusuk oncelik bilerek: CPU'yu yiyen bir gorev WdgMgr'i
 *    calistirmazsa IWDG beslenmez (aclik da yakalanir).
 *  - Aclik denetcisi: TIM2 CC1 kesmesi (25 ms, oncelik 4: FreeRTOS kritik
 *    bolumleri onu maskelemez, FreeRTOS API'si cagirmaz). WdgMgr 150 ms'dir
 *    calismadiysa kayda o an calisan gorevin adini yazar (mesgul dongu,
 *    sonsuz dongu: suclu odur). IWDG en erken 222 ms'de resetler; kayit
 *    en gec 175 ms'de yazilir. WdgMgr sonra yine calisirsa (gecici gecikme)
 *    kayit iptal edilir.
 *  - Tmr Svc check-in'i 100 ms'lik bir yazilim zamanlayicisinin geri
 *    cagirmasindan yapilir.
 *
 * IWDG1: LSI (~32 kHz) / 32, reload 250 -> nominal 250 ms (LSI 28..36 kHz
 * varsayimiyla 222..286 ms). En kotu durum (robot 150 ms timeout, 100 ms
 * tarama): son check-in'den en gec 200 ms sonra IWDG son kez beslenir,
 * reset <= 200 + 286 = 486 ms. Hesap README "F5: watchdog". Debugger'da durunca IWDG durur
 * (DBGMCU APB4FZ1.DBG_IWDG1).
 *
 * HNG_IWDG_ENABLE = 0 (gelistirme): IWDG baslatilmaz; takilma yine
 * tespit edilir, loglanir ve kayda yazilir ama reset olmaz.
 */
#ifndef WDG_MGR_H
#define WDG_MGR_H

#include <stdint.h>

#ifndef HNG_IWDG_ENABLE
#define HNG_IWDG_ENABLE         0
#endif

#define WDG_TUR_MS              100U
#define WDG_IWDG_ON_BOLUCU      3U      /* IWDG_PR: /32                  */
#define WDG_IWDG_RELOAD         249U    /* (249 + 1) x 32 / 32 kHz = 250 ms */
#define WDG_ACLIK_US            150000U /* WdgMgr bu kadar calismadiysa  */
#define WDG_ACLIK_PERIYOT_US    25000U  /* TIM2 CC1                      */
#define WDG_ACLIK_ONCELIK       4U      /* < 5: kritik bolumde de calisir */

typedef struct
{
    uint32_t tur;
    uint32_t takilan;           /* takilan maske (0 degilse IWDG kilitli)  */
    uint32_t aclik;             /* aclik denetcisi tetiklendi               */
    uint32_t besleme;
    uint8_t  iwdg_acik;
} wdg_mgr_durumu_t;

extern wdg_mgr_durumu_t g_wdg_mgr;

/* main'den, zamanlayicidan once (zaman_baslat'tan sonra). */
void wdg_mgr_init(void);

#endif /* WDG_MGR_H */
