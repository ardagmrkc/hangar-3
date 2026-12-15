/*
 * davranis.h - robot davranisi (F4: is yurutme, rezervasyon, sarj, park)
 *
 * Robot Dispatcher'dan TASK_ASSIGN alir (davranis_mesaj), isi bir islem
 * programina cevirir ve KIN_ADIM_MS'lik (2 ms) adimlarla yurutur (davranis_adim). Isi
 * yoksa kendi bakar: batarya azsa sarja (ChargeSem), degilse park yerine
 * gider.
 *
 * Kurallar (tasarim dokumani "Hareket modeli", "Kilitlenme turleri"):
 *  - 2 ms adim (dokuman 50 ms der), trapez profil, a_max 1000 mm/s^2, tipin v_max'i,
 *  - robot bir hucreye girmeden once onu rezerve eder (rezervasyon.h);
 *    durdugu yerden onundeki duz parcadan en fazla DV_ONDEN_AYIR hucreyi
 *    tek seferde alir, gectigi hucreleri birakir. Giderken duz yolun
 *    devamini fren yolu bitmeden hucre hucre ayirir ve durmadan surer
 *    (parca_uzat); ayiramazsa ayrilmis son hucrede a_max ile durur,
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
 *    tahliye noktasina (en yakin dis kapi, GIRIS) gider; hicbir depoda YANGIN
 *    kalmayinca normal davranisa doner. SIZINTI ve BAKIM'da MOVE yoktur:
 *    robot yerinde durur, isini (ve urununu) korur.
 *  - F6 ariza devri: robot isi surdukce her DV_KIRA_YENILEME_MS'de bir
 *    PROGRESS gonderip is_ilerleme ile kirayi yeniler. Is tablosu yazmayi
 *    reddederse (is baska robota devredildi: epoch eski) robot isi birakir:
 *    urunu ARIZADA ise bulundugu hucreye indirir, DockSem'i geri verir, bos
 *    kalir (zombi robot eski isine donmez),
 *  - F6 ariza modeli (davranis_ariza): COMM'da robot oldugu yerde guvenli
 *    durur ve susar (heartbeat, mesaj, filo kaydi yok; robot gorevi
 *    davranis_sessiz ile bakar); MOTOR ve BATARYA'da durur, durumu FAULT,
 *    FAULT_REPORT gonderir, heartbeat surer; TAKILI'da is programi donar,
 *    heartbeat surer ama kira yenilenmez (Dispatcher kiradan yakalar).
 *    Onarilinca robot kendini sinar: isi varsa eski epoch'la PROGRESS
 *    gonderir; is devredildiyse reddedilir (STALE_EPOCH) ve isi birakir,
 *    devredilmediyse (ariza tespitten kisa surduyse) isine devam eder,
 *  - RESCUE isi (F6): kaynak arizali robotun hucresidir; robot hucreye
 *    girmez, bos koridor komsusuna yanasip urunu alir, sonra hedefe gore
 *    (kontrol, iade, raf ya da rampa) asil isin kalan adimlarini yapar.
 *  - F6 kendini toparlama: COMM'daki robot DV_COMM_TOPARLA_MS sonra
 *    iletisim birimini yeniden baslatir (CAN'daki bus-off kurtarmasi gibi),
 *    TAKILI robotun kendi watchdog'u DV_TAKILI_TOPARLA_MS sonra programi
 *    sifirlar; ardindan robot kendini sinar (yukaridaki onarim). Ariza
 *    kalici ise (HNG_ARIZA_KALICI) DV_TOPARLA_DENEME deneme basarisiz olur:
 *    TAKILI robot FAULT'a gecip FAULT_REPORT gonderir, COMM robot sessiz
 *    kalir; ikisini de servis robotu onarir.
 *  - F6 arizali robot (durumu FAULT) servis robotu yanina varana kadar
 *    FAULT_REPORT'u DV_RAPOR_TEKRAR_MS'de bir tekrarlar (J1939 DM1 gibi).
 *  - F6 servis robotu (HNG_ROBOT_SERVIS; Dispatcher'dan is almaz): ortak
 *    hatti dinler (bus_dinleyenler: HEARTBEAT, FAULT_REPORT, SERVIS). Her
 *    robot icin son duyulma zamanini, hucresini ve ariza kodunu tutar.
 *    FAULT_REPORT, heartbeat'te FAULT ya da DV_SV_SESSIZ_MS sessizlik
 *    (kendini toparlayamayan COMM) "servis talebi"dir. Bosta (park ya da
 *    bos) ve bataryasi yeten servis robotu en yakin ustlenilmemis talebe
 *    uzakligiyla orantili bir sure bekler (yakin olan once davranir), sonra
 *    SERVIS USTLEN yayinlar; ayni talebi ayni anda ustlenen iki robottan
 *    kimligi kucuk olan kalir (CAN tahkimi gibi), digeri vazgecer. Robotun
 *    komsu hucresine yanasir, SERVIS BASLA, ariza turune gore onarim suresi
 *    (DV_SERVIS_*_MS), SERVIS BITTI: arizali robot onarilir (kendini
 *    sinar). Sonra kendi park yerine doner. Talep baska yoldan kapanirsa
 *    (robot kendini toparladi, elle onarildi) yoldan doner (SERVIS BIRAK).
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
#define DV_KIRA_YENILEME_MS     500U    /* F6: Dispatcher kirayi 1 s uzatir    */
#define DV_COMM_TOPARLA_MS      5000U   /* F6: iletisim birimi yeniden baslar  */
#define DV_TAKILI_TOPARLA_MS    3000U   /* F6: robotun kendi watchdog'u        */
#define DV_TOPARLA_DENEME       2U      /* F6: kalici arizada deneme sayisi    */
#define DV_RAPOR_TEKRAR_MS      1000U   /* F6: FAULT_REPORT tekrari            */
#define DV_SV_SESSIZ_MS         12000U  /* F6: 2 x 5 s toparlama + pay: sessiz robot servis ister */
#define DV_SV_MM_BASINA_MS      250U    /* F6: ustlenme gecikmesi: her 250 mm 1 ms */
#define DV_SV_YOLSUZ_MS         10000U  /* F6: yolu yok (arizali robot kesiyor): bu sure atla */
#define DV_SERVIS_MOTOR_MS      20000U  /* F6: onarim sureleri (ariza turune gore) */
#define DV_SERVIS_BATARYA_MS    10000U  /*     batarya degisimi                    */
#define DV_SERVIS_DIGER_MS      5000U   /*     COMM / TAKILI (kalici)              */
#define DV_SV_YOK               0xFFU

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
#define DV_OP_ONAR      11U     /* F6 servis: deger: onarim suresi (ms)     */

