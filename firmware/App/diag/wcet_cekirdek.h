/*
 * wcet_cekirdek.h - F8 olcume dayali WCET: is basina C (calisilan sure) ve
 * R (serbest birakilmadan bitise kadar gecen sure)
 *
 * Tasarim dokumani "WCET analizi ve en kotu durum senaryosu":
 *  - DWT CYCCNT dongu sayaci; gorev degisimi kancalarinda (traceTASK_SWITCHED_IN
 *    / OUT) o anki deger okunur ve gorevin aktif isine eklenir: C yalnizca
 *    gorevin calistigi sure, R ise serbest birakilmadan bitise kadar gecen
 *    sure (ust oncelikli gorevlerin ve kesmelerin girisimi dahil).
 *  - Is sinirlari WCET_IS_BASLA / WCET_IS_BITIR ile isaretlenir: periyodik
 *    gorevde bir tur, olay gorevinde bir mesajin islenmesi bir istir.
 *  - Kutuphane gorevleri (EMAC, IP-task, Tmr Svc) degistirilmedigi icin
 *    "otomatik" modda olculur: is = hazir olmasindan bloke olmasina kadar.
 *  - Her gorev sinifi icin C_max, R_max, is sayisi, butce asimi
 *    (C > C_butce, BUDGET_OVERRUN) ve deadline kacirma (R > D) tutulur.
 *
 * Serbest birakilma ani: gorevin hazir listesine girdigi an
 * (traceMOVED_TASK_TO_READY_STATE). Is suruyorken gelen hazir olaylari
 * (ornegin mutex beklemesinden donus) yok sayilir. Gorev bloke olmadan
 * yeni ise baslarsa (kuyrukta zaten mesaj vardi) serbest = baslangic.
 *
 * Bu modul saf C'dir (donanim, FreeRTOS yok); zaman dongu sayisi olarak
 * verilir ve PC'de test edilir (test_wcet.c). Kart tarafi: wcet.c.
 */
#ifndef WCET_CEKIRDEK_H
#define WCET_CEKIRDEK_H

#include <stdint.h>

/* Gorev siniflari: zamanlama tablosunun satirlari. 0-11 ilk F8 surumunun
 * oncelik sirasi; 12 robot planlayicisi (F8, kontrol / planlama ayrimi)
 * sonradan eklendi. Oncelikler gorev_tablosu.h'dedir. */
#define WCET_SAFETY             0U
#define WCET_EMAC               1U
#define WCET_IP                 2U
#define WCET_TMRSVC             3U
#define WCET_MODBUS             4U
#define WCET_BUSROUTER          5U
#define WCET_NETTX              6U
#define WCET_DISPATCHER         7U
#define WCET_ROBOT              8U      /* 16 robot tek satir (en kotusu) */
#define WCET_WDGMGR             9U
#define WCET_LOGGER             10U
#define WCET_MONITOR            11U
#define WCET_PLANLAYICI         12U
#define WCET_SINIF_SAYISI       13U

/* Olculen gorevler (slot): robotlar 8..23, sonra WdgMgr, Logger, Monitor,
 * Planlayici. */
#define WCET_ROBOT_SAYISI       16U
#define WCET_SLOT_ROBOT0        8U
#define WCET_SLOT_WDGMGR        (WCET_SLOT_ROBOT0 + WCET_ROBOT_SAYISI)     /* 24 */
#define WCET_SLOT_LOGGER        (WCET_SLOT_WDGMGR + 1U)
#define WCET_SLOT_MONITOR       (WCET_SLOT_WDGMGR + 2U)
#define WCET_SLOT_PLANLAYICI    (WCET_SLOT_WDGMGR + 3U)                    /* 27 */
#define WCET_SLOT_SAYISI        (WCET_SLOT_WDGMGR + 4U)                    /* 28 */

/* wcet_c_bitir'in dondurdugu olaylar */
#define WCET_OLAY_ASIM          0x01U   /* C > C_butce (BUDGET_OVERRUN) */
#define WCET_OLAY_KACIRMA       0x02U   /* R > D                        */

typedef struct
{
    uint32_t butce_us;      /* C butcesi (dokuman, 0: denetim yok) */
    uint32_t d_us;          /* goreli deadline                     */
    uint8_t  oto;           /* 1: is = hazir -> bloke (makro yok)  */
} wcet_sinif_tanimi_t;

typedef struct
{
    uint32_t serbest;       /* hazir oldugu an (dongu)              */
    uint32_t iceri;         /* son calismaya baslama (dongu)        */
    uint32_t c;             /* suren isin calisma toplami (dongu)   */
    uint8_t  serbest_var;
    uint8_t  calisiyor;
    uint8_t  is_aktif;
    uint8_t  kayitli;
    uint32_t c_max;         /* dongu */
    uint32_t r_max;         /* dongu */
    uint32_t is_sayisi;
    uint16_t kacirma;       /* doyar */
    uint16_t asim;          /* doyar */
    uint16_t is_kesinti;    /* suren iste ust oncelikliye birakma (doyar) */
    uint16_t is_bloke;      /* suren iste beklemeye gecme (doyar)        */
} wcet_slot_t;

