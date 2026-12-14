/*
 * davranis.h - robot davranisi (F4: is yurutme, rezervasyon, sarj, park)
 *
 * Robot Dispatcher'dan TASK_ASSIGN alir (davranis_mesaj), isi bir islem
 * programina cevirir ve 50 ms'lik adimlarla yurutur (davranis_adim). Isi
 * yoksa kendi bakar: batarya azsa sarja (ChargeSem), degilse park yerine
 * gider.
 *
 * Kurallar (tasarim dokumani "Hareket modeli", "Kilitlenme turleri"):
 *  - 50 ms adim, trapez profil, a_max 1000 mm/s^2, tipin v_max'i,
 *  - robot bir hucreye girmeden once onu rezerve eder (rezervasyon.h);
 *    onundeki duz parcadan en fazla DV_ONDEN_AYIR hucreyi tek seferde alir,
 *    gectigi hucreleri birakir,
 *  - raf ya da istasyon gibi gecilemeyen hedefe, bos koridor komsularindan
 *    yolu en kisa olanindan yanasir,
 *  - rezervasyon 2 s alinamazsa baska robotlarin hucrelerini engel sayip
 *    yeniden planlar; karsilikli bekleme (dongu) varsa sira kimlige gore
 *    gelir: once dongudeki en buyuk kimlik cevre yol arar, yoksa digerinin
 *    yolu uzerinde olmayan en yakin bos hucreye geri cekilir ve rastgele
 *    1-3 s bekler (dusuk kimlik once gecer); o sikismissa sira bir
 *    kucugune gecer,
 *  - TRANSFER'de rampa yuvasi (DockSem) rampaya DV_RAMPA_AYIR_HUCRE hucre
 *    kala ayrilir; yuva yoksa robot rampa hucresine girmeden bekler,
 *  - batarya %30'un altindaki bos robot sarja gider; her depoda 2 istasyon
 *    (ChargeSem), istasyon yoksa bekler,
 *  - park ve sarj yerleri ceptir (harita.c): bekleyen robot yol kesmez,
 *  - DETECT ya da COUNT yetenegi olan robot gectigi her hucrede yanindaki
 *    raflari tarar; bozuk urun gorurse envantere bildirir (INVENTORY),
 *  - urunu aldiktan sonra robot isi birakmaz (urun yolda kalmasin): yol
 *    zaman asimi yalnizca urun alinmadan once isi basarisiz yapar,
 *  - Dispatcher isin birakilmasini isterse (preemption, davranis_askiya_iste)
 *    robot urunu almadiysa bir sonraki guvenli noktada (hucre merkezi, yer
 *    robotunda catal asagida, GIT arasi ya da islem baslamadan) isi birakir
 *    ve bos kalir; urunu aldiysa istegi geri cevirir,
 *  - hareket ancak hareket izni (E-STOP yok) VE efektif MOVE yetenegi
 *    varken uygulanir,
 *  - F5 depo modlari (davranis_depo_modlari): efektif yetenek isin
 *    istedigini artik vermiyorsa (mod ya da CAPS_OVERRIDE) urun alinmadan
 *    once is guvenli noktada IS_SONUC_MOD ile birakilir (Dispatcher deneme
 *    saymadan yeniden kuyruga koyar). YANGIN'daki depoda tasiyici (CARRY
 *    tipi) urunu tasiyorsa bulundugu hucreye birakir (env_yere_birak) ve
 *    tahliye noktasina (dis kapi, GIRIS) gider; hicbir depoda YANGIN
 *    kalmayinca normal davranisa doner. SIZINTI ve BAKIM'da MOVE yoktur:
 *    robot yerinde durur, isini (ve urununu) korur.
 *
 * Modul donanimdan bagimsizdir: firmware'de robot gorevi, PC'de simulator
 * ve host testleri ayni kodu calistirir. Paylasilan tablolara (is tablosu,
 * rezervasyon, envanter) yalnizca kilitli fonksiyonlarla erisir; mesajlari
 * bus_gonder ile (bloklamadan) yollar.
 */
#ifndef DAVRANIS_H
#define DAVRANIS_H

#include <stdint.h>
#include "robot.h"
#include "kinematik.h"
#include "yol.h"
#include "bus.h"

