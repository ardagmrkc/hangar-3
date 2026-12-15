/*
 * robot_gorevi.h - Robot x16 gorevleri (oncelik 10, yigin 384 kelime)
 *
 * Her robot kendi gorevinde calisir: KIN_ADIM_MS (2 ms, 500 Hz; dokuman
 * 50 ms der) periyotlu kinematik adim (davranis.c) ve inbox (8 x 64 B).
 * Dokuman, tasarim kurali 2: bir sonraki adim sinirina kalan sure hesaplanir ve xQueueReceive(inbox, &m, kalan)
 * ile beklenir. Mesaj gelirse islenir, sure dolarsa adim atilir; periyot
 * kaymaz (drift yok).
 *
 * Hareket kurali (dokuman): SysEvents ESTOP biti kuruluysa ya da robotun
 * etkin yeteneklerinde MOVE yoksa hareket uygulanmaz. E-STOP mesaji robotu
 * adim sinirini beklemeden uyandirir: robot mesaji aldigi anda durur.
 *
 * Her 100 ms'de robot otobuse HEARTBEAT (DST 01) yazar.
 *
 * Butun 16 gorev her zaman olusturulur (filo 15-16 robot, F6'dan beri son
 * ucu servis robotu); filoda olmayan slotlar adim atmaz, yalnizca filo
 * neslinin degisimine bakar (RNG_SEED yazilinca filo yeniden uretilir).
 *
 * F4: TASK_ASSIGN (Dispatcher'dan, DST robot) davranis_mesaj ile islenir;
 * robot isi kabul eder ya da reddeder (TASK_ACK), is tablosundaki kendi
 * isini fencing (epoch) denetimiyle yazar. Filo yeniden uretilirken
 * gorevler durakta bekler (filo.h).
 *
 * F6: robot arizasi (COMM, MOTOR, BATARYA, TAKILI ya da onarim) ModbusSrv'den
 * robot_ariza_iste ile istenir; robot gorevi bir sonraki turunda kendi
 * baglaminda davranis_ariza'yi cagirir. COMM'da robot susar: heartbeat
 * gondermez, filo kaydini yazmaz (Dispatcher son bilinen kaydi gorur),
 * inbox'a gelen mesajlari atar. COMM ve TAKILI robot kendini toparlar,
 * MOTOR / BATARYA'yi (ve kalici COMM / TAKILI'yi) hatti dinleyen servis
 * robotlari onarir (davranis.h).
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
    uint32_t adim;          /* atilan adim (KIN_ADIM_MS)                  */
    uint32_t mesaj;         /* inbox'tan alinan mesaj                      */
    uint32_t estop;         /* E-STOP mesajiyla aninda durma               */
    uint32_t gorev;         /* islenen TASK_ASSIGN (F4)                    */
    uint32_t mod;           /* MODE_SET / CAPS_OVERRIDE uyandirmasi (F5)   */
    uint32_t durak;         /* filo yenilenirken beklenen periyot          */
    uint32_t hb_dusen;      /* BusQueue dolu: heartbeat atildi             */
    uint32_t gecikme;       /* adim siniri kacirildi, yeniden hizalandi   */
    uint32_t en_az_yigin;   /* kelime                                      */
    uint32_t sessiz_atilan; /* F6: COMM arizasinda atilan mesaj            */
    uint32_t dinlenen;      /* F6: HEARTBEAT / FAULT_REPORT / SERVIS       */
    uint32_t toparlama;     /* F6: kendini toparladi (davranistan kopya)   */
    uint32_t servis_ustlenme; /* F6 servis robotu                          */
    uint32_t servis_onarim; /* F6 servis robotu                            */
    uint32_t en_uzun_servis_ms; /* F6 servis robotu: talepten onarima, en uzun */
} robot_sayac_t;

extern robot_sayac_t g_robot_sayac[HNG_AZAMI_ROBOT];

/* 16 inbox'u ve gorevi statik olusturur; main'den, zamanlayicidan once,
 * filo_baslat'tan sonra. */
void robot_gorevleri_init(void);

/* BusRouter'dan. Bloklamaz. Dondurur: 1 kondu, 0 inbox dolu ya da k gecersiz. */
uint32_t robot_inbox_gonder(uint8_t k, const bus_mesaj_t *m);

/* F6 (ModbusSrv, yalnizca enjeksiyon acik derlemede): robot k'ye ariza
 * kodu (HNG_ARIZA_*, istege bagli | HNG_ARIZA_KALICI; 0: onar). Bloklamaz;
 * robot bir sonraki turunda uygular. 1: istek yazildi. */
uint32_t robot_ariza_iste(uint8_t k, uint8_t kod);

#endif /* ROBOT_GOREVI_H */
