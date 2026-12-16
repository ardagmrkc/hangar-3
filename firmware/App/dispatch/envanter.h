/*
 * envanter.h - urunler, raf doluluklari, sayaclar (InventoryMutex, kilit 3)
 *
 * Kaynak: tasarim dokumani "Is tablosu ve siparis akisi" (paket durumlari
 * ON_SHELF -> IN_TRANSIT -> AT_INSPECTION -> (DAMAGED) -> AT_DOCK ->
 * SHIPPED) ve F4 kabul kapisi "Envanter tutarli".
 *
 * F4 kurallari (README "F4: siparisler"):
 *  - Her raf hucresinde en fazla bir urun durur (ya da bir urun icin
 *    ayrilmistir). Agir (> 25 kg) ve tehlikeli urunler en fazla 3000 mm
 *    seviyesine konur (AGIR ve HAZMAT robotlarinin catal siniri).
 *  - Urunler uc GIRIS kapisindan gelir (en bos kapiya; kapi basina en
 *    fazla ENV_GIRIS_KAPASITE urun), TESLIM yerinden gider (YUKLEYICI
 *    yukler, urun envanterden silinir). Bozuk urun teslim edilemez: iade
 *    rafina gider ve silinir.
 *  - "bozuk" urunun gercek durumudur; arayuz yalnizca "bozuk_bilinen"i
 *    gorur. Bozukluk iki yolla bilinir: ortami tarayan robot (DETECT ya da
 *    COUNT yetenegi) yanindaki rafta gorur, ya da kontrol istasyonu (INSPECT)
 *    denetler.
 *
 * Tutarlilik: gelen = aktif urun + sevk (ArdaKargo + BaskaKargo) + iade;
 * her rafta en fazla bir urun; raf/kontrol/rampa/giris tablolari urunlerin
 * durumlariyla bire bir eslesir (env_tutarli).
 *
 * Butun fonksiyonlar kilidi kendileri alir (en fazla 10 ms). Kilit
 * alinamazsa islem yapilmaz ve basarisiz doner (sayilir). JobTable (1)
 * tutulurken cagrilabilir; Inventory (3) tutulurken baska kilit alinmaz.
 */
#ifndef ENVANTER_H
#define ENVANTER_H

#include <stdint.h>
#include "harita.h"

#define ENV_URUN_AZAMI          100U    /* IN 800-1199 (4 register / urun)  */
#define ENV_SKU_SAYISI          6U
#define ENV_BASLANGIC_URUN      16U
#define ENV_BASLANGIC_BOZUK     2U
#define ENV_K_KAPASITE          4U      /* kontrol istasyonu tablasi        */
#define ENV_GIRIS_KAPASITE      30U     /* bir giris kapisinda bekleyebilen */
                                        /* urun (HRT_GIRIS_SAYISI kapi)     */
#define ENV_AGIR_KG             25U     /* bundan agir: HEAVY ister         */
#define ENV_AGIR_Z_AZAMI        3000    /* agir/tehlikeli urunun raf siniri */
#define ENV_ARDA_KM_AZAMI       50U     /* <= 50 km: ArdaKargo              */
#define ENV_YOK                 0xFFU

/* Urun durumu */
#define URUN_YOK                0U      /* bos slot                   */
#define URUN_RAFTA              1U
#define URUN_TASINIYOR          2U
#define URUN_KONTROLDE          3U
#define URUN_RAMPADA            4U
#define URUN_GIRISTE            5U
#define URUN_YERDE              6U      /* F5 YANGIN: tasiyici bulundugu hucreye birakti */
#define URUN_ARIZADA            7U      /* F6: arizali robotun ustunde (tutan o robot) */

/* Urun bayraklari */
#define ENV_B_BOZUK             0x01U   /* gercek (arayuze gitmez)    */
#define ENV_B_BOZUK_BILINEN     0x02U   /* robot bildirdi / kontrol   */
#define ENV_B_PAKETLI           0x04U   /* kontrolden gecti           */

/* Kargo */
#define KARGO_YOK               0U
#define KARGO_ARDA              1U
#define KARGO_BASKA             2U