#define DV_YER_RAF      1U
#define DV_YER_KONTROL  2U
#define DV_YER_RAMPA    3U
#define DV_YER_IADE     4U
#define DV_YER_YANAS    5U      /* DV_OP_GIT: hedef gecilebilir olsa da komsusuna yanas (F6 RESCUE) */

/* Modlar */
#define DV_MOD_BOS      0U
#define DV_MOD_IS       1U
#define DV_MOD_SARJ     2U
#define DV_MOD_PARK     3U
#define DV_MOD_TAHLIYE  4U      /* F5: YANGIN, dis kapiya gidiyor */
#define DV_MOD_SERVIS   5U      /* F6: servis robotu arizali robota gidiyor / onariyor */

/* F6 servis robotunun dinleyerek tuttugu tablo (robot k basina) */
#define DV_SV_BILINMIYOR 0U
#define DV_SV_SAGLAM     1U
#define DV_SV_TALEP      2U     /* servis gerekiyor */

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
    uint32_t ariza;         /* F6: enjekte edilen ariza       */
    uint32_t zombi;         /* F6: devredilen isi birakti     */
    uint32_t kira;          /* F6: kira yenileme (PROGRESS)   */
    uint32_t toparlama;     /* F6: kendini toparladi          */
    uint32_t servis_ustlenme; /* F6 servis robotu: ustlendi   */
    uint32_t servis_onarim; /* F6 servis robotu: onardi       */
    uint32_t servis_birakma; /* F6 servis robotu: vazgecti    */
    uint32_t en_uzun_servis_ms; /* F6: talepten BITTI'ye en uzun */
    uint32_t uzatma;        /* duraksiz gidis: parca hiz kesmeden uzatildi */
} dv_sayac_t;

