/*
 * kripto.h - AES-128-GCM ve HKDF-SHA-256 sarici (F7)
 *
 * Dokuman "Kriptolu haberlesme / Uygulama sirasi":
 *   1. crypto_gcm_seal() ve crypto_gcm_open() adli tek bir sarici arayuz,
 *   2. ilk surum yazilim GCM (TF-PSA-Crypto, PSA API), NIST GCM test
 *      vektorleriyle host'ta dogrulanir,
 *   3. ayni arayuzun arkasina H753'un CRYP birimi konur (kripto_arka_uc),
 *   4. iki uygulamanin WCET'i olculur.
 *
 * Tek bir oturum anahtari vardir (kripto_anahtar_yaz); GUI->MCU, MCU->GUI
 * ve telemetri ayni anahtari yon bayti farkli nonce'larla kullanir
 * (oturum.h). Etiket dogrulanmadan crypto_gcm_open duz metni yazmaz.
 *
 * Es zamanlilik: ModbusSrv (posta kutusu) ve NetTx (telemetri GMAC) ayni
 * PSA cekirdegini kullanir; her cagri KILIT_KRIPTO altinda calisir (kilit
 * sirasinin en sonunda; kripto kilidini tutarken baska kilit alinmaz).
 *
 * Bellek: PSA cekirdeginin calloc'u kripto_calloc'a baglidir ve hic bellek
 * vermez (dokuman: scheduler'dan sonra malloc yok); her deneme
 * g_kripto.calloc_red'de sayilir, sifir kalmalidir.
 *
 * Arka uc (madde 3-4): kripto_baslat ilk cagrida, zamanlayicidan once,
 *   1. CRYP birimini hazirlar ve kripto_oz_test'i donanimda kosar (NIST
 *      GCM test durumlari 2 ve 4, posta kutusu ve telemetri bicimindeki
 *      iki vektor; her biri sifreleme, cozme ve bozuk etiket). Gecerse ve
 *      HNG_KRIPTO_CRYP != 0 ise seal / open CRYP'e gecer; gecmezse yazilimda
 *      kalinir (dokuman: test vektorleri gecmeden degistirme).
 *   2. Dongu sayaci varsa iki arka ucun suresini uc is icin olcer
 *      (kripto_olcum_t): onbellek her denemeden once bosaltilarak en kotu
 *      (soguk) ve onbellek sicakken en iyi. Zamanlayicidan once kesmesiz
 *      kosar: olculen C'dir, R degil.
 * Oz test ve olcum kendi test anahtarlarini yazar ve sonunda siler; oturum
 * anahtari (oturum.c) bunlardan sonra yazilir.
 */
#ifndef KRIPTO_H
#define KRIPTO_H

#include <stdint.h>

#define KRIPTO_ANAHTAR_BOYU     16U     /* AES-128                              */
#define KRIPTO_NONCE_BOYU       12U
#define KRIPTO_ETIKET_BOYU      16U
#define KRIPTO_AZAMI_VERI       128U    /* sifrelenen en uzun duz metin         */
#define KRIPTO_AZAMI_AAD        1536U   /* telemetri cercevesi (GMAC) dahil     */
#define KRIPTO_HKDF_AZAMI_BILGI 64U

typedef enum
{
    KRIPTO_TAMAM  = 0,
    KRIPTO_ETIKET = 1,      /* etiket tutmadi: veri degistirilmis ya da anahtar yanlis */
    KRIPTO_HATA   = 2       /* baslatilmamis, anahtar yok, boyut, kilit, kutuphane    */
} kripto_sonuc_t;

typedef enum
{
    KRIPTO_YAZILIM = 0,     /* TF-PSA-Crypto                     */
    KRIPTO_DONANIM = 1      /* H753 CRYP (kripto_cryp.c, F7 sonu) */
} kripto_arka_uc_t;

#define KRIPTO_ARKA_UC_SAYISI   2U

typedef enum
{
    KRIPTO_CRYP_YOK        = 0,     /* birim yok (PC, simulator)              */
    KRIPTO_CRYP_ETKIN      = 1,     /* oz test gecti, seal / open CRYP'te     */
    KRIPTO_CRYP_TEST_KALDI = 2,     /* oz test kaldi: yazilim arka ucu        */
    KRIPTO_CRYP_KAPALI     = 3      /* oz test gecti, HNG_KRIPTO_CRYP 0       */
} kripto_cryp_durum_t;

/* Acilis olcumunun isleri (dokuman: en uzun yolu zorlayan girdiler) */
#define KRIPTO_IS_POSTA_COZ     0U  /* 118 bayt cozme, AAD 15 (en uzun istek)    */
#define KRIPTO_IS_POSTA_SIFRELE 1U  /* 3 bayt sifreleme, AAD 15 (MODE_SET yaniti) */
#define KRIPTO_IS_TLM_GMAC      2U  /* 446 baytlik 16 robotluk cerceve: AAD 430  */
#define KRIPTO_OLCUM_IS         3U
#define KRIPTO_OLCUM_TEKRAR     16U /* her is, arka uc ve onbellek durumu icin  */
#define KRIPTO_OZ_TEST_YOK      0xFFFFU

