/*
 * filo.h - robot tablosunun sahibi (firmware)
 *
 * Yazanlar:
 *  - Robot gorevi k: yalnizca kendi kaydini (filo_robot_yaz),
 *  - ModbusSrv: RNG_SEED yazilinca butun tabloyu (filo_yeniden_uret),
 *  - BusRouter: heartbeat zamanlarini; bunlar ayri dizidedir, robot kaydina
 *    dokunulmaz (iki gorev ayni kaydi yazmasin).
 * Okuyanlar (ModbusSrv, NetTx, robot gorevleri) her robotun kaydini kisa bir
 * kritik bolumde kopyalar (dokuman, tasarim kurali 6: "Robot tablosu
 * okumasi", < 1 us).
 *
 * Nesil: filo her uretildiginde artar. Robot gorevi kendi neslini tutar;
 * nesil degismisse eski kaydini yazmaz, yeni kaydi okuyup davranisini
 * yeniden baslatir.
 *
 * F4: filoyla birlikte paylasilan tablolar da (rezervasyon, ChargeSem /
 * DockSem, envanter, is ve siparis tablolari) yeni dunyaya kurulur. Bunu
 * bir robot adiminin ya da Dispatcher turunun ortasinda yapmak tutarsizlik
 * dogurur (ornegin eski dunyada alinmis DockSem yeni dunyada kaybolur).
 * Bu yuzden yeniden uretim bir "durak" bariyeriyle yapilir:
 *  1. ModbusSrv durak ister,
 *  2. 16 robot gorevi ve Dispatcher bir sonraki periyot basinda (adimlarin
 *     arasinda, kilit tutmadan) filo_durakta_mi() ile durur ve isaretler,
 *  3. hepsi durunca dunya sifirlanir, robot tablosu yazilir, nesil artar,
 *  4. durak kalkar; gorevler yeni nesli gorup kendilerini yeniden kurar.
 * Butun katilimcilar FILO_DURAK_BEKLEME_MS icinde durmazsa yeniden uretim
 * yapilmaz (eski filo surer, ModbusSrv sayar).
 */
#ifndef FILO_H
#define FILO_H

#include <stdint.h>
#include "robot.h"

/* Durak katilimcilari: robot gorevleri 0..15, Dispatcher 16, F8 yol
 * planlayici 17 (rezervasyon tablosunu okur). */
#define FILO_DURAK_DISPATCHER   HNG_AZAMI_ROBOT
#define FILO_DURAK_PLANLAYICI   (HNG_AZAMI_ROBOT + 1U)
#define FILO_KATILIMCI_SAYISI   (HNG_AZAMI_ROBOT + 2U)
#define FILO_DURAK_BEKLEME_MS   250U    /* en yavas katilimci (Dispatcher) ~50 ms'de durur */

/* Zamanlayicidan once, main'den. tohum 0 ise donanim RNG'den tohum alinir
 * (RNG once ag_init ile acilmis olmali). */
void filo_baslat(uint32_t tohum);

/* Calisirken filoyu ve dunyayi yeni tohumla yeniden uretir (tohum 0:
 * donanim RNG). Yalnizca ModbusSrv cagirir; en fazla FILO_DURAK_BEKLEME_MS
 * bekler (bkz. durak). Dondurur: 1 uretildi, 0 katilimcilar durmadi. */
uint32_t filo_yeniden_uret(uint32_t tohum);

/* Robot gorevi k (0..15) ya da Dispatcher (FILO_DURAK_DISPATCHER): her
 * periyot basinda, adim atmadan once. 1: durak istendi, bu periyotta
 * paylasilan tablolara dokunma (gelen mesaj atilir). */
uint32_t filo_durakta_mi(uint8_t katilimci);

/* Filonun anlik kopyasi; robot sayisini dondurur. Kopya tek nesildendir. */
uint8_t filo_kopyala(robot_t hedef[HNG_AZAMI_ROBOT]);

/* Filoyu ureten tohum (tekrar uretmek icin; Live Watch'ta da gorunur). */
uint32_t filo_tohumu(void);

/* Simdiki nesil (1'den baslar). */
uint32_t filo_nesli(void);

/* Robot gorevi k: kendi kaydini, neslini ve tohumu okur.
 * Dondurur: 1 robot filoda, 0 slot bos (k >= robot sayisi). */
uint32_t filo_robot_al(uint8_t k, robot_t *r, uint32_t *nesil, uint32_t *tohum);

/* Robot gorevi k: guncel kaydini yazar. nesil o arada degistiyse (filo
 * yeniden uretildiyse) yazmaz. */
void filo_robot_yaz(uint8_t k, const robot_t *r, uint32_t nesil);

/* BusRouter: robotlarin depolari (DST FA/FB/FC teslimi icin); robot
 * sayisini dondurur. */
uint8_t filo_depolari(uint8_t depolar[HNG_AZAMI_ROBOT]);

/* BusRouter (F6): robotlarin tipleri (dinleyici servis robotlari icin);
 * robot sayisini dondurur. */
uint8_t filo_tipleri(uint8_t tipler[HNG_AZAMI_ROBOT]);

/* BusRouter: robot k'nin heartbeat'i geldi. */
void filo_hb_kaydet(uint8_t k);

/* Son heartbeat'ten beri gecen sure (ms, 0xFFFF'te doyar). Filo yeniden
 * uretilince sifirdan sayar; filoda olmayan slot icin 0. */
uint16_t filo_hb_yasi(uint8_t k);

#endif /* FILO_H */
