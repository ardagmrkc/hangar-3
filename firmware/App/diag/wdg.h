/*
 * wdg.h - Gorev watchdog'u: check-in slotlari ve acilis sayaci (F5)
 *
 * Kaynak: tasarim dokumani "Watchdog mimarisi". Uc katman: robot (heartbeat,
 * F6 ariza devri), gorev (bu modul + WdgMgr), donanim (IWDG1).
 *
 * Her gorev dongusunun her turunda wdg_checkin() cagirir. Olay gudumlu
 * gorevler kuyrugu sonlu bir timeout ile bekler; boylece is gelmese de
 * duzenli check-in yapar ("bosta" ile "takildi" ayrilir). WdgMgr (oncelik
 * 3) her 100 ms'de wdg_tara() ile slotlari tarar; sayaci timeout boyunca
 * degismeyen slot varsa IWDG artik beslenmez ve sistem resetlenir.
 *
 * 8 gorev + 16 robot + planlayici (F8) = 25 slot, 32 bitlik maskeye sigar. Bir slot ilk
 * check-in'den sonra izlenir: guvenli modda baslatilmayan robotlar ve
 * Dispatcher izlenmez.
 *
 * Modul saf C'dir (PC'de test edilir); WdgMgr gorevi ve IWDG wdg_mgr.c'de.
 */
#ifndef WDG_H
#define WDG_H

#include <stdint.h>

typedef enum
{
    WDG_SAFETY = 0,
    WDG_TMRSVC,                 /* 100 ms yazilim zamanlayicisi            */
    WDG_MODBUS,
    WDG_BUSROUTER,
    WDG_NETTX,
    WDG_DISPATCHER,
    WDG_LOGGER,
    WDG_MONITOR,
    WDG_ROBOT0,                 /* robot k: WDG_ROBOT0 + k (k = 0..15)     */
    WDG_PLANLAYICI = WDG_ROBOT0 + 16,   /* F8 yol planlayici (2 ms)        */
    WDG_SLOT
} wdg_id_t;

_Static_assert((uint32_t)WDG_SLOT <= 32U, "slot maskesi 32 bit");

typedef struct
{
    volatile uint32_t alive;    /* gorev her turda artirir; 0 = izlenmiyor */
    uint32_t last_alive;
    uint32_t last_change_ms;
    uint16_t timeout_ms;        /* periyodun 2-3 kati                      */
} wdg_slot_t;

extern wdg_slot_t g_wdg[WDG_SLOT];

/* Dokuman: "wdg_checkin(wdg_id_t id) { g_wdg[id].alive++; }". Tek yazari
 * slotun gorevidir; WdgMgr yalnizca okur. 0'a donmez (0 = izlenmiyor). */
void wdg_checkin(wdg_id_t id);

/* Zamanlayicidan once: sayaclar sifir, timeout'lar tablodan. */
void wdg_baslat(void);

/* WdgMgr turu: sayaci timeout_ms'den uzun degismeyen izlenen slotlarin
 * maskesi (0: hepsi canli, IWDG beslenebilir). */
uint32_t wdg_tara(uint32_t simdi_ms);

/* Salt okur (aclik denetcisi, kesmeden): son wdg_tara'dan beri sayaci
 * degismemis ve timeout'u dolmus izlenen slotlar. Durumu degistirmez. */
uint32_t wdg_takilan_maske(uint32_t simdi_ms);

/* Slot adi (GUI ile ayni): "Safety", "TmrSvc", ..., "Robot10".."Robot1F",
 * "Planlayici". */
const char *wdg_slot_adi(uint32_t slot);

/* Maskedeki ilk slotun adi; maske 0 ise NULL. */
const char *wdg_ilk_ad(uint32_t maske);

/* ---- Boot dongusu korumasi (dokuman "Reset sonrasi" 3) -----------------
 * Ardisik fault veya IWDG resetleri .noinit'teki sayaci artirir; sayac 3'e
 * ulasinca sistem SAFE modda acilir: robotlar ve Dispatcher baslatilmaz,
 * yalnizca Modbus, telemetri ve log calisir. Basarili 60 s calisma sayaci
 * sifirlar. Guc acilisi ve RESET dugmesi (POR, PIN) de sifirlar: kullanici
 * bilerek yeniden baslatti. Yazilim reseti (fault kaydi olmadan, ornegin
 * debugger) sayaca dokunmaz. */
#define ACILIS_MAGIC            0xB0071009UL
#define ACILIS_SAFE_ESIGI       3U
#define ACILIS_BASARI_MS        60000U

typedef struct
{
    uint32_t magic;
    uint32_t ardisik;           /* ardisik fault / IWDG reseti             */
    uint32_t acilis_sayisi;     /* gecerli kayitla yapilan acilis          */
    uint32_t crc;
} acilis_kaydi_t;

/* Acilista bir kez. neden: HNG_RESET_* (fault kaydina gore kesinlesmis).
 * Dondurur: 1 SAFE modda acilmali. */
uint32_t acilis_karar(acilis_kaydi_t *a, uint16_t neden);

/* 60 s basarili calismadan sonra: sayac sifir. */
void acilis_basarili(acilis_kaydi_t *a);

#endif /* WDG_H */
