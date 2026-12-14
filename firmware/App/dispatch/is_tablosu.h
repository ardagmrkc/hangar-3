/*
 * is_tablosu.h - is tablosu (g_jobs[64]) ve siparis tablosu (JobTableMutex,
 *                kilit 1)
 *
 * Kaynak: tasarim dokumani "Is tablosu ve siparis akisi": job_t alanlari
 * (id, type, priority, req_caps, order_id, pkg_id, state, owner, retries,
 * epoch, step, lease_deadline_ms), durumlar PENDING -> ASSIGNED ->
 * IN_PROGRESS -> (SUSPENDED) -> DONE / FAILED, oncelikler 0 tahliye,
 * 1 hazmat, 2 normal, 3 sayim/devriye.
 *
 * SUSPENDED (dokuman: preemption): Dispatcher yuksek oncelikli bir is icin
 * robot bulamazsa dusuk oncelikli suren bir isin robotundan isi birakmasini
 * ister (askiya_lehine). Robot bir sonraki guvenli noktada is_askiya_al ile
 * isi birakir: durum SUSPENDED, sahip yok, epoch artar, adim (checkpoint)
 * yazilir. Askidaki is beklemedeki is gibi yeniden atanir. Urunu almis
 * robot istegi is_askiya_reddet ile geri cevirir.
 *
 * F6 ariza devri (lease, checkpoint, epoch fencing): robot isi surdukce
 * her 500 ms'de bir PROGRESS ile is_ilerleme cagirir (kira yenileme);
 * Dispatcher her yenilemede kirayi 1 s uzatir. Kirasi dolan ya da robotu
 * arizali bulunan is SUSPENDED olur (sahip yok, epoch artar); urun robottaysa
 * RESCUE olarak yeniden atanir. Eski robotun sonraki her yazmasi (eski epoch)
 * reddedilir ve STALE_EPOCH olarak loglanir.
 *
 * Yazanlar:
 *  - Dispatcher: is_tablosu_kilitle() ile tablonun tamamina erisir
 *    (olusturma, atama, bitenleri toplama, siparis adimlari).
 *  - Robot: yalnizca kendi isinin durumunu, fencing (epoch) denetimiyle:
 *    is_kabul, is_ilerleme, is_bitir, is_reddet. Epoch tablodakiyle
 *    uyusmazsa (is baska robota devredildiyse) yazma reddedilir.
 *  - ModbusSrv: yalnizca kopya okur.
 *
 * Kilit sirasi: JobTable (1) tutulurken Reservation (2) ve Inventory (3)
 * alinabilir; tersi yasak (kilit.h).
 */
#ifndef IS_TABLOSU_H
#define IS_TABLOSU_H

#include <stdint.h>
#include "harita.h"

#define IS_AZAMI                64U
#define SIP_AZAMI               16U     /* aktif + son bitenler */

/* Is durumu (dokuman) */
#define IS_BOS                  0U
#define IS_PENDING              1U
#define IS_ASSIGNED             2U
#define IS_IN_PROGRESS          3U
#define IS_SUSPENDED            4U
#define IS_DONE                 5U
#define IS_FAILED               6U

/* Is turu (dokuman: PICK INSPECT TRANSFER LOAD COUNT RESCUE CHARGE EVAC;
 * F4 eki: IADE, YERLESTIR) */
#define IS_TUR_PICK             1U      /* raf -> kontrol istasyonu        */
#define IS_TUR_INSPECT          2U      /* kontrol istasyonunda denetim    */
#define IS_TUR_TRANSFER         3U      /* kontrol / raf -> rampa          */
#define IS_TUR_LOAD             4U      /* YUKLEYICI: rampa -> kamyon      */
#define IS_TUR_COUNT            5U      /* sayim / devriye (tarama)        */
#define IS_TUR_RESCUE           6U      /* F6 */
#define IS_TUR_CHARGE           7U      /* robot kendisi yapar (ChargeSem) */
#define IS_TUR_EVAC             8U      /* F5 */
#define IS_TUR_IADE             9U      /* bozuk urun -> iade rafi         */
#define IS_TUR_YERLESTIR        10U     /* giris -> raf                    */

/* Oncelik (dokuman) */
#define IS_ONC_TAHLIYE          0U
#define IS_ONC_HAZMAT           1U
#define IS_ONC_NORMAL           2U
#define IS_ONC_SAYIM            3U