typedef struct
{
    uint16_t id;            /* 1.. ; 0 = bos slot                       */
    uint8_t  sku;
    uint8_t  durum;         /* URUN_*                                   */
    dugum_t  dugum;         /* raf / K / R / GIRIS; tasinirken HRT_YOK  */
    int16_t  z;             /* rafta: seviye (mm)                       */
    uint8_t  tutan;         /* tasiyan robot (URUN_TASINIYOR)           */
    uint8_t  bayrak;        /* ENV_B_*                                  */
    uint16_t siparis;       /* rezerve eden siparis (0 yok)             */
    uint16_t is;            /* uzerinde calisan is (0 yok)              */
    dugum_t  hedef_raf;     /* yerlestirme icin ayrilan raf (HRT_YOK)   */
    uint8_t  rampa;         /* ayrilan rampa yuvasi (ENV_YOK)           */
    uint8_t  k_ayrildi;     /* kontrol tablasinda yer ayrildi           */
} urun_t;

typedef struct
{
    uint8_t agirlik_kg;
    uint8_t tehlikeli;      /* hazmat */
} sku_t;

typedef struct
{
    uint32_t gelen;         /* baslangic + giris                   */
    uint32_t sevk_arda;
    uint32_t sevk_baska;
    uint32_t iade;
    uint32_t bozuk_bildirim;
    uint32_t kilit_hatasi;
    uint32_t hata;          /* beklenmeyen durumda reddedilen islem */
} env_sayac_t;

typedef struct
{
    uint8_t  aktif;                     /* slotlardaki urun        */
    uint8_t  rafta;
    uint8_t  tasinan;
    uint8_t  kontrolde;
    uint8_t  rampada;
    uint8_t  giriste;
    uint8_t  yerde;                     /* F5: YANGIN'da birakilan */
    uint8_t  arizada;                   /* F6: arizali robotun ustunde */
    uint8_t  k_dolu;                    /* tabla: duran + ayrilan  */
    uint8_t  tutarli;
    uint8_t  mevcut[ENV_SKU_SAYISI];    /* siparise verilebilir (raf, kapi) */
    uint8_t  gelecek[ENV_SKU_SAYISI];   /* yerlestiriliyor         */
    env_sayac_t sayac;
} env_ozet_t;

extern env_sayac_t g_env;

/* SKU ozellikleri; gecersiz sku icin 0'lar. */
sku_t env_sku(uint8_t sku);

/* Agir ya da tehlikeli urun mu (raf siniri ve robot yetenegi icin). */
uint32_t env_sku_kisitli(uint8_t sku);

/* Envanteri bastan kurar: ENV_BASLANGIC_URUN urun rastgele raflara
 * (ayni tohum ayni envanter), bazilari paketli, ENV_BASLANGIC_BOZUK tanesi
 * bozuk. harita_baslat'tan sonra. */
void env_baslat(uint32_t tohum);

/* En bos giris kapisina yeni urun gelir. Dondurur: urun kimligi, 0: uc kapi
 * da dolu ya da urun slotlari dolu. */
uint16_t env_giris_ekle(uint8_t sku, uint8_t bozuk);

/* Anlik kopya (urunler + ozet). Ikisinden biri NULL olabilir. */
uint32_t env_kopyala(urun_t urunler[ENV_URUN_AZAMI], env_ozet_t *ozet);

/* F8: env_kopyala gibi, ama ozet->tutarli hesaplanmaz (ENV_TUTARLI_YOK).
 * Tutarlilik denetimi urun sayisinin karesiyle buyur (100 urun: ~4950
 * kimlik karsilastirmasi) ve Inventory kilidi tutulurken calisir; Dispatcher
 * turda 2-3 kez kopya alir ve bu alani okumaz. Denetim Modbus'un okudugu
 * env_kopyala'da ve env_tutarli'da kalir. */
#define ENV_TUTARLI_YOK     0xFFU
uint32_t env_kopyala_hizli(urun_t urunler[ENV_URUN_AZAMI], env_ozet_t *ozet);

/* Tek urun; 1: bulundu. */
uint32_t env_urun(uint16_t id, urun_t *u);

/* ---- Dispatcher (JobTable tutulurken de cagrilabilir) ------------------- */

/* Siparis icin rafta ya da kapida duran, bozuk oldugu bilinmeyen, isi ve
 * rezervasyonu olmayan urun secer ve siparise ayirir. Sira: paketli urun,
 * kapidaki urun (rafa yerlestirme yolculugu kalkar), kontrole yakin olan.
 * Kapidaki urunun ayrilmis rafi birakilir. Dondurur: urun kimligi, 0: yok. */
uint16_t env_siparis_icin_sec(uint8_t sku, uint16_t siparis);

