/*
 * monitor.h - Monitor gorevi (F5): CPU yuku ve boot dongusu sayaci
 *
 * Oncelik 1, 1 s periyot. CPU yuku: FreeRTOS calisma suresi istatistigi
 * (sayac TIM2, 1 MHz; FreeRTOSConfig.h) ile IDLE gorevinin payi; binde
 * olarak CPU_LOAD_PERMILLE (input 8). 60 s basarili calismadan sonra boot
 * dongusu sayaci sifirlanir (wdg.h).
 */
#ifndef MONITOR_H
#define MONITOR_H

#include <stdint.h>

#define MONITOR_TUR_MS      1000U

typedef struct
{
    uint16_t cpu_binde;
    uint8_t  basari_bildirildi;
    uint32_t en_az_yigin;
} monitor_durumu_t;

extern volatile monitor_durumu_t g_monitor;

void monitor_init(void);

#endif /* MONITOR_H */
