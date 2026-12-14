/*
 * fault.h - Fault yakalama, assert, yigin tasmasi ve acilis karari (F5, firmware)
 *
 * Kayit yapisi ve kodlamasi fault_kayit.h'de (saf C). Bu dosya donanima
 * baglidir: SCB register'lari, .noinit_dtcm, NVIC_SystemReset.
 *
 *  - fault_capture: dort fault isleyicisinden (fault_isleyiciler.s)
 *  - fault_assert: configASSERT (FreeRTOSConfig.h) -> kayit + reset
 *  - fault_yigin_tasmasi: vApplicationStackOverflowHook -> kayit + reset
 *  - fault_iwdg_kaydet: WdgMgr / aclik denetcisi, IWDG resetinden ONCE
 *    kaydi muhurler (reset IWDG'den gelir)
 *  - fault_acilis: main'in basinda; reset nedenini kesinlestirir, gecerli
 *    kaydi alir ve magic'i siler, boot dongusu sayacini gunceller
 */
#ifndef FAULT_H
#define FAULT_H

#include <stdint.h>
#include "fault_kayit.h"

/* Isleyicilerden (asm). Geri donmez. */
void fault_capture(const uint32_t *sp, uint32_t exc_return, uint32_t tip);

/* configASSERT'ten. Geri donmez. */
void fault_assert(const char *file, int line);

/* vApplicationStackOverflowHook'tan. Geri donmez. */
void fault_yigin_tasmasi(const char *gorev_adi);

/* Takilan gorevler icin IWDG kaydi; reset yapmaz. Gecerli bir kayit zaten
 * varsa (ilk tespit) dokunmaz. ad: kaydin gorev alani (NULL: maskedeki ilk
 * slot). */
void fault_iwdg_kaydet(uint32_t wdg_maske, const char *ad);

/* Gecerli IWDG kaydinin maskesine sonradan takilan gorevleri ekler (gorev
 * adi ilk tespitte kalir). Ilk tespit ile IWDG reseti arasinda WdgMgr bir
 * tur daha tarar: deadlock'ta ikinci gorev bir tur sonra gorulur. */
void fault_iwdg_maske_ekle(uint32_t ek_maske);

/* Gecerli IWDG kaydini siler (aclik denetcisinin yanlis alarmi). Diger
 * tipler korunur. */
void fault_iwdg_iptal(void);

typedef struct
{
    uint16_t reset_nedeni;      /* HNG_RESET_* (FAULT kesinlesmis)         */
    uint8_t  fault_vardi;       /* 1: gecerli kayit bulundu (LAST_BOOT_WAS_FAULT) */
    uint8_t  guvenli_mod;       /* 1: boot dongusu -> SAFE                 */
    uint32_t ardisik;           /* ardisik fault / IWDG reseti             */
    uint32_t acilis_sayisi;     /* gecerli boot sayaciyla yapilan acilis    */
    uint32_t fault_tipi;        /* FAULT_* (kayit yoksa FAULT_YOK)         */
} acilis_bilgisi_t;

/* main'in en basinda bir kez (RCC->RSR okunmus ve temizlenmis olarak). */
void fault_acilis(uint32_t rsr, acilis_bilgisi_t *b);

/* Acilista alinan kaydin kopyasi; kayit yoksa NULL. */
const fault_record_t *fault_son_kayit(void);

/* Monitor: 60 s basarili calismadan sonra boot sayacini sifirlar. */
void fault_acilis_basarili(void);

#endif /* FAULT_H */
