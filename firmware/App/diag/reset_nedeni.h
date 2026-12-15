/*
 * reset_nedeni.h - RCC_RSR bayraklarindan son reset nedeni
 *
 * LAST_RESET_CAUSE register'i (ICD) icin. Bayraklar RM0433 "RCC reset
 * status register (RCC_RSR)" bit konumlariyla burada tanimlidir; modul
 * donanima dokunmaz, PC'de test edilir. Firmware RSR'yi acilista bir kez
 * okur, sonra RMVF ile temizler (yoksa bayraklar resetler boyunca birikir).
 *
 * Bir reset birden fazla bayrak birakir: NRST pini her ic resette de
 * surulur, bu yuzden PINRSTF neredeyse her zaman 1'dir. Oncelik:
 * IWDG/WWDG > yazilim > guc acilisi/BOR > pin.
 * FAULT ayrimi RSR'den yapilamaz (fault isleyici yazilim reseti yapar):
 * reset_nedeni_kesinlestir .noinit fault kaydina bakarak SW yerine FAULT
 * yazar (F5).
 */
#ifndef RESET_NEDENI_H
#define RESET_NEDENI_H

#include <stdint.h>

#define RSR_BORRSTF         (1U << 21)
#define RSR_PINRSTF         (1U << 22)
#define RSR_PORRSTF         (1U << 23)
#define RSR_SFTRSTF         (1U << 24)
#define RSR_IWDG1RSTF       (1U << 26)
#define RSR_WWDG1RSTF       (1U << 28)

/* HNG_RESET_* degerlerinden birini dondurur. */
uint16_t reset_nedeni_coz(uint32_t rsr);

/* neden SW ise ve gecerli fault kaydinin tipi (FAULT_*) YOK / IWDG degilse
 * HNG_RESET_FAULT; aksi halde neden aynen. fault_tipi: kayit gecersizse
 * FAULT_YOK verilir. */
uint16_t reset_nedeni_kesinlestir(uint16_t neden, uint32_t fault_tipi);

#endif /* RESET_NEDENI_H */
