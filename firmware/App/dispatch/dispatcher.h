/*
 * dispatcher.h - Dispatcher cekirdegi (karar agaci, atama, is takibi)
 *
 * Kaynak: tasarim dokumani "Is tablosu ve siparis akisi", "Robot secimi",
 * "Gorev tasarimi" (Dispatcher: F8 oncelik 4, 50 ms, CmdQueue 16 x 64 B).
 *
 * Her 50 ms'de bir dispatcher_adim():
 *  1. biten / basarisiz / cevapsiz isleri toplar (ACK 500 ms icinde
 *     gelmezse TASK_ASSIGN tekrar; 4 gonderimden sonra is beklemeye doner),
 *  2. her aktif siparisi karar agacindan bir adim ilerletir,
 *  3. envanterin istedigi isleri olusturur: giristeki urunu rafa
 *     yerlestirme, bozuk oldugu bilinen urunu iade, sahipsiz kalan urunu
 *     rafa geri koyma,
 *  4. otomatik urun girisi: bir urun cesidinin stogu bitince kapiya yeni
 *     parti gelir (AUTO_RESTOCK coil'i),
 *  5. bos tarayici robotlara devriye (COUNT) isi verir,
 *  6. bekleyen (ve askidaki) isleri robotlara atar: (eff_caps & req_caps)
 *     == req_caps, durum bosta, batarya >= tahmini enerji + %20; puan =
 *     mesafe_m + (100 - batarya) / 2 + (baska depo ? 50 : 0), en dusuk
 *     kazanir. Atama sirasi etkin oncelige gore: bekleyen isin onceligi her
 *     DSP_YASLANMA_MS'de bir kademe yukselir (yaslanma), en cok HAZMAT
 *     kademesine kadar (tahliye guvenlige ayrilmis); ayni kademede temel
 *     onceligi yuksek is once (yaslanan normal is HAZMAT siparisinin onune
 *     gecmez, yeni normal islerin onune gecer),
 *  7. robot yoksa ve isin temel onceligi suren bir isinkinden yuksekse
 *     (ornek: HAZMAT siparisi, HAZMAT robotu normal iste), o isin robotuna
 *     isi birakmasi soylenir (dokuman: preemption, task notification).
 *     Robot urunu almadiysa bir sonraki guvenli noktada isi birakir, is
 *     SUSPENDED olur ve sonra yeniden atanir. Yaslanma tek basina robot
 *     elinden almaz (temel oncelik gerekir): yoksa askiya alinan is de
 *     yaslandiginda geri almaya kalkar, iki is birbirini keserdi. Robot
 *     yine yoksa is bekler; 30 s'den uzun bekleyen is alarm sayilir.
 *
 * F6 ariza devri (her turun basinda, siparislerden once):
 *  - tespit: robot kaydinda durum FAULT (oz bildirim: MOTOR, BATARYA),
 *    heartbeat yasi > DSP_HB_OLU_MS (3 heartbeat kacti: COMM) ya da isin
 *    kirasi doldu (robot DSP_KIRA_MS boyunca PROGRESS yazmadi: TAKILI).
 *    Arizali robota is atanmaz; robot onarilip isini birakinca (job_id 0,
 *    heartbeat taze, durum FAULT degil) yeniden adaydir,
 *  - devir: robotun suren isleri SUSPENDED olur, sahip 0, epoch artar.
 *    Urun robottaysa robotun hucresinde ARIZADA olur, is RESCUE'ya doner
 *    (kaynak: o hucre, hedef: asil isin hedefi, yetenek urunden: CARRY,
 *    agirsa HEAVY, tehlikeliyse HAZMAT). Robot urunu hedefe birakmis ama
 *    TASK_DONE yazamadan arizalandiysa is tamam sayilir (tam bir kez).
 *    Is ayni turda bos robota atanir (FAILOVER logu: tespitten atamaya
 *    sure); robot yoksa bekler. Isin robotu DSP_DEVIR_AZAMI kez arizalanirsa
 *    is FAILED (IS_SONUC_DEVIR) ve alarm,
 *  - arizali robot hucre rezervasyonlarini korur; digerleri cevresinden
 *    gecer.
 * TASK_ASSIGN mesajlari kilit icinde hazirlanir, kilit birakildiktan sonra
 * bloklamadan gonderilir (dokuman, kural: mutex tutarken bloklama yok).
 * Robot uyarilari da kilit birakildiktan sonra gider.
 *
 * Modul donanimdan bagimsizdir; firmware'de Dispatcher gorevi
 * (dispatcher_gorevi.c), PC'de simulator ve host testleri cagirir.
 */
