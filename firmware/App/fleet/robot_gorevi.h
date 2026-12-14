/*
 * robot_gorevi.h - Robot x16 gorevleri (oncelik 4, yigin 384 kelime)
 *
 * Her robot kendi gorevinde calisir: 50 ms periyotlu kinematik adim
 * (davranis.c) ve inbox (8 x 64 B). Dokuman, tasarim kurali 2: bir sonraki
 * 50 ms sinirina kalan sure hesaplanir ve xQueueReceive(inbox, &m, kalan)
 * ile beklenir. Mesaj gelirse islenir, sure dolarsa adim atilir; periyot
 * kaymaz (drift yok).
 *
 * Hareket kurali (dokuman): SysEvents ESTOP biti kuruluysa ya da robotun
 * etkin yeteneklerinde MOVE yoksa hareket uygulanmaz. E-STOP mesaji robotu
 * 50 ms sinirini beklemeden uyandirir: robot mesaji aldigi anda durur.
 *
 * Her 100 ms'de robot otobuse HEARTBEAT (DST 01) yazar.
 *
 * Butun 16 gorev her zaman olusturulur (filo 12-16 robot); filoda olmayan
 * slotlar adim atmaz, yalnizca filo neslinin degisimine bakar (RNG_SEED
 * yazilinca filo yeniden uretilir).
 *
 * F4: TASK_ASSIGN (Dispatcher'dan, DST robot) davranis_mesaj ile islenir;
 * robot isi kabul eder ya da reddeder (TASK_ACK), is tablosundaki kendi
 * isini fencing (epoch) denetimiyle yazar. Filo yeniden uretilirken
 * gorevler durakta bekler (filo.h).
 */
#ifndef ROBOT_GOREVI_H
#define ROBOT_GOREVI_H

#include <stdint.h>
#include "robot.h"
#include "bus.h"

#define ROBOT_INBOX_DERINLIGI   8U

/* Debugger'da (Live Watch) izlemek icin. Robot k yalnizca kendi satirini yazar. */
typedef struct
{
    uint32_t adim;          /* atilan 50 ms adimi                          */
    uint32_t mesaj;         /* inbox'tan alinan mesaj                      */
    uint32_t estop;         /* E-STOP mesajiyla aninda durma               */
    uint32_t gorev;         /* islenen TASK_ASSIGN (F4)                    */
    uint32_t mod;           /* MODE_SET / CAPS_OVERRIDE uyandirmasi (F5)   */
    uint32_t durak;         /* filo yenilenirken beklenen periyot          */
    uint32_t hb_dusen;      /* BusQueue dolu: heartbeat atildi             */
    uint32_t gecikme;       /* adim siniri kacirildi, yeniden hizalandi   */
    uint32_t en_az_yigin;   /* kelime                                      */
} robot_sayac_t;

extern robot_sayac_t g_robot_sayac[HNG_AZAMI_ROBOT];

/* 16 inbox'u ve gorevi statik olusturur; main'den, zamanlayicidan once,
 * filo_baslat'tan sonra. */
void robot_gorevleri_init(void);

/* BusRouter'dan. Bloklamaz. Dondurur: 1 kondu, 0 inbox dolu ya da k gecersiz. */
uint32_t robot_inbox_gonder(uint8_t k, const bus_mesaj_t *m);

#endif /* ROBOT_GOREVI_H */
