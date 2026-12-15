/*
 * yol.h - harita grafi uzerinde BFS yol planlama
 *
 * Kaynak: tasarim dokumani "Hareket modeli": yol planlama hucre grafi
 * uzerinde BFS ile yapilir; dugum sayisi sinirli oldugu icin en kotu durum
 * suresi de sinirlidir. F4 haritasinda 384 dugum (dis halka dahil) ve
 * dugum basina en fazla 4 kenar vardir: bir arama en fazla 384 dugumu
 * kuyruga alir, 1536 kenara bakar.
 *
 * Yer robotu raflardan gecemez; drone (ucan) raflarin ustunden gecer. Ikisi
 * de depo duvarlarini yalnizca gecitlerden asar (harita.h).
 *
 * Calisma alani (onceki + kuyruk, 2 x 384 x 2 bayt) cagirandan gelir:
 * robot gorevinin yigini kucuktur, alan robotun baglaminda durur.
 */
#ifndef YOL_H
#define YOL_H

#include <stdint.h>
#include "harita.h"

/* Bir yoldaki en fazla dugum. F4 haritasinda en uzun en kisa yol bunun
 * altindadir (test_yol butun ciftlerde denetler). */
#define YOL_AZAMI_BOY       128U

typedef struct
{
    dugum_t onceki[HRT_DUGUM_SAYISI];
    dugum_t kuyruk[HRT_DUGUM_SAYISI];
} yol_calisma_t;

/* bas'tan son'a en kisa yol (BFS). yol[0] = bas, yol[n-1] = son.
 * Dondurur: dugum sayisi n (bas == son ise 1); yol yoksa, son gecilemezse
 * ya da yol YOL_AZAMI_BOY'dan uzunsa 0.
 * engel: NULL ya da HRT_DUGUM_SAYISI baytlik dizi; engel[d] != 0 olan
 * dugumden gecilmez (bas haric; son engelliyse yol yoktur). Komsu sirasi
 * sabittir (+x, -x, +y, -y), ayni girdiye hep ayni yol doner. */
uint16_t yol_bul(dugum_t bas, dugum_t son, uint8_t ucan, const uint8_t *engel,
                 yol_calisma_t *c, dugum_t yol[YOL_AZAMI_BOY]);

/* F8: tek aramadan birden cok hedef. yol_agac bas'tan butun ulasilabilir
 * dugumlere en kisa yol agacini kurar (c->onceki; engel yol_bul'daki
 * gibi). yol_cikar o agactan bas..son yolunu yazar; yol_bul(bas, son)
 * ile ayni yolu verir (BFS kesfi ve komsu sirasi ayni). Dondurur: dugum
 * sayisi; son ulasilamazsa ya da yol YOL_AZAMI_BOY'a sigmazsa 0. Yanasma
 * secimi (hedefin dort komsusu) boylece tek aramayla yapilir. */
void yol_agac(dugum_t bas, uint8_t ucan, const uint8_t *engel, yol_calisma_t *c);
uint16_t yol_cikar(const yol_calisma_t *c, dugum_t bas, dugum_t son,
                   dugum_t yol[YOL_AZAMI_BOY]);

/* yol_en_yakin icin isaretler */
#define YOL_ISARET_ENGEL    0x01U   /* gecilmez (baska robotun hucresi)  */
#define YOL_ISARET_YASAK    0x02U   /* gecilir ama orada durulmaz        */

/* bas'tan, engelli olmayan hucrelerden gecerek yasak olmayan en yakin
 * hucreye (bas haric) en kisa yol. isaret: HRT_DUGUM_SAYISI bayt.
 * Dondurur: dugum sayisi (>= 2); yoksa 0. */
uint16_t yol_en_yakin(dugum_t bas, uint8_t ucan, const uint8_t *isaret,
                      yol_calisma_t *c, dugum_t yol[YOL_AZAMI_BOY]);

#endif /* YOL_H */
