/*
 * harita.h - F4 dunya modeli: uc bitisik depo, duvarlar, gecitler, raflar
 *
 * Tasarim dokumanindaki 6 x 6 hucrelik (4 m) ayri depolar ve y = -4000'deki
 * transfer koridoru F4'te asagidaki haritayla degistirildi (README, "F4:
 * dunya modeli"):
 *
 *  - Uc depo yan yana: A (sol) x 0..25 m, B (orta) 25..50 m, C (sag)
 *    50..75 m; hepsi y 0..25 m. Hucre 2500 mm, depo basina 10 x 10 hucre.
 *  - Depolar arasinda duvar vardir. A|B duvarinda 3, B|C duvarinda 2 gecit
 *    (acik satir) bulunur; baska yerden gecilmez.
 *  - Depolarin ici raflardan bir labirenttir (sabit, harita.c'deki metin).
 *  - Dis halkada kapilar: uc GIRIS (A'nin sol duvarinda satir 2, 5 ve 8;
 *    urunler buradan gelir, kapi basina ENV_GIRIS_KAPASITE urun bekler) ve
 *    TESLIM (C'nin alt duvari, iki yuva; YUKLEYICI'ler burada durur).
 *
 * Dugumler: dis halka dahil 32 x 12 = 384 hucre. sutun -1..30, satir -1..10;
 * dugum = (satir + 1) * 32 + (sutun + 1). Hucre merkezi
 * x = sutun * 2500 + 1250, y = satir * 2500 + 1250 (dis halka x ya da y < 0
 * ya da > 25 m'dir). y yukari dogru artar: satir 0 deponun alt kenaridir.
 *
 * Modul saf C'dir (donanim, FreeRTOS yok); firmware, PC simulatoru, host
 * testleri ve GUI ayni haritayi kullanir (GUI: Hangar.Core/Harita.cs, esitligi
 * IcdUyumTestleri denetler). Tablolar harita_baslat() ile bir kez kurulur;
 * sonra yalnizca okunur (gorevler arasi kilit gerekmez).
 */
#ifndef HARITA_H
#define HARITA_H

#include <stdint.h>
#include "robot.h"

#define HRT_HUCRE_MM            2500
#define HRT_DEPO_KENAR          10      /* hucre */
#define HRT_DEPO_MM             (HRT_DEPO_KENAR * HRT_HUCRE_MM)    /* 25000 */
#define HRT_SUTUN               30      /* uc depo yan yana */
#define HRT_SATIR               10
#define HRT_GSUTUN              32U     /* dis halka dahil */
#define HRT_GSATIR              12U
#define HRT_DUGUM_SAYISI        (HRT_GSUTUN * HRT_GSATIR)           /* 384 */
#define HRT_YOK                 0xFFFFU

typedef uint16_t dugum_t;

/* Hucre turleri */
#define HRT_DIS                 0U      /* depo disi / dis duvar: gecilmez     */
#define HRT_KORIDOR             1U
#define HRT_RAF                 2U      /* urun durur; yer robotu gecemez      */
#define HRT_SARJ                3U      /* sarj istasyonu (depo basina 2)      */
#define HRT_PARK                4U      /* bos robotun bekledigi yer           */
#define HRT_KONTROL             5U      /* kontrol istasyonu: KONTROL robotu   */
#define HRT_IADE                6U      /* iade rafi: bozuk urunler            */
#define HRT_RAMPA               7U      /* teslim icin birakma hucresi         */
#define HRT_GIRIS               8U      /* urunlerin geldigi kapi (dis halka)  */
#define HRT_TESLIM              9U      /* teslim yeri / YUKLEYICI (dis halka) */
#define HRT_BLOK                10U     /* blok: gecilmez, urun konmaz         */

#define HRT_SARJ_DEPO_BASINA    2U
#define HRT_RAMPA_SAYISI        2U
#define HRT_GIRIS_SAYISI        3U      /* A'nin sol duvari, satir 2 / 5 / 8 */
#define HRT_RAF_AZAMI           128U
#define HRT_PARK_AZAMI          24U
#define HRT_GECIT_AB_SAYISI     3U
#define HRT_GECIT_BC_SAYISI     2U

