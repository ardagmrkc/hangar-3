/*
 * zaman.h - TIM2: 1 MHz serbest sayac (F5)
 *
 * Log kayitlarinin ts_us alani, FreeRTOS calisma suresi istatistigi (CPU
 * yuku, Monitor) ve WdgMgr'in aclik denetcisi (TIM2 CC1 kesmesi, 50 ms)
 * ayni sayaci kullanir. TIM2 32 bittir: 1 MHz'de ~71,6 dakikada bir tasar;
 * farklar uint32_t ile hesaplanir.
 *
 * APB1 zamanlayici saati 240 MHz (system_clock.c: D2PPRE1 /2, TIMPRE 0):
 * PSC = 239.
 */
#ifndef ZAMAN_H
#define ZAMAN_H

#include <stdint.h>

#define ZAMAN_APB1_TIM_HZ   240000000UL
#define ZAMAN_HZ            1000000UL

/* main'den, zamanlayicidan once. Idempotent. */
void zaman_baslat(void);

/* Anlik sayac (us). */
uint32_t zaman_us(void);

#endif /* ZAMAN_H */