/* Siparis rezervasyonunu kaldirir. */
void env_siparis_birak(uint16_t urun);

/* Urunun uzerindeki isi yazar (0: temizle). */
void env_is_yaz(uint16_t urun, uint16_t is);

/* Yerlestirme icin bos raf ayirir (agir/tehlikeli ise <= 3000 mm), kapiya
 * en yakin olan once. Dondurur: raf dugumu, HRT_YOK: yer yok. */
dugum_t env_raf_ayir(uint16_t urun);

/* Kontrol tablasinda yer ayirir. 1: ayrildi. */
uint32_t env_k_ayir(uint16_t urun);

/* Kontrol tablasi ayirmasini kaldirir (urun henuz tablaya gelmediyse). */
void env_k_birak(uint16_t urun);

/* ---- Robotlar -------------------------------------------------------- */

/* Robot urunu alir. Urun RAFTA/KONTROLDE/GIRISTE/YERDE/ARIZADA olmali ve
 * dugum'de durmali (rampadaki urunu YUKLEYICI env_sevk ile alir). 1: alindi
 * (durum TASINIYOR, tutan robot). ARIZADA urunu kurtarici robot arizali
 * robotun yanindaki hucreden alir. */
uint32_t env_al(uint16_t urun, uint8_t robot, dugum_t dugum);

/* F6 ariza devri (Dispatcher): robotun tasidigi urun robotun bulundugu
 * hucrede ARIZADA olur (z 0, tutan o robot kalir). Siparis, hedef raf,
 * kontrol tablasi ve rampa yuvasi ayirmalari korunur: kurtarma isi ayni
 * urunle devam eder. 1: tamam (urun o robotta tasiniyordu). */
uint32_t env_arizaya_al(uint16_t urun, uint8_t robot, dugum_t dugum);

/* F6 donen (zombi) robot: ustunde ARIZADA duran urunu bulundugu hucreye
 * indirir (YERDE) ki robot ayrilabilsin; kurtarma isi urunu oradan alir.
 * 1: tamam. */
uint32_t env_arizadan_indir(uint16_t urun, uint8_t robot, dugum_t dugum);

/* F5 YANGIN: tasinan urunu robotun bulundugu (gecilebilir) hucreye birakir:
 * durum YERDE. Siparis, hedef raf ve kontrol tablasi ayirmalari korunur:
 * Dispatcher isi ayni urun icin bu hucreden yeniden baslatir (mod bitince
 * bir robot alir). 1: tamam. */
uint32_t env_yere_birak(uint16_t urun, uint8_t robot, dugum_t dugum);

/* Rafa birakir (ayrilan rafa). 1: tamam. */
uint32_t env_birak_raf(uint16_t urun, uint8_t robot, dugum_t raf);

/* Kontrol tablasina birakir. */
uint32_t env_birak_kontrol(uint16_t urun, uint8_t robot);

/* Rampa yuvasi ayirir (robot DockSem'i aldiktan sonra). Dondurur: yuva
 * (0..1), ENV_YOK: bos yuva yok. */
uint8_t env_rampa_ayir(uint16_t urun);

/* Rampa yuvasi ayirmasini kaldirir (urun yuvaya birakilmadiysa). */
void env_rampa_birak(uint16_t urun);

/* Ayrilan rampa yuvasina birakir. */
uint32_t env_birak_rampa(uint16_t urun, uint8_t robot);

/* Iade rafina birakir: urun silinir, iade sayaci artar. */
uint32_t env_birak_iade(uint16_t urun, uint8_t robot);

/* Kontrol istasyonu denetler. Dondurur: 1 bozuk (bozuk_bilinen kurulur),
 * 0 saglam (paketli kurulur), 2 urun kontrolde degil. */
uint32_t env_kontrol(uint16_t urun);

/* YUKLEYICI rampadaki urunu kamyona yukler: urun silinir, yuva bosalir.
 * km <= 50: ArdaKargo. Dondurur: KARGO_*, KARGO_YOK: urun rampada degil. */
uint8_t env_sevk(uint16_t urun, uint16_t km);

/* Tarama: dugum'un kendisi ve gecisli komsularindaki raflarda bozuk ama
 * bilinmeyen urun varsa bilinen yapilir. Dondurur: ilk bulunan urun, 0 yok. */
uint16_t env_tara(dugum_t dugum);

/* Kurallar tutuyor mu (1). Kilit alinamazsa 0. */
uint32_t env_tutarli(void);

#endif /* ENVANTER_H */
