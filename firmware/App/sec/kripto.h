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

/* Etkin arka uc (F7 sonu: CRYP; olcum icin degistirilebilir). */
kripto_arka_uc_t kripto_arka_uc(void);

#endif /* KRIPTO_H */
