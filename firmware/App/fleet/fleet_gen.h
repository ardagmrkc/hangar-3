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

/* Filoyu robotlar[0 .. adet-1]'e yazar ve adedi (15..16) dondurur:
 * 12-13 isletme robotu + HNG_SERVIS_ROBOT_SAYISI servis robotu (F6).
 * Kalan kayitlar sifirlanir. Kurallar (F4 haritasi, bkz. harita.h):
 *  - 3 TASIYICI; 2 YUKLEYICI (teslim yerinin iki yuvasinda); 1 KONTROL
 *    (kontrol istasyonunda); GEZGIN, AGIR, HAZMAT, SAYIM'dan birer tane,
 *  - kalanlar rastgele hareketli tipte (TASIYICI iki kat olasi; GEZGIN,
 *    AGIR, HAZMAT, SAYIM),
 *  - hareketli robotlar rastgele, birbirinden farkli koridor hucrelerinin
 *    merkezinde (z = 0), batarya %60-100; sabit robotlar %100,
 *  - depo bulunulan hucreden gelir, kimlikler 0x10'dan sirali, durum IDLE,
 *  - F6: son uc kimlik SERVIS, depo basina bir tane servis parkinda
 *    (harita_servis_parki), batarya %100; is almaz. */
uint8_t filo_uret(uint32_t tohum, robot_t robotlar[HNG_AZAMI_ROBOT]);

#endif /* FLEET_GEN_H */