/* F6: servis robotunun hat dinleme tablosu */
typedef struct
{
    uint32_t simdi_ms;                      /* robotun kendi saati (adimlar) */
    uint32_t son_ms[HNG_AZAMI_ROBOT];       /* son duyulma (heartbeat, rapor) */
    uint32_t talep_ms[HNG_AZAMI_ROBOT];     /* talebin acildigi an  */
    uint32_t yolsuz_ms[HNG_AZAMI_ROBOT];    /* bu ana kadar atla (yol yoktu) */
    dugum_t  dugum[HNG_AZAMI_ROBOT];        /* son bilinen hucre    */
    uint8_t  kod[HNG_AZAMI_ROBOT];          /* HNG_ARIZA_*          */
    uint8_t  durum[HNG_AZAMI_ROBOT];        /* DV_SV_*              */
    uint8_t  ustlenen[HNG_AZAMI_ROBOT];     /* ustlenen servis robotu (0: yok) */
    uint8_t  hedef;                         /* ustlendigim robot k (DV_SV_YOK) */
    uint8_t  aday;                          /* geri sayimdaki robot k */
    uint8_t  basla_bekliyor;                /* program guvenli noktada kurulacak */
    uint8_t  iptal;                         /* talep kapandi: yoldan don */
    uint32_t geri_sayim_ms;
    dugum_t  ev;                            /* kendi park yeri */
    uint16_t rsv;
} dv_servis_t;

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
    uint8_t      ariza;         /* F6: HNG_ARIZA_* (enjekte)         */
    uint8_t      batarya_once;  /* F6: BATARYA arizasindan onceki    */
    uint32_t     kira_ms;       /* F6: son kira yenilemeden beri     */
    uint8_t      kalici;        /* F6: ariza kalici (toparlanamaz)   */
    uint8_t      toparla_deneme;/* F6: kendini toparlama denemesi    */
    uint8_t      serviste;      /* F6: servis robotu yaninda (BASLA) */
    uint8_t      onaran;        /* F6: son onarim (HNG_ONARIM_*)     */
    uint32_t     toparla_ms;    /* F6                                */
    uint32_t     rapor_ms;      /* F6: FAULT_REPORT tekrari          */
    dv_servis_t  sv;            /* F6: yalnizca SERVIS tipi          */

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

/* Otobusten gelen mesaj: TASK_ASSIGN; F6: SERVIS (arizali robota;
 * COMM'da da alinir: servis robotu dogrudan baglanir); servis robotunda
 * dinlenen HEARTBEAT / FAULT_REPORT / SERVIS. Digerleri yok sayilir. */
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

/* F6: robota ariza enjekte eder (kod HNG_ARIZA_*, istege bagli
 * | HNG_ARIZA_KALICI) ya da elle onarir (HNG_ARIZA_YOK). Kartta robot
 * gorevi kendi baglaminda, PC'de dunya cagirir. Ariza ve onarim robotun
 * logunda EVT_ROBOT_ARIZA olur. */
void davranis_ariza(davranis_t *d, robot_t *r, uint8_t kod);

/* F6: robot COMM arizasinda mi (heartbeat, mesaj ve filo kaydi kesilir). */
uint32_t davranis_sessiz(const davranis_t *d);

#endif /* DAVRANIS_H */
