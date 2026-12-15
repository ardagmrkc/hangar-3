/*
 * safety.h - Safety gorevi: E-STOP butonu, SafetyQueue, depo modlari (F5)
 *
 * Kaynak: tasarim dokumani "Gorev tasarimi" (Safety: oncelik 13, 256
 * kelime, queue set: buton semaforu + SafetyQueue) ve "Modlar".
 *
 *  - PC13 (kart uzerindeki mavi B1 butonu) EXTI kesmesi: EXTI15_10'u
 *    kapatir (50 ms sekme bastirma; Safety'nin baslattigi tek atimlik
 *    zamanlayici geri acar), g_btn_sem'i verir, portYIELD_FROM_ISR.
 *  - Safety gorevi xQueueSelectFromSet ile en fazla 50 ms bekler, her turda
 *    wdg_checkin(WDG_SAFETY). Buton -> estop_engage(SRC_BUTON);
 *    SafetyQueue -> safety_handle (Modbus E-STOP, ESTOP_KALDIR, MODE_SET,
 *    CAPS_OVERRIDE).
 *  - estop_engage sirasi: g_motion_enable = 0 (tek bayt, atomik), SysEvents
 *    ESTOP biti, otobuse E-STOP cercevesi (timeout 0), log.
 *  - E-STOP kaldirma F5'te duz Modbus komutudur. TODO(F7): kimlik
 *    dogrulamali guvenli posta kutusu.
 *
 * Gecikme olcumu (F5 kabul): PE13 (D3) EXTI kesmesinin basinda, PE14 (D4)
 * g_motion_enable = 0 yazildiginda tersine doner. Lojik analizorde iki kenar
 * arasi <= 5 ms olmali (beklenen ~80 us).
 */
#ifndef SAFETY_H
#define SAFETY_H

#include <stdint.h>
#include "modlar.h"

#define SAFETY_KUYRUK_DERINLIGI     8U
#define SAFETY_BEKLEME_MS           50U
#define SAFETY_BUTON_SEKME_MS       50U
#define SAFETY_EXTI_ONCELIK         6U      /* >= configLIBRARY_MAX_SYSCALL (5) */

/* 1: hareket serbest. Robotlar her adimda okur; yalnizca Safety yazar. */
extern volatile uint8_t g_motion_enable;

typedef struct
{
    uint8_t  estop;
    uint8_t  estop_kaynak;                  /* ESTOP_SRC_*                  */
    uint8_t  guvenli_mod;                   /* SAFE modda acildi            */
    uint8_t  son_sonuc;                     /* SYS_SONUC_* (regmap.h)       */
    uint8_t  depo_modu[HNG_DEPO_SAYISI];
    uint16_t caps_override[HNG_AZAMI_ROBOT];
    uint32_t estop_sayisi;
    uint32_t caps_red;
    uint32_t komut;                         /* islenen SafetyQueue komutu   */
    uint32_t kuyruk_dolu;                   /* safety_gonder basarisiz      */
} safety_ozet_t;

/* main'den, zamanlayicidan once: kuyruk, semafor, queue set, zamanlayici,
 * gorev, PC13 EXTI ve olcum pinleri. guvenli_mod: boot dongusu (SAFE). */
void safety_init(uint8_t guvenli_mod);

/* Bloklamaz (timeout 0). 1: kuyruga kondu. */
uint32_t safety_gonder(const safety_msg_t *m);

/* Anlik kopya (kritik bolumde). */
void safety_ozet(safety_ozet_t *o);

/* Robotlar: robot k'nin caps_override'i (16 bit okuma, atomik). */
uint16_t safety_caps_override(uint8_t k);

/* Robotlar: depo modlari (SysEvents bitlerinden). */
void safety_depo_modlari(uint8_t modlar[HNG_DEPO_SAYISI]);

/* Robotlar: hareket izni (motion_enable ve SysEvents ESTOP). */
uint32_t safety_hareket_izni(void);

#endif /* SAFETY_H */