/* Robotun bildirdigi sonuc */
#define IS_SONUC_TAMAM          0U
#define IS_SONUC_HASARLI        1U      /* INSPECT: urun bozuk             */
#define IS_SONUC_YOL_YOK        2U      /* hedefe ulasilamadi              */
#define IS_SONUC_URUN_YOK       3U      /* urun beklenen yerde degil       */
#define IS_SONUC_KAYNAK_YOK     4U      /* DockSem / rampa yuvasi yok      */
#define IS_SONUC_MESGUL         5U      /* robot isi kabul edemedi         */
#define IS_SONUC_YETENEK        6U      /* yetenek / konum uygun degil     */
#define IS_SONUC_ASKIYA         7U      /* is askiya alindi (preemption)   */
#define IS_SONUC_MOD            8U      /* F5: depo modu / CAPS_OVERRIDE isi
                                         * kesti (YANGIN'da urun yere
                                         * birakildi); deneme sayilmaz     */
#define IS_SONUC_DEVIR          9U      /* F6: isin robotu DSP_DEVIR_AZAMI
                                         * kez arizalandi (Dispatcher)     */

/* Robot yazmasinin sonucu (is_ilerleme) */
#define IS_YAZ_RED              0U      /* is artik robotun degil (epoch)  */
#define IS_YAZ_TAMAM            1U
#define IS_YAZ_KILIT            2U      /* kilit alinamadi: sonra tekrar   */

#define IS_YOK_ROBOT            0U

typedef struct
{
    uint16_t id;            /* 1.. ; 0 bos                              */
    uint8_t  tur;           /* IS_TUR_*                                 */
    uint8_t  oncelik;       /* IS_ONC_*                                 */
    uint16_t req_caps;
    uint16_t siparis_id;    /* order_id (0: siparis disi)               */
    uint16_t urun_id;       /* pkg_id                                   */
    uint8_t  durum;         /* IS_* (state)                             */
    uint8_t  sahip;         /* owner robot (0 yok)                      */
    uint8_t  deneme;        /* retries                                  */
    uint8_t  sonuc;         /* IS_SONUC_*                               */
    uint16_t epoch;         /* fencing token; her atamada artar         */
    uint16_t adim;          /* step (robotun checkpoint'i)              */
    dugum_t  kaynak;        /* urunun alinacagi yer / devriye hedefi    */
    dugum_t  hedef;         /* birakilacagi yer                         */
    int16_t  kaynak_z;
    int16_t  hedef_z;
    uint8_t  gonderim;      /* TASK_ASSIGN gonderim sayisi              */
    uint8_t  rsv;
    uint16_t red_maskesi;   /* bu isi reddeden robotlar (bit k)         */
    uint8_t  etkin_oncelik; /* bekledikce yukselir (yaslanma), IS_ONC_* */
    uint8_t  askiya_sayisi; /* kac kez askiya alindi                    */
    uint16_t askiya_lehine; /* robotundan birakmasi istenen: kimin icin
                             * (bekleyen isin id'si, 0 istek yok)       */
    uint32_t t_olusma_ms;
    uint32_t t_askiya_ms;   /* askiya alma isteginin zamani             */
    uint32_t t_gonderim_ms; /* son TASK_ASSIGN                          */
    uint32_t lease_deadline_ms;     /* F6: kiranin bitecegi an          */
    uint32_t t_devir_ms;    /* F6: ariza tespiti (devir bekliyor)       */
    uint8_t  devir;         /* F6: robotu arizalanan atama sayisi       */
    uint8_t  devreden;      /* F6: arizali eski robot (0: devir yok)    */
    uint8_t  kira_yeni;     /* F6: robot kirayi yeniledi (Dispatcher sifirlar) */
    uint8_t  rsv2;
} is_t;

/* Siparis durumu (ORDER_STATUS) */
#define SIP_BOS                 0U
#define SIP_ALINDI              1U
#define SIP_STOK_BEKLIYOR       2U
#define SIP_HAZIRLANIYOR        3U
#define SIP_TESLIM_EDILDI       4U
#define SIP_BASARISIZ           5U

/* Siparisin karar agacindaki adimi */
#define SIP_ADIM_SEC            0U      /* stokta urun ara              */
#define SIP_ADIM_PICK           1U
#define SIP_ADIM_INSPECT        2U
#define SIP_ADIM_TRANSFER       3U
#define SIP_ADIM_LOAD           4U
#define SIP_ADIM_BITTI          5U