#ifndef DISPATCHER_H
#define DISPATCHER_H

#include <stdint.h>
#include "robot.h"

#define DSP_PERIYOT_MS          50U
#define DSP_ACK_BEKLEME_MS      500U
#define DSP_GONDERIM_AZAMI      4U
#define DSP_DENEME_AZAMI        5U
#define DSP_TRANSFER_AZAMI      4U      /* ayni anda suren TRANSFER (2 yuva + 2 bekleyen) */
#define DSP_ALARM_MS            30000U  /* dokuman: 30 s PENDING -> alarm */
#define DSP_RED_UNUTMA_MS       3000U   /* reddeden robot bu sure sonra yine aday */
#define DSP_BATARYA_PAYI        20U     /* dokuman: tahmini enerji + %20 */
/* Bos tarayici bu degerin altindaysa devriyeye sayilmaz. DV_SARJ_ESIGI'nden
 * buyuk olamaz: yoksa arada kalan robot ne devriyeye ne sarja gider ve
 * batarya yalnizca hareketle azaldigi icin sonsuza dek bekler. */
#define DSP_DEVRIYE_BATARYA     30U
#define DSP_GIRIS_PARTI         2U      /* otomatik giriste gelen urun */
#define DSP_GIRIS_ARALIK_MS     2000U   /* ayni cesit icin otomatik giris araligi */
#define DSP_GIRIS_SKU_AZAMI     15U     /* kapilarda bir cesitten en fazla: */
                                        /* 3 kapi x 30 yer / 6 cesit        */
#define DSP_DEVRIYE_AZAMI       2U      /* ayni anda suren devriye (COUNT) isi */
#define DSP_BOZUK_GIRIS_ORAN    10U     /* gelen urunlerin ~1/10'u bozuk */
#define DSP_KM_AZAMI            2000U
/* Yaslanma: PENDING / SUSPENDED is olusturuldugundan beri her bu kadar
 * beklemede bir kademe oncelik kazanir (alarm esigiyle ayni). */
#define DSP_YASLANMA_MS         30000U
/* Preemption: robot istegi bu sure icinde guvenli noktada (hucre merkezi,
 * urun almadan) kabul etmezse istek geri alinir. Duz yol parcasi 3 hucre
 * (DV_ONDEN_AYIR), en yavas tasiyici 0,8 m/s: ~10 s. */
#define DSP_ASKIYA_BEKLEME_MS   15000U
/* Ayni is en fazla bu kadar askiya alinir; sonra kesilmez (o da biter). */
#define DSP_ASKIYA_AZAMI        2U
/* F6 ariza devri (dokuman: 100 ms heartbeat, 3 kacan = olu; her PROGRESS
 * kirayi 1 s uzatir; 3 basarisiz devirden sonra FAILED). */
#define DSP_HB_OLU_MS           300U
#define DSP_KIRA_MS             1000U
#define DSP_DEVIR_AZAMI         3U

/* Ariza tespiti (EVT_ROBOT_FAULT tespit alani) */
#define DSP_TESPIT_YOK          0U      /* saglam / dondu                 */
#define DSP_TESPIT_HB           1U      /* heartbeat kesildi              */
#define DSP_TESPIT_RAPOR        2U      /* robot FAULT bildirdi           */
#define DSP_TESPIT_KIRA         3U      /* isin kirasi doldu              */

/* Komutlar (CmdQueue, ORDER_NEW yukunun ilk bayti) */
#define DSP_KOMUT_SIPARIS       1U
#define DSP_KOMUT_URUN_GETIR    2U

/* Komut sonucu */
#define DSP_SONUC_YOK           0U
#define DSP_SONUC_TAMAM         1U
#define DSP_SONUC_DOLU          2U      /* siparis tablosu / giris dolu */
#define DSP_SONUC_GECERSIZ      3U