#define DV_PROGRAM_AZAMI        10U
#define DV_DUSUK_BATARYA        20U     /* dokuman: altinda is verilmez (pay)  */
#define DV_SARJ_ESIGI           30U     /* %; altindaki bos robot sarja gider  */
#define DV_MESAFE_BASINA_YUZDE  30000U  /* mm: her 30 m'de batarya %1 duser    */
#define DV_SARJ_MS_YUZDE        200U    /* sarjda her 200 ms'de %1             */
#define DV_PARK_BEKLEME_MS      1000U   /* bos kalinca parka gitmeden once     */
#define DV_YENIDEN_PLAN_MS      2000U   /* dokuman: 2 s bekle, yeniden planla  */
#define DV_YOL_ZAMAN_ASIMI_MS   120000U /* urun alinmadan once en fazla        */
/* F5 tahliye: cikis tek hucre (dis kapi). Birden cok robot ayni anda
 * tahliye olurken ilk varan kapiyi tutar; digerlerinin yolu tikanir. Toplam
 * bu kadar tikali bekleyen robot oldugu yerde durur (README, sadelestirme). */
#define DV_TAHLIYE_BEKLEME_MS   10000U
#define DV_GERI_CEKIL_MS        15000U  /* dongu olmasa da bu kadar tikaliysa yol ac */
#define DV_ONDEN_AYIR           3U      /* bir seferde onden ayrilan en fazla hucre */
#define DV_RAMPA_AYIR_HUCRE     3U      /* TRANSFER: rampa yuvasi son 3 hucrede ayrilir */
#define DV_UCUS_Z_MM            6000    /* drone raflarin ustunden gecer       */
#define DV_INSPECT_MS           2000U
#define DV_COUNT_MS             1000U
#define DV_YUKLEME_Z_MM         1500

/* Tip parametreleri (dokuman "Robot tipleri"; z hizlari dokumanda yok). */
typedef struct
{
    uint16_t v_yatay;       /* mm/s  */
    uint16_t v_dikey;       /* mm/s  */
    int32_t  z_azami;       /* mm    */
} dv_tip_t;

/* Islem turleri */
#define DV_OP_GIT       1U      /* dugum'e yol (ucan robot hava katmaninda) */
#define DV_OP_Z         2U      /* deger: hedef z                           */
#define DV_OP_BEKLE     3U      /* deger: sure (ms)                         */
#define DV_OP_AL        4U      /* urunu dugum'den al                       */
#define DV_OP_BIRAK     5U      /* yer: DV_YER_*                            */
#define DV_OP_KONTROL   6U      /* kontrol istasyonu denetimi               */
#define DV_OP_SEVK      7U      /* YUKLEYICI: rampadan kamyona              */
#define DV_OP_SARJ      8U
#define DV_OP_KALK      9U      /* drone: yerden havaya                     */
#define DV_OP_IN        10U     /* drone: havadan yere                      */

#define DV_YER_RAF      1U
#define DV_YER_KONTROL  2U
#define DV_YER_RAMPA    3U
#define DV_YER_IADE     4U

/* Modlar */
#define DV_MOD_BOS      0U
#define DV_MOD_IS       1U
#define DV_MOD_SARJ     2U
#define DV_MOD_PARK     3U
#define DV_MOD_TAHLIYE  4U      /* F5: YANGIN, dis kapiya gidiyor */

typedef struct
{
    uint8_t  tur;           /* DV_OP_*                                  */
    uint8_t  durum;         /* adim surerken robotun durumu (HNG_RDURUM_*) */
    uint8_t  yer;           /* DV_OP_BIRAK: DV_YER_*                    */
    uint8_t  rsv;
    dugum_t  dugum;
    uint16_t rsv2;
    int32_t  deger;
} dv_op_t;

typedef struct
{
    uint32_t replan;        /* yeniden planlama               */
    uint32_t geri_cekilme;  /* kilitlenme cozumu              */
    uint32_t red;           /* reddedilen is                  */
    uint32_t biten_is;
    uint32_t basarisiz_is;
    uint32_t bozuk_bildirim;
    uint32_t sarj;
    uint32_t hata;          /* beklenmeyen envanter cevabi    */
    uint32_t askiya;        /* Dispatcher istedi, is birakildi */
    uint32_t askiya_red;    /* urun robottaydi, birakilmadi   */
    uint32_t mod_kesti;     /* F5: mod / CAPS_OVERRIDE isi kesti */
    uint32_t yere_birakma;  /* F5: YANGIN'da urun yere birakildi */
    uint32_t tahliye;       /* F5: tahliyeye cikis            */
} dv_sayac_t;

