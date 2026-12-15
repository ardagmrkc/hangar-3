/*
 * plan_is.h - F8: robotun yol planlama isi (istek, sonuc, asamalar)
 *
 * Robot kontrol adimi (2 ms) BFS yapmaz: yol gerektiginde planlayiciya
 * istek birakir, planlayici (planlayici.h) isi kendi gorevinde yapar ve
 * sonucu ayni yuvaya yazar. Bu modul isin kendisidir: hedef secimi (yanasma)
 * ve yol, her asamada EN FAZLA BIR arama yapan bir durum makinesi olarak.
 * Planlayici cercevesi arama sayisiyla (b) sinirlidir; bir is (en cok 2
 * arama) gerekirse iki cerceveye bolunur.
 *
 * Robotlar birbirinin uzerinden gecer (hucre rezervasyonu yolda kimseyi
 * bekletmez; README "Hareket modeli"): yol yalnizca sabit haritaya baglidir,
 * is paylasilan duruma bakmaz ve hicbir sey yazmaz. Robotun durumunu (hedef,
 * yol) robot sonucu alirken kendisi gunceller (tek yazar).
 *
 * Yuva (plan_yuva_t), robot basina bir tane, tek yazan / tek okuyan:
 *   BOS   -> ISTEK : robot (istek alanlarini yazip bariyerden sonra)
 *   ISTEK -> HAZIR : planlayici (sonuc ve yol tamponunu yazip bariyerden sonra)
 *   HAZIR -> BOS   : robot (sonucu okuyup bariyerden sonra)
 * Yol tamponu ciftir: planlayici istekte adi gecen tampona (robotun
 * kullanmadigi) yazar, robot sonucu alinca tamponunu degistirir (kopya yok).
 * Her istegin sira numarasi vardir; robot yalnizca bekledigi son istegin
 * sonucunu alir, digerlerini atar ve sayar (bayat: arada program degisti).
 *
 * Modul donanimdan bagimsizdir (PC'de test edilir).
 */
#ifndef PLAN_IS_H
#define PLAN_IS_H

#include <stdint.h>
#include "yol.h"

/* Istek turleri */
#define PLAN_GIT        1U  /* GIT basladi: hedef secimi (yanasma) + yol;
                             * yol yoksa robot isi YOL_YOK ile birakir     */
#define PLAN_YOL        2U  /* git_hedef'e yol (hedef degisti: rampa yuvasi) */

/* Yuva durumu */
#define PLAN_BOS        0U
#define PLAN_ISTEK      1U
#define PLAN_HAZIR      2U

/* Bir isteki en cok arama: yanasma 1 (komsularin hepsine tek agac) + yol 1. */
#define PLAN_IS_AZAMI_BFS   2U

/* Davranisla ortak yerler (davranis.h DV_YER_* ile ayni degerler) */
#define PLAN_YER_RAMPA  3U
#define PLAN_YER_YANAS  5U

typedef struct
{
    uint8_t  tur;           /* PLAN_GIT / PLAN_YOL                         */
    uint8_t  robot;         /* robot kimligi                               */
    uint8_t  ucan;
    uint8_t  op_yer;        /* GIT: DV_YER_* (0: yok)                      */
    dugum_t  bas;           /* robotun hucresi                             */
    dugum_t  git_hedef;     /* robotun simdiki hedefi                      */
    dugum_t  op_dugum;      /* GIT: islemin hedef hucresi                  */
    uint8_t  rampa;         /* op_yer RAMPA: gidilecek rampa yuvasi        */
    uint8_t  tampon;        /* sonucun yazilacagi yol tamponu (0 / 1)      */
    uint16_t sira;          /* robotun istek numarasi                      */
    uint16_t rsv;
    uint32_t an;            /* istek ani (bfs_olcum_an)                    */
} plan_istek_t;

typedef struct
{
    uint16_t sira;          /* istegin sira numarasi                       */
    uint16_t yol_boyu;      /* 0: yol yok                                  */
    dugum_t  git_hedef;     /* GIT: secilen hedef                          */
    uint8_t  bfs;           /* istekte yapilan arama                       */
    uint8_t  rsv;
} plan_sonuc_t;

/* Planlayicinin isteki ara durumu (yalnizca planlayici) */
typedef struct
{
    uint8_t  asama;         /* 0: baslamadi                                */
    uint8_t  bfs;
    dugum_t  hedef;
    uint16_t yol_boyu;
    uint16_t rsv;
} plan_is_t;

typedef struct
{
    volatile uint8_t durum; /* PLAN_BOS / PLAN_ISTEK / PLAN_HAZIR          */
    uint8_t      rsv[3];
    plan_istek_t istek;     /* robot yazar (BOS iken)                      */
    plan_sonuc_t sonuc;     /* planlayici yazar (ISTEK iken)               */
    plan_is_t    is;        /* planlayici                                  */
    uint32_t     bayat;     /* robot yazar: atilan sonuc                   */
    dugum_t      yol[2][YOL_AZAMI_BOY];
} plan_yuva_t;

/* Planlayicinin calisma alani (tek; isler sirayla yurur) */
typedef struct
{
    yol_calisma_t c;
} plan_calisma_t;

/* Yuvadaki istegin bir asamasini yurutur (en fazla bir arama; y->is.bfs
 * artar). Is bitince sonucu y->sonuc'a ve yolu y->yol[istek.tampon]'a
 * yazar, 1 dondurur (durumu planlayici degistirir). */
uint32_t plan_is_adim(plan_yuva_t *y, plan_calisma_t *c);

#endif /* PLAN_IS_H */