/* Bitmis bir is (log icin). */
typedef struct
{
    uint32_t c_us;
    uint32_t r_us;
} wcet_is_t;

typedef struct
{
    uint32_t c_max_us;
    uint32_t r_max_us;
    uint32_t is_sayisi;
    uint16_t kacirma;
    uint16_t asim;
    uint16_t en_az_yigin;   /* kelime; sinifin en kotu gorevi (wcet.c doldurur) */
} wcet_sinif_ozet_t;

/* Yol planlama olcumu (F8). BFS (yol_bul / yol_en_yakin) suresi gorevin
 * kendi calisma suresidir (ust oncelikli gorevlerin girisimi haric). "Is
 * basina BFS": bir planlayici isinde (robotun bir yol istegi) yapilan BFS
 * sayisinin en buyugu. Planlayici alanlari planlayicidan gelir (wcet.c
 * doldurur). */
typedef struct
{
    uint32_t bfs_max_us;
    uint32_t bfs_cagri;
    uint16_t is_bfs_max;
    uint16_t birikme_max;   /* ayni anda bekleyen en cok istek (N)     */
    uint32_t sunulan;       /* planlanan istek                         */
    uint32_t bekleme_max_us;/* istekten sonuca en uzun                 */
    uint16_t bayat;         /* is degismis, sonuc atildi               */
    uint16_t yolsuz;        /* yol bulunamadi                          */
    uint16_t gec;           /* bekleme > PLAN_BEKLEME_SINIRI           */
    uint8_t  t_ms;          /* cerceve periyodu (0: planlayici yok)    */
    uint8_t  parti;         /* cerceve basina en fazla arama (b)       */
} wcet_plan_ozet_t;

typedef struct
{
    wcet_sinif_ozet_t sinif[WCET_SINIF_SAYISI];
    wcet_plan_ozet_t plan;
    uint32_t sure_s;        /* son sifirlamadan beri       */
    uint16_t cpu_max_binde; /* son sifirlamadan beri       */
    uint16_t sifirlama;     /* sifirlama sayaci (doyar)    */
    uint8_t  soguk;         /* 1: soguk cache (WCET derlemesi) */
} wcet_ozet_t;

extern const wcet_sinif_tanimi_t wcet_siniflar[WCET_SINIF_SAYISI];

/* Slotun sinifi; gecersiz slotta WCET_SINIF_SAYISI. */
uint8_t wcet_slot_sinifi(uint8_t slot);

/* Butun durumu ve istatistigi sifirlar. mhz: dongu / us (0 ise 1). */
void wcet_c_baslat(uint32_t mhz);

/* Yalnizca istatistikleri sifirlar; suren isler olculmeye devam eder. */
void wcet_c_sifirla(void);

/* Slot olculecek (kayitsiz slotun olaylari yok sayilir). */
void wcet_c_kaydet(uint8_t slot);

/* Cekirdek olaylari (gorev degisimi ve hazir listesi). bloke: gorev
 * hazir listesinde degil (beklemeye gecti). */
void wcet_c_hazir(uint8_t slot, uint32_t t);
void wcet_c_iceri(uint8_t slot, uint32_t t);
void wcet_c_disari(uint8_t slot, uint32_t t, uint32_t bloke);

/* Is sinirlari (calisan gorevin kendisi cagirir). bitir: WCET_OLAY_*;
 * is != NULL ise biten isin C ve R'si (us) yazilir. */
void wcet_c_basla(uint8_t slot, uint32_t t);
uint32_t wcet_c_bitir(uint8_t slot, uint32_t t, wcet_is_t *is);

/* Suren isin su ana kadarki calisma suresi (dongu); is yoksa 0. Gorevin
 * kendi icindeki bir bolumu (BFS) olcmek icin iki okuma farki alinir. */
uint32_t wcet_c_is_c(uint8_t slot, uint32_t t);

/* Suren iste gorevin kac kez kesildigi / beklemeye gectigi (tani). */
void wcet_c_is_sayac(uint8_t slot, uint32_t *kesinti, uint32_t *bloke);

/* Bir BFS (dongu, gorevin kendi calismasi) ve bir isteki BFS sayisi. */
void wcet_c_bfs(uint32_t dongu);
void wcet_c_is_bfs(uint32_t n);

/* Sinif ozetleri (us). Robotlar: C_max / R_max en kotusu, sayaclar toplam.
 * plan: yalnizca bfs_max_us, bfs_cagri, is_bfs_max yazilir.
 * en_az_yigin, sure_s, cpu_max_binde, sifirlama, soguk dokunulmaz. */
void wcet_c_ozet(wcet_ozet_t *o);

/* Ham slot (test ve kart sarmalayicisi icin); gecersizde NULL. */
const wcet_slot_t *wcet_c_slot(uint8_t slot);

#endif /* WCET_CEKIRDEK_H */