typedef struct
{
    uint32_t     rng;
    uint8_t      mod;           /* DV_MOD_*                          */
    uint8_t      katman;        /* REZ_KATMAN_*                      */
    dugum_t      dugum;         /* bulunulan (tutulan) hucre         */

    dv_op_t      program[DV_PROGRAM_AZAMI];
    uint8_t      op_sayisi;
    uint8_t      op_ind;
    uint8_t      op_basladi;
    uint8_t      deneme;        /* islemin tekrar sayaci             */

    bus_gorev_t  is;            /* aktif is                          */
    uint8_t      is_var;
    uint8_t      is_sonuc;
    uint8_t      urun_alindi;
    uint8_t      dock_alindi;   /* DockSem tutuluyor                 */
    uint8_t      sarj_alindi;   /* ChargeSem tutuluyor               */
    uint8_t      sarj_depo;
    uint8_t      is_bekliyor;   /* park yolunda is geldi             */
    uint8_t      bitis_bekliyor;/* is_bitir yazilamadi, tekrar       */
    uint8_t      askiya_istendi;/* Dispatcher isi birakmasini istedi */
    uint8_t      depo_modu[HNG_DEPO_SAYISI]; /* F5: HNG_MOD_*        */
    uint8_t      tahliye_bitti; /* F5: tahliye noktasina varildi (ya da yol yok) */
    uint32_t     tahliye_bekleme_ms;    /* F5: tahliyede tikali gecen toplam */

    dugum_t      yol[YOL_AZAMI_BOY];
    uint16_t     yol_boyu;
    uint16_t     yol_ind;
    uint16_t     parca_son;
    uint8_t      parca_aktif;
    uint8_t      geri_cekiliyor;
    dugum_t      git_hedef;
    uint8_t      engelleyen;
    uint8_t      rampa;         /* TRANSFER: ayrilan rampa yuvasi    */
    uint32_t     bekleme_ms;    /* rezervasyon beklemesi             */
    uint32_t     git_ms;        /* ilerlemesiz gecen sure            */
    uint32_t     mola_ms;       /* geri cekilme sonrasi bekleme      */
    kin_parca_t  parca;

    uint32_t     sure_ms;
    uint32_t     mesafe_um;
    uint32_t     bos_ms;
    dugum_t      son_taranan;
    uint16_t     mesaj_sira;

    dv_sayac_t   sayac;
    yol_calisma_t calisma;
    uint8_t      isaret[HRT_DUGUM_SAYISI];
} davranis_t;

/* Tipin parametreleri; gecersiz tipte hepsi 0. */
dv_tip_t davranis_tip(uint8_t tip);

/* Robot sabit mi (KONTROL, YUKLEYICI: yatay hiz 0). */
uint32_t davranis_sabit(uint8_t tip);

/* Robotun kaydindan baslatir: eski rezervasyonlarini birakir, bulundugu
 * hucreyi rezerve eder (sabit robotlar haric). */
void davranis_baslat(davranis_t *d, robot_t *r, uint32_t tohum);

/* Bir adim (dt_ms, normalde KIN_ADIM_MS). r'nin konumu, hizi, durumu,
 * bataryasi, is alanlari guncellenir. hareket_izni 0 ise robot o adimda
 * hic hareket etmez, hizi 0 ve durumu STOPPED olur (FAULT korunur). */
void davranis_adim(davranis_t *d, robot_t *r, uint16_t etkin_yetenek,
                   uint32_t hareket_izni, uint32_t dt_ms);

/* Otobusten gelen mesaj (TASK_ASSIGN). Digerleri yok sayilir. */
void davranis_mesaj(davranis_t *d, robot_t *r, uint16_t etkin_yetenek,
                    const bus_mesaj_t *m);

/* Dispatcher'in "isini birak" tetigi (kartta robot gorevi task
 * notification'i gorunce cagirir). Robot bir sonraki adimlarda guvenli
 * noktada is_askiya_al ile isi birakir ya da urun robottaysa
 * is_askiya_reddet ile geri cevirir. */
void davranis_askiya_iste(davranis_t *d);

/* F5: depo modlari (HNG_MOD_*); her adimdan once (robot gorevi SysEvents'ten,
 * simulator kendi durumundan). */
void davranis_depo_modlari(davranis_t *d, const uint8_t modlar[HNG_DEPO_SAYISI]);

#endif /* DAVRANIS_H */