/* Basarisizlik nedeni */
#define SIP_NEDEN_YOK           0U
#define SIP_NEDEN_STOK_YOK      1U
#define SIP_NEDEN_ZAMAN_ASIMI   2U
#define SIP_NEDEN_DENEME        3U      /* is tekrar tekrar basarisiz   */
#define SIP_NEDEN_DEVIR         4U      /* F6: isin robotu 3 kez arizalandi */

typedef struct
{
    uint16_t id;            /* 1.. ; 0 bos */
    uint8_t  sku;
    uint8_t  durum;         /* SIP_*                    */
    uint16_t km;
    uint16_t urun_id;       /* ayrilan urun (0 yok)     */
    uint8_t  adim;          /* SIP_ADIM_*               */
    uint8_t  neden;         /* SIP_NEDEN_*              */
    uint8_t  kargo;         /* KARGO_* (envanter.h)     */
    uint8_t  hasar_sayisi;  /* bozuk cikip iade edilen urun */
    uint16_t is_id;         /* adimin isi (0 yok)       */
    uint32_t t_alindi_ms;
    uint32_t t_adim_ms;     /* adimin basladigi an      */
    uint32_t t_bitti_ms;
} siparis_t;

typedef struct
{
    is_t      isler[IS_AZAMI];
    siparis_t siparisler[SIP_AZAMI];
    uint16_t  son_is_id;
    uint16_t  son_siparis_id;
} is_tablosu_t;

typedef struct
{
    uint32_t fencing_red;   /* epoch uyusmadi: robot yazmasi reddedildi */
    uint32_t kilit_hatasi;
    uint32_t askiya;        /* robotun birakip askiya aldigi is         */
    uint32_t askiya_red;    /* urun robottaydi: istek geri cevrildi     */
} is_sayac_t;

extern is_sayac_t g_is;

/* Tabloyu bosaltir (filo yeniden uretilince, test basinda). */
void is_tablosu_sifirla(void);

/* Dispatcher: kilidi alir ve tabloyu dondurur; NULL: zaman asimi. */
is_tablosu_t *is_tablosu_kilitle(void);
void is_tablosu_birak(void);

/* Kopya (ModbusSrv, GUI). 1: tamam. */
uint32_t is_tablosu_kopyala(is_tablosu_t *hedef);

/* ---- Robotlar: fencing denetimli yazmalar ---------------------------- */
/* Dondururler: 1 yazildi, 0 reddedildi (epoch / sahip uyusmadi ya da
 * kilit alinamadi). Reddedilen yazma (is bulunamadi ya da epoch eski)
 * fencing_red'i artirir ve STALE_EPOCH loglanir. */
uint32_t is_kabul(uint16_t id, uint16_t epoch, uint8_t robot);

/* PROGRESS: checkpoint (adim) yazar ve kirayi yeniler (F6).
 * Dondurur: IS_YAZ_TAMAM, IS_YAZ_RED (is artik robotun degil: robot isi
 * birakir) ya da IS_YAZ_KILIT (kilit alinamadi, isi birakma). */
uint32_t is_ilerleme(uint16_t id, uint16_t epoch, uint8_t robot, uint16_t adim);

/* TASK_DONE / TASK_FAIL. Dondurur: IS_YAZ_* (is_ilerleme gibi). */
uint32_t is_bitir(uint16_t id, uint16_t epoch, uint8_t robot, uint8_t sonuc);
uint32_t is_reddet(uint16_t id, uint16_t epoch, uint8_t robot, uint8_t sonuc);

/* Dispatcher isin birakilmasini istediyse is SUSPENDED olur (adim:
 * checkpoint). 1: askiya alindi, robot bosalir; 0: istek yok (geri
 * alindi), is baskasina gecti ya da kilit alinamadi; robot devam eder. */
uint32_t is_askiya_al(uint16_t id, uint16_t epoch, uint8_t robot, uint16_t adim);

/* Robot urunu aldi, isi birakamaz: istek silinir (Dispatcher baska robota
 * bakar). 1: istek vardi ve silindi. */
uint32_t is_askiya_reddet(uint16_t id, uint16_t epoch, uint8_t robot);

/* Robot hala bu isin sahibi mi (epoch ayni, durum ASSIGNED/IN_PROGRESS). */
uint32_t is_gecerli(uint16_t id, uint16_t epoch, uint8_t robot);

#endif /* IS_TABLOSU_H */