typedef struct
{
    uint32_t soguk_max;     /* onbellek bosaltilarak, en kotu (dongu)  */
    uint32_t sicak_min;     /* onbellek sicak, en iyi (dongu)          */
} kripto_sure_t;

typedef struct
{
    uint16_t cryp_durum;    /* kripto_cryp_durum_t                              */
    uint16_t oz_test;       /* donanim oz testi: 0 gecti, k: k. denetim kaldi    */
    uint16_t revizyon;      /* DBGMCU REV_ID (0x2003 rev V)                      */
    uint16_t tekrar;        /* KRIPTO_OLCUM_TEKRAR; 0: olcum yapilmadi           */
    uint16_t mhz;           /* dongu sayacinin frekansi                          */
    kripto_sure_t sure[KRIPTO_OLCUM_IS][KRIPTO_ARKA_UC_SAYISI];
} kripto_olcum_t;

/* Register blogu (regmap.h REG_IN_KRIPTO_OLCUM), 32 bit ust kelime once.
 * Sure kaydi i (is) ve a (arka uc) icin KO_SURE + 4 * (2i + a):
 * soguk_max (2 kelime), sicak_min (2 kelime). Yazilim arka ucu 0. */
#define KRIPTO_OLCUM_BOYU       32U
#define KO_CRYP_DURUM           0U
#define KO_OZ_TEST              1U
#define KO_REVIZYON             2U
#define KO_TEKRAR               3U
#define KO_MHZ                  4U
                                    /* 5-7 yedek */
#define KO_SURE                 8U  /* 8-31 */

typedef struct
{
    uint32_t seal;          /* basarili sifreleme                     */
    uint32_t open;          /* basarili cozme                         */
    uint32_t etiket_hatasi; /* crypto_gcm_open: KRIPTO_ETIKET          */
    uint32_t hata;          /* KRIPTO_HATA                             */
    uint32_t calloc_red;    /* kutuphanenin bellek istegi (0 olmali)   */
    int32_t  son_psa;       /* son PSA hata kodu (psa_status_t)        */
} kripto_sayac_t;

extern kripto_sayac_t g_kripto;

/* Bir kez, zamanlayicidan once (main) ya da test basinda: PSA cekirdegi
 * (rastgele sayi uretecini entropi kaynagindan tohumlar). */
kripto_sonuc_t kripto_baslat(void);

/* Oturum anahtarini yerlestirir (oncekini siler). */
kripto_sonuc_t kripto_anahtar_yaz(const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU]);

/* Anahtari siler; sonraki seal / open KRIPTO_HATA doner. */
void kripto_anahtar_sil(void);

/* AES-128-GCM sifreleme: sifreli[0..n-1] ve 16 bayt etiket. n <= 128;
 * n = 0 ise yalnizca etiket (GMAC). aad NULL olabilir (aad_n = 0). */
kripto_sonuc_t crypto_gcm_seal(const uint8_t nonce[KRIPTO_NONCE_BOYU],
                               const uint8_t *aad, uint32_t aad_n,
                               const uint8_t *duz, uint32_t n,
                               uint8_t *sifreli, uint8_t etiket[KRIPTO_ETIKET_BOYU]);

/* AES-128-GCM cozme: etiket tutarsa duz[0..n-1] yazilir, tutmazsa duz'a
 * hicbir sey yazilmaz ve KRIPTO_ETIKET doner. */
kripto_sonuc_t crypto_gcm_open(const uint8_t nonce[KRIPTO_NONCE_BOYU],
                               const uint8_t *aad, uint32_t aad_n,
                               const uint8_t *sifreli, uint32_t n,
                               const uint8_t etiket[KRIPTO_ETIKET_BOYU], uint8_t *duz);

/* HKDF-SHA-256 (RFC 5869): cikis_n bayt (<= 32), tuz <= 32 bayt, bilgi
 * <= KRIPTO_HKDF_AZAMI_BILGI bayt. Oturum anahtari turetimi. */
kripto_sonuc_t kripto_hkdf(const uint8_t *ikm, uint32_t ikm_n,
                           const uint8_t *tuz, uint32_t tuz_n,
                           const uint8_t *bilgi, uint32_t bilgi_n,
                           uint8_t *cikis, uint32_t cikis_n);

/* Iki tamponu sabit surede karsilastirir: esitse 1. */
uint32_t kripto_esit(const uint8_t *a, const uint8_t *b, uint32_t n);

/* Etkin arka uc: oz test gecerse KRIPTO_DONANIM. */
kripto_arka_uc_t kripto_arka_uc(void);

/* Oz test vektorlerini secilen arka ucta kosar: 0 hepsi gecti, k > 0 ilk
 * kalan denetim (vektor v icin 3v+1 sifreleme, 3v+2 cozme, 3v+3 bozuk
 * etiket). Yuklu anahtari siler: yalnizca oturumdan once ya da testte. */
uint32_t kripto_oz_test(kripto_arka_uc_t arka_uc);

/* Acilis olcumu ve oz test sonucu (kripto_baslat doldurur). */
const kripto_olcum_t *kripto_olcum(void);
void kripto_olcum_kodla(uint16_t r[KRIPTO_OLCUM_BOYU]);

#endif /* KRIPTO_H */