typedef struct
{
    uint32_t siparis_alinan;
    uint32_t siparis_teslim;
    uint32_t siparis_basarisiz;
    uint32_t siparis_reddedilen;
    uint32_t teslim_arda;
    uint32_t teslim_baska;
    uint32_t atama;
    uint32_t yeniden_gonderim;
    uint32_t gonderim_dusen;        /* BusQueue dolu */
    uint32_t alarm;                 /* 30 s'den uzun bekleyen is */
    uint32_t urun_girisi;           /* komutla gelen */
    uint32_t oto_giris;             /* otomatik gelen */
    uint32_t en_uzun_bekleme_ms;    /* PENDING'de en uzun kalan is */
    uint32_t en_uzun_hazmat_bekleme_ms; /* ayni, HAZMAT oncelikli isler */
    uint32_t yaslanma;              /* yaslanmayla kazanilan oncelik kademesi */
    uint32_t askiya_istek;          /* robottan isi birakmasi istendi */
    uint32_t askiya_geri;           /* istek geri alindi (sure doldu, gerek kalmadi) */
    uint32_t mod_kesti;             /* F5: mod / CAPS_OVERRIDE kesti, is yeniden kuyrukta */
    uint32_t robot_ariza;           /* F6: tespit edilen robot arizasi */
    uint32_t kira_doldu;            /* F6: kirasi dolan is             */
    uint32_t devir;                 /* F6: yeni robota atanan devir    */
    uint32_t kurtarma;              /* F6: urun robottaydi, RESCUE     */
    uint32_t devir_tamam;           /* F6: urun hedefteydi, is tamam   */
    uint32_t devir_basarisiz;       /* F6: DSP_DEVIR_AZAMI, is FAILED  */
    uint32_t robot_donen;           /* F6: onarilip yeniden aday       */
    uint32_t son_devir_ms;          /* F6: tespitten atamaya           */
    uint32_t en_uzun_devir_ms;
    uint16_t arizali_maske;         /* F6: bit k: robot k arizali      */
    uint8_t  ariza_tespit[HNG_AZAMI_ROBOT]; /* F6: DSP_TESPIT_* (robot k) */
    uint8_t  ariza_kod[HNG_AZAMI_ROBOT];    /* F6: HNG_ARIZA_*           */
    uint16_t aktif_is;              /* ACTIVE_JOBS: ASSIGNED + IN_PROGRESS */
    uint16_t bekleyen_is;           /* PENDING_JOBS */
    uint16_t aktif_siparis;
    uint16_t komut_sayaci;          /* islenen komut */
    uint16_t son_siparis_id;
    uint8_t  son_komut_sonucu;      /* DSP_SONUC_* */
    uint8_t  otomatik_stok;
} dsp_ozet_t;

/* Paylasilan tablolari (rezervasyon, ChargeSem/DockSem, envanter, is ve
 * siparis tablolari) bastan kurar. Filo yeniden uretilirken robotlar yeni
 * kayitlarini almadan once cagrilir. */
void dispatcher_dunya_kur(uint32_t tohum);

/* Dispatcher'in kendi durumu (sayaclar, rastgele uretec). */
void dispatcher_baslat(uint32_t tohum);

/* Komut (firmware: CmdQueue'dan, Dispatcher gorevi icinde).
 * Dondurur: DSP_SONUC_*. */
uint8_t dispatcher_komut(uint8_t komut, uint8_t sku, uint16_t km, uint32_t simdi_ms);

/* AUTO_RESTOCK (varsayilan acik). */
void dispatcher_otomatik_stok(uint8_t acik);

/* F5: depo modlari (HNG_MOD_*, depo basina). Firmware'de Dispatcher gorevi
 * her turda SysEvents'ten verir. Atamada robotun efektif yetenegi
 * caps & caps_override & mode_mask[mod] (modlar.h) ve isin kaynak / hedef
 * depolarinin mod maskesi isin istedigi yetenekleri kapsamalidir: BAKIM
 * deposuna is atanmaz, YANGIN'da tasima isi yok, SIZINTI'da yalnizca HAZMAT
 * robotlari. */
void dispatcher_depo_modlari(const uint8_t modlar[HNG_DEPO_SAYISI]);

/* F6: robotlarin heartbeat yaslari (ms, k = 0..15); firmware'de Dispatcher
 * gorevi her turda filo_hb_yasi'ndan, PC'de dunya verir. Verilmezse 0
 * (taze) sayilir. */
void dispatcher_hb_yaslari(const uint16_t yas[HNG_AZAMI_ROBOT]);

/* 50 ms'lik tur. robotlar: filonun anlik kopyasi. */
void dispatcher_adim(const robot_t robotlar[HNG_AZAMI_ROBOT], uint8_t adet, uint32_t simdi_ms);

/* Sayaclarin kopyasi (JobTable kilidi altinda). 1: tamam. */
uint32_t dispatcher_ozet(dsp_ozet_t *o);

/* Platform: robota "isini birak" tetigi (dokuman: task notification,
 * Dispatcher -> Robot, is iptali). Kartta robot_gorevi.c (xTaskNotifyGive;
 * robot bir sonraki adiminda davranis_askiya_iste), PC'de dunya_host.c.
 * Dispatcher JobTable kilidini biraktiktan sonra cagirir; bloklamaz. */
void dsp_robot_uyar(uint8_t robot_id);

#endif /* DISPATCHER_H */
