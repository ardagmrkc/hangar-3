#ifndef SYSTEM_CLOCK_H
#define SYSTEM_CLOCK_H

#include <stdint.h>

/* Saat agaci (system_clock_config() sonrasi):
 *   SYSCLK / CPU (Cortex-M7)        = 480 MHz
 *   HCLK (AXI / AHB1..4)            = 240 MHz
 *   APB1, APB2, APB3, APB4 (PCLKx)  = 120 MHz
 *   APB1/APB2 zamanlayici saati     = 240 MHz  (APB boleni != 1 -> 2 x PCLK)
 */
#define SYSCLK_HZ        480000000UL
#define HCLK_HZ          240000000UL
#define APB1_TIM_HZ      240000000UL

/* PLL1'i besleyen kaynak. Normalde HSE (ST-LINK'in 8 MHz MCO cikisi) kullanilir;
 * HSE belli bir surede hazir olmazsa HSI (64 MHz) yedegine gecilir. Her iki
 * durumda da SYSCLK = 480 MHz olur. */
typedef enum
{
    SAAT_KAYNAGI_HSE = 0,
    SAAT_KAYNAGI_HSI = 1
} saat_kaynagi_t;

/* LDO + VOS0 + PLL1 ile cekirdegi 480 MHz'e cikarir. Kullanilan kaynagi dondurur. */
/* Acilista olculen HSE frekansi (Hz, HSI'ya karsi ~%1 dogrulukla); HSE hic
 * gelmediyse 0. 4,5..5,5 MHz disindaysa HSI kullanilir (system_clock.c). */
extern volatile uint32_t g_hse_olculen_hz;

saat_kaynagi_t system_clock_config(void);

/* PC9 (MCO2) pininden SYSCLK / 15 = 32 MHz cikarir: osiloskopla 32 MHz
 * olculuyorsa cekirdek gercekten 480 MHz'de calisiyordur. */
void system_clock_mco2_enable(void);

#endif /* SYSTEM_CLOCK_H */
