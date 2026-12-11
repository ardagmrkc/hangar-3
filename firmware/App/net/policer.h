/*
 * policer.h - giris polislemesi icin jeton kovasi (token bucket)
 *
 * HNG-T-04: "Giris trafigi <= 1000 Ethernet paketi/s ve <= 100 Modbus
 * istegi/s ile sinirlanir; fazlasi dusurulur ve sayilir." Ag kaynakli
 * gorevlerin RTA'si ancak giris hizi sinirliysa gecerlidir (dokuman, not 5).
 *
 * Kova 'oran_hz' hizinda dolar ve en fazla 'kapasite' jeton tutar; her istek
 * bir jeton harcar. Uzun vadede gecen istek orani 'oran_hz'yi asamaz, kisa
 * bir patlamada en fazla 'kapasite' kadar istek ust uste gecebilir.
 * Zaman milisaniye cinsinden disaridan verilir (PC'de test edilebilir);
 * 32 bit sayacin tasmasi dogru islenir.
 */
#ifndef POLICER_H
#define POLICER_H

#include <stdint.h>

#define KOVA_ORAN_AZAMI         10000U      /* jeton/s           */
#define KOVA_KAPASITE_AZAMI     100000U     /* jeton             */

typedef struct
{
    uint32_t milijeton;     /* 1 jeton = 1000 milijeton                 */
    uint32_t son_ms;        /* son guncelleme zamani                    */
    uint32_t oran_hz;       /* saniyede eklenen jeton = ms'de milijeton */
    uint32_t kapasite;      /* jeton                                    */
    uint32_t dusurulen;     /* reddedilen istek sayisi (tasarak sayar)  */
} kova_t;

/* Kova dolu baslar. oran_hz 1..KOVA_ORAN_AZAMI, kapasite 1..KOVA_KAPASITE_AZAMI
 * araliginin disindaki degerler en yakin sinira cekilir. */
void kova_baslat(kova_t *k, uint32_t oran_hz, uint32_t kapasite, uint32_t simdi_ms);

/* Jeton varsa harcar ve 1 doner; yoksa 'dusurulen'i artirir ve 0 doner. */
int kova_izin(kova_t *k, uint32_t simdi_ms);

#endif /* POLICER_H */
