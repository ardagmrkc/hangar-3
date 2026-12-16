/*
 * wcet.h - F8 olcume dayali WCET, kart tarafi (DWT CYCCNT + FreeRTOS izi)
 *
 * Saf mantik wcet_cekirdek.c'dedir; bu dosya:
 *  - DWT dongu sayacini acar (wcet_init, zamanlayicidan once),
 *  - gorevleri slotlara baglar (wcet_kaydet: vTaskSetTaskNumber(h, slot + 1);
 *    numara 0 olan gorev olculmez),
 *  - FreeRTOSConfig.h'deki iz makrolarinin cagirdigi wcet_iz_* fonksiyonlarini
 *    saglar (gorev degisimi ve hazir listesi; kesmeler maskeliyken calisir),
 *  - is sinirlari WCET_IS_BASLA / WCET_IS_BITIR (kisa kritik bolum),
 *  - BUDGET_OVERRUN / deadline kacirmayi log'a yazar (slot basina 1., 2., 4.,
 *    8. ... olayda; log seli olmaz),
 *  - Monitor'un 1 s turunda gorev yiginlarinin en az bos yerini olcer.
 *
 * Soguk cache (dokuman "Kotumser olcum kosullari"): HNG_WCET_SOGUK tanimliysa
 * (IAR "WCET" derlemesi) her isin basinda I-cache gecersiz kilinir ve
 * D-cache temizlenip gecersiz kilinir; bu islem C'ye sayilir (kotumser,
 * RTA ile tutarli: olculmeyen yuk kalmaz).
 */
#ifndef WCET_H
#define WCET_H

#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "wcet_cekirdek.h"

void wcet_init(void);
void wcet_kaydet(TaskHandle_t h, uint8_t slot);

void wcet_is_basla(uint8_t slot);
void wcet_is_bitir(uint8_t slot);

/* Calisan gorevin suren isi (tani): C (dongu), DWT ani, kesinti ve bekleme
 * sayisi; tek kritik bolumde okunur. */
typedef struct
{
    uint32_t c;
    uint32_t t;
    uint32_t kesinti;
    uint32_t bloke;
} wcet_anlik_t;
void wcet_anlik(wcet_anlik_t *a);

#define WCET_IS_BASLA(slot)     wcet_is_basla(slot)
#define WCET_IS_BITIR(slot)     wcet_is_bitir(slot)

/* Istatistikleri sifirlar (SYS_KOMUT_ZAMANLAMA_SIFIRLA; WCS kosusundan once). */
void wcet_sifirla(void);

/* Ozet (us); kisa kritik bolumde kopyalanir. */
void wcet_ozet_al(wcet_ozet_t *o);

/* Monitor (1 s): Tmr Svc'yi kaydeder (yalnizca zamanlayici basladiktan sonra
 * gecerli; IP-task ag_init'te, EMAC ag.c'de kaydedilir). */
void wcet_kutuphane_kaydet(void);

/* Monitor (1 s): gorev yiginlari (her turda 4 gorev, donusumlu) ve CPU yuku. */
void wcet_yigin_olc(void);
void wcet_cpu_bildir(uint16_t binde);

#endif /* WCET_H */
