/*
 * fleet_gen.h - acilista rastgele filo uretimi (HNG-F-01)
 *
 * "Acilista 3 depoya dagitilmis 12-16 robotluk rastgele filo uretilir;
 *  seed arayuzden sabitlenebilir." Ayni tohum her zaman ayni filoyu verir
 * (testler ve HIL-01 tekrarlanabilir olsun diye). Tohum 0 ise cagiran
 * donanim RNG'den bir tohum secer; bu modul donanima dokunmaz.
 */
#ifndef FLEET_GEN_H
#define FLEET_GEN_H

#include <stdint.h>
#include "robot.h"

/* Tipin fabrika yetenekleri (dokuman "Robot tipleri" tablosu).
 * Gecersiz tip icin 0 doner. */
uint16_t filo_tip_yetenekleri(uint8_t tip);

/* Filoyu robotlar[0 .. adet-1]'e yazar ve adedi (12..16) dondurur.
 * Kalan kayitlar sifirlanir. Kurallar:
 *  - her depoda en az bir TASIYICI ve bir YUKLEYICI vardir,
 *  - GEZGIN, AGIR, HAZMAT, SAYIM ve KONTROL tiplerinden en az birer tane,
 *  - kalanlar rastgele tip ve depoda,
 *  - kimlikler 0x10'dan baslayarak sirali, her robot deposunun farkli bir
 *    hucresinin merkezinde (z = 0), batarya %60-100, durum IDLE. */
uint8_t filo_uret(uint32_t tohum, robot_t robotlar[HNG_AZAMI_ROBOT]);

#endif /* FLEET_GEN_H */