/* Tablolari kurar; idempotent. Baska fonksiyonlardan once (main / test). */
void harita_baslat(void);

/* (sutun, satir) -> dugum; -1..30 / -1..10 disinda HRT_YOK. */
dugum_t harita_dugum(int32_t sutun, int32_t satir);
int32_t harita_sutun(dugum_t d);
int32_t harita_satir(dugum_t d);

/* Hucre turu; gecersiz dugumde HRT_DIS. */
uint8_t harita_tur(dugum_t d);

/* Hucrenin deposu (HNG_DEPO_*): GIRIS A'ya, TESLIM C'ye sayilir. Dis halkanin
 * geri kalani ve gecersiz dugum icin HNG_DEPO_SAYISI. */
uint8_t harita_depo(dugum_t d);

/* Hucre merkezi (z = 0). Gecersiz dugumde (0, 0, 0). */
pos_t harita_merkez(dugum_t d);

/* Konumun bulundugu hucre (z dikkate alinmaz); haritanin disinda HRT_YOK. */
dugum_t harita_konumdan(pos_t p);

/* Yer robotu: KORIDOR, SARJ, PARK, RAMPA, GIRIS gecilir.
 * Ucan robot (drone, raflarin ustunden): depolarin icindeki her hucre. */
uint8_t harita_gecilir(dugum_t d, uint8_t ucan);

/* Gecilebilir komsular, sabit sirayla (+x, -x, +y, -y); depo duvarlari
 * (gecitler disinda) ve dis duvar kesilir. Dondurur: komsu sayisi (0..4). */
uint8_t harita_komsular(dugum_t d, uint8_t ucan, dugum_t komsu[4]);

/* Iki komsu hucre arasinda gecis var mi (duvar yok). Komsu degilse 0. */
uint8_t harita_gecis_var(dugum_t a, dugum_t b);

/* Raf hucresinin seviyesi (mm): 0, 1500, 3000, 4500. Raf degilse 0. */
int32_t harita_raf_z(dugum_t d);

/* Bir hucreye yanasma yeri: gecilemeyen hucre (RAF, IADE, KONTROL, TESLIM)
 * icin bitisik gecilebilir hucre (once KORIDOR); gecilebilir hucre icin
 * kendisi. Yoksa HRT_YOK. */
dugum_t harita_erisim(dugum_t d);

/* Ozel noktalar */
uint8_t harita_raf_sayisi(void);
dugum_t harita_raf(uint8_t i);
uint8_t harita_raf_indeksi(dugum_t d);          /* raf degilse 0xFF */
dugum_t harita_sarj(uint8_t depo, uint8_t i);   /* i < HRT_SARJ_DEPO_BASINA */
uint8_t harita_park_sayisi(void);
dugum_t harita_park(uint8_t i);
/* F6: depo basina bir servis robotu park yeri (deponun en ust siradaki son
 * park yeri); baska robot oraya park etmez. */
dugum_t harita_servis_parki(uint8_t depo);      /* depo < HNG_DEPO_SAYISI */
uint8_t harita_servis_parki_mi(dugum_t d);
dugum_t harita_kontrol(void);
dugum_t harita_iade(void);
dugum_t harita_giris(uint8_t i);                /* i < HRT_GIRIS_SAYISI; degilse HRT_YOK */
uint8_t harita_giris_indeksi(dugum_t d);        /* GIRIS degilse 0xFF */
dugum_t harita_rampa(uint8_t i);                /* i < HRT_RAMPA_SAYISI */
dugum_t harita_teslim(uint8_t i);               /* rampa i'nin altindaki yuva */

/* Gecit satirlari (GUI ve testler icin). */
int32_t harita_gecit_ab(uint8_t i);             /* i < HRT_GECIT_AB_SAYISI */
int32_t harita_gecit_bc(uint8_t i);             /* i < HRT_GECIT_BC_SAYISI */

/* Iki hucre arasi Manhattan uzakligi (mm); gecersizde 0x7FFFFFFF. */
int32_t harita_uzaklik_mm(dugum_t a, dugum_t b);

#endif /* HARITA_H */
