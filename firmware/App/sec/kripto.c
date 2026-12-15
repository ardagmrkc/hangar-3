/*
 * kripto.c - AES-128-GCM / HKDF-SHA-256 sarici: yazilim (TF-PSA-Crypto
 *            1.3.0, PSA API) ve donanim (H753 CRYP, kripto_cryp.c) arka
 *            uclari, acilis oz testi ve olcumu. Bkz. kripto.h.
 *
 * PSA cekirdegi butun sonucu (sifreli metin + etiket) tek tamponda ister;
 * arayuzde etiket ayridir. Ara tamponlar statiktir ve KILIT_KRIPTO altinda
 * kullanilir. Cozmede etiket tutmazsa cagiranin tamponuna hicbir sey
 * kopyalanmaz (dokuman: "Etiket dogrulanmadan duz metne gore hicbir islem
 * yapilmaz"): PSA cikisa zaten yazmaz; CRYP cozulen metni ic tampona yazar,
 * etiket sabit surede karsilastirilir ve yalnizca tutarsa kopyalanir.
 * HKDF her zaman yazilimdadir (CRYP'te SHA-256 yok; HASH birimi kullanilmaz,
 * oturum basina bir kez calisir).
 */
#include "kripto.h"

#include <stddef.h>
#include <string.h>

#include "kilit.h"
#include "kripto_cryp.h"
#include "psa/crypto.h"

/* 0: oz test gecse de CRYP kullanilmaz (karsilastirma icin; olcum yine de
 * iki arka ucu kosar). */
#ifndef HNG_KRIPTO_CRYP
#define HNG_KRIPTO_CRYP     1
#endif

#define OLCUM_POSTA_AAD     15U     /* VER, DIR, CTR, Unit, SID (oturum.c)       */
#define OLCUM_POSTA_COZ     118U    /* posta kutusunun en uzun sifreli metni      */
#define OLCUM_POSTA_YANIT   3U
#define OLCUM_TLM_AAD       430U    /* 446 baytlik cerceve - 16 baytlik etiket    */
#define OZ_AZAMI_VERI       64U

kripto_sayac_t g_kripto;

static uint8_t hazir;
static psa_key_id_t anahtar_id;         /* PSA_KEY_ID_NULL: anahtar yok */
static uint8_t ara[KRIPTO_AZAMI_VERI + KRIPTO_ETIKET_BOYU];
static uint8_t cozulen[KRIPTO_AZAMI_VERI];
static uint8_t donanim_anahtari[KRIPTO_ANAHTAR_BOYU];  /* CRYP her cagrida yukler */
static uint8_t donanim_var;
static kripto_arka_uc_t etkin = KRIPTO_YAZILIM;
static kripto_olcum_t olcum;

/* ---- Kutuphanenin bellek kancalari (hng_kripto_config.h) */

void *kripto_calloc(size_t adet, size_t boyut)
{
    (void)adet;
    (void)boyut;
    g_kripto.calloc_red++;
    return NULL;
}

void kripto_free(void *p)
{
    (void)p;
}

/* ---- Yardimcilar */

static kripto_sonuc_t psa_sonuc(psa_status_t s)
{
    kripto_sonuc_t sonuc = KRIPTO_TAMAM;

    if (s == PSA_ERROR_INVALID_SIGNATURE)
    {
        g_kripto.etiket_hatasi++;
        sonuc = KRIPTO_ETIKET;
    }
    else if (s != PSA_SUCCESS)
    {
        g_kripto.hata++;
        g_kripto.son_psa = (int32_t)s;
        sonuc = KRIPTO_HATA;
    }
    else
    {
        /* tamam */
    }
    return sonuc;
}

static kripto_sonuc_t hata(void)
{
    g_kripto.hata++;
    return KRIPTO_HATA;
}

/* PSA sonucunu sayac artirmadan cevirir (cekirdek: oz test ve olcum de
 * kullanir; sayaclar yalnizca arayuz cagrilarini sayar). */
static kripto_sonuc_t psa_cevir(psa_status_t s)
{
    kripto_sonuc_t sonuc = KRIPTO_TAMAM;

    if (s == PSA_ERROR_INVALID_SIGNATURE)
    {
        sonuc = KRIPTO_ETIKET;
    }
    else if (s != PSA_SUCCESS)
    {
        g_kripto.son_psa = (int32_t)s;
        sonuc = KRIPTO_HATA;
    }
    else
    {
        /* tamam */
    }
    return sonuc;
}

static void say(kripto_sonuc_t sonuc, uint32_t *basarili)
{
    if (sonuc == KRIPTO_TAMAM)
    {
        (*basarili)++;
    }
    else if (sonuc == KRIPTO_ETIKET)
    {
        g_kripto.etiket_hatasi++;
    }
    else
    {
        g_kripto.hata++;
    }
}

/* ---- Cekirdek: denetimsiz, kilitsiz, sayacsiz. Cagiran KILIT_KRIPTO'yu
 *      tutar, girdileri ve anahtarin yuklu oldugunu denetlemistir. */

static kripto_sonuc_t ic_seal(kripto_arka_uc_t arka_uc, const uint8_t nonce[KRIPTO_NONCE_BOYU],
                              const uint8_t *aad, uint32_t aad_n,
                              const uint8_t *duz, uint32_t n,
                              uint8_t *sifreli, uint8_t etiket[KRIPTO_ETIKET_BOYU])
{
    kripto_sonuc_t sonuc;

    if (arka_uc == KRIPTO_DONANIM)
    {
        sonuc = cryp_gcm(1U, donanim_anahtari, nonce, aad, aad_n, duz, n, sifreli, etiket);
    }
    else
    {
        size_t uzunluk = 0U;
        psa_status_t const s = psa_aead_encrypt(anahtar_id, PSA_ALG_GCM,
                                                nonce, KRIPTO_NONCE_BOYU,
                                                aad, aad_n, duz, n,
                                                ara, sizeof(ara), &uzunluk);

        if ((s == PSA_SUCCESS) && (uzunluk == ((size_t)n + KRIPTO_ETIKET_BOYU)))
        {
            if (n != 0U)
            {
                (void)memcpy(sifreli, ara, n);
            }
            (void)memcpy(etiket, &ara[n], KRIPTO_ETIKET_BOYU);
            sonuc = KRIPTO_TAMAM;
        }
        else
        {
            sonuc = (s != PSA_SUCCESS) ? psa_cevir(s) : KRIPTO_HATA;
        }
        (void)memset(ara, 0, sizeof(ara));
    }
    return sonuc;
}

static kripto_sonuc_t ic_open(kripto_arka_uc_t arka_uc, const uint8_t nonce[KRIPTO_NONCE_BOYU],
                              const uint8_t *aad, uint32_t aad_n,
                              const uint8_t *sifreli, uint32_t n,
                              const uint8_t etiket[KRIPTO_ETIKET_BOYU], uint8_t *duz)
{
    kripto_sonuc_t sonuc;

    if (arka_uc == KRIPTO_DONANIM)
    {
        uint8_t hesap[KRIPTO_ETIKET_BOYU];

        sonuc = cryp_gcm(0U, donanim_anahtari, nonce, aad, aad_n, sifreli, n, cozulen, hesap);
        if ((sonuc == KRIPTO_TAMAM) && (kripto_esit(hesap, etiket, KRIPTO_ETIKET_BOYU) == 0U))
        {
            sonuc = KRIPTO_ETIKET;
        }
        (void)memset(hesap, 0, sizeof(hesap));
    }
    else
    {
        size_t uzunluk = 0U;
        psa_status_t s;

        if (n != 0U)
        {
            (void)memcpy(ara, sifreli, n);
        }
        (void)memcpy(&ara[n], etiket, KRIPTO_ETIKET_BOYU);
        s = psa_aead_decrypt(anahtar_id, PSA_ALG_GCM, nonce, KRIPTO_NONCE_BOYU,
                             aad, aad_n, ara, (size_t)n + KRIPTO_ETIKET_BOYU,
                             cozulen, sizeof(cozulen), &uzunluk);
        if ((s == PSA_SUCCESS) && (uzunluk == n))
        {
            sonuc = KRIPTO_TAMAM;
        }
        else
        {
            sonuc = (s != PSA_SUCCESS) ? psa_cevir(s) : KRIPTO_HATA;
        }
        (void)memset(ara, 0, sizeof(ara));
    }
    if ((sonuc == KRIPTO_TAMAM) && (n != 0U))
    {
        (void)memcpy(duz, cozulen, n);
    }
    (void)memset(cozulen, 0, sizeof(cozulen));
    return sonuc;
}

/* ---- Acilis: CRYP oz testi ve olcum */

static void donanimi_dene(void)
{
    olcum.cryp_durum = (uint16_t)KRIPTO_CRYP_YOK;
    olcum.oz_test = KRIPTO_OZ_TEST_YOK;
    if (cryp_hazirla() != 0U)
    {
        donanim_var = 1U;
        olcum.revizyon = (uint16_t)cryp_revizyon();
        olcum.oz_test = (uint16_t)kripto_oz_test(KRIPTO_DONANIM);
        if (olcum.oz_test != 0U)
        {
            olcum.cryp_durum = (uint16_t)KRIPTO_CRYP_TEST_KALDI;
        }
        else if (HNG_KRIPTO_CRYP != 0)
        {
            olcum.cryp_durum = (uint16_t)KRIPTO_CRYP_ETKIN;
            etkin = KRIPTO_DONANIM;
        }
        else
        {
            olcum.cryp_durum = (uint16_t)KRIPTO_CRYP_KAPALI;
        }
    }
}

static kripto_sonuc_t is_kos(kripto_arka_uc_t arka_uc, uint32_t is, const uint8_t *nonce,
                             const uint8_t *aad, const uint8_t *veri, const uint8_t *sifreli,
                             const uint8_t *sifreli_etiket, uint8_t *cikis, uint8_t *etiket)
{
    kripto_sonuc_t sonuc;

    if (is == KRIPTO_IS_POSTA_COZ)
    {
        sonuc = ic_open(arka_uc, nonce, aad, OLCUM_POSTA_AAD, sifreli, OLCUM_POSTA_COZ,
                        sifreli_etiket, cikis);
    }
    else if (is == KRIPTO_IS_POSTA_SIFRELE)
    {
        sonuc = ic_seal(arka_uc, nonce, aad, OLCUM_POSTA_AAD, veri, OLCUM_POSTA_YANIT, cikis, etiket);
    }
    else
    {
        sonuc = ic_seal(arka_uc, nonce, aad, OLCUM_TLM_AAD, NULL, 0U, NULL, etiket);
    }
    return sonuc;
}

/* Her is ve arka uc icin once KRIPTO_OLCUM_TEKRAR soguk (onbellek her
 * denemeden once bosaltilir), sonra o kadar sicak deneme. Donanim yalnizca
 * oz testi gectiyse olculur (HNG_KRIPTO_CRYP 0 olsa bile). */
static void olc(void)
{
    static const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU] =
    {
        0x4FU, 0x6CU, 0x63U, 0x75U, 0x6DU, 0x20U, 0x61U, 0x6EU,
        0x61U, 0x68U, 0x74U, 0x61U, 0x72U, 0x69U, 0x20U, 0x31U
    };
    static const uint8_t nonce[KRIPTO_NONCE_BOYU] =
    {
        0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x01U, 0x00U, 0x00U, 0x00U, 0x01U
    };
    static uint8_t aad[OLCUM_TLM_AAD];
    static uint8_t veri[OLCUM_POSTA_COZ];
    static uint8_t sifreli[OLCUM_POSTA_COZ];
    static uint8_t cikis[OLCUM_POSTA_COZ];
    uint8_t sifreli_etiket[KRIPTO_ETIKET_BOYU];
    uint8_t etiket[KRIPTO_ETIKET_BOYU];
    uint32_t i;
    uint32_t a;

    if ((kripto_dongu_ac() == 0U) || (kripto_anahtar_yaz(anahtar) != KRIPTO_TAMAM) ||
        (kilit_al(KILIT_KRIPTO) == 0U))
    {
        return;
    }
    for (i = 0U; i < OLCUM_TLM_AAD; i++)
    {
        aad[i] = (uint8_t)(i * 7U);
    }
    for (i = 0U; i < OLCUM_POSTA_COZ; i++)
    {
        veri[i] = (uint8_t)(i * 13U);
    }
    /* 118 baytlik cozme gecerli bir istekle olculur: etiket tutar, duz
     * metin kopyalanir (en uzun yol). */
    if (ic_seal(KRIPTO_YAZILIM, nonce, aad, OLCUM_POSTA_AAD, veri, OLCUM_POSTA_COZ, sifreli,
                sifreli_etiket) == KRIPTO_TAMAM)
    {
        for (a = 0U; a < KRIPTO_ARKA_UC_SAYISI; a++)
        {
            uint32_t is;

            if ((a == (uint32_t)KRIPTO_DONANIM) && ((donanim_var == 0U) || (olcum.oz_test != 0U)))
            {
                continue;
            }
            for (is = 0U; is < KRIPTO_OLCUM_IS; is++)
            {
                uint32_t soguk_max = 0U;
                uint32_t sicak_min = 0xFFFFFFFFU;
                uint32_t t;

                for (t = 0U; t < (2U * KRIPTO_OLCUM_TEKRAR); t++)
                {
                    uint32_t const soguk = (t < KRIPTO_OLCUM_TEKRAR) ? 1U : 0U;
                    uint32_t bas;
                    uint32_t d;

                    if (soguk != 0U)
                    {
                        kripto_onbellek_bosalt();
                    }
                    bas = kripto_dongu();
                    (void)is_kos((kripto_arka_uc_t)a, is, nonce, aad, veri, sifreli, sifreli_etiket,
                                 cikis, etiket);
                    d = kripto_dongu() - bas;
                    if ((soguk != 0U) && (d > soguk_max))
                    {
                        soguk_max = d;
                    }
                    if ((soguk == 0U) && (d < sicak_min))
                    {
                        sicak_min = d;
                    }
                }
                olcum.sure[is][a].soguk_max = soguk_max;
                olcum.sure[is][a].sicak_min = sicak_min;
            }
        }
        olcum.tekrar = (uint16_t)KRIPTO_OLCUM_TEKRAR;
        olcum.mhz = (uint16_t)kripto_dongu_mhz();
    }
    (void)memset(cikis, 0, sizeof(cikis));
    kilit_birak(KILIT_KRIPTO);
    kripto_anahtar_sil();
}

/* ---- Arayuz */

kripto_sonuc_t kripto_baslat(void)
{
    psa_status_t s = PSA_SUCCESS;

    if (hazir == 0U)
    {
        s = psa_crypto_init();
        if (s == PSA_SUCCESS)
        {
            hazir = 1U;
            donanimi_dene();
            olc();
        }
    }
    return psa_sonuc(s);
}

kripto_sonuc_t kripto_anahtar_yaz(const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU])
{
    kripto_sonuc_t sonuc = KRIPTO_HATA;

    if ((hazir != 0U) && (anahtar != NULL) && (kilit_al(KILIT_KRIPTO) != 0U))
    {
        psa_key_attributes_t ozellik = PSA_KEY_ATTRIBUTES_INIT;
        psa_key_id_t yeni = PSA_KEY_ID_NULL;
        psa_status_t s;

        psa_set_key_type(&ozellik, PSA_KEY_TYPE_AES);
        psa_set_key_bits(&ozellik, 128U);
        psa_set_key_usage_flags(&ozellik, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
        psa_set_key_algorithm(&ozellik, PSA_ALG_GCM);

        if (anahtar_id != PSA_KEY_ID_NULL)
        {
            (void)psa_destroy_key(anahtar_id);
            anahtar_id = PSA_KEY_ID_NULL;
        }
        s = psa_import_key(&ozellik, anahtar, KRIPTO_ANAHTAR_BOYU, &yeni);
        if (s == PSA_SUCCESS)
        {
            anahtar_id = yeni;
            (void)memcpy(donanim_anahtari, anahtar, KRIPTO_ANAHTAR_BOYU);
        }
        psa_reset_key_attributes(&ozellik);
        kilit_birak(KILIT_KRIPTO);
        sonuc = psa_sonuc(s);
    }
    else
    {
        sonuc = hata();
    }
    return sonuc;
}

void kripto_anahtar_sil(void)
{
    if ((anahtar_id != PSA_KEY_ID_NULL) && (kilit_al(KILIT_KRIPTO) != 0U))
    {
        (void)psa_destroy_key(anahtar_id);
        anahtar_id = PSA_KEY_ID_NULL;
        (void)memset(donanim_anahtari, 0, sizeof(donanim_anahtari));
        kilit_birak(KILIT_KRIPTO);
    }
}

kripto_sonuc_t crypto_gcm_seal(const uint8_t nonce[KRIPTO_NONCE_BOYU],
                               const uint8_t *aad, uint32_t aad_n,
                               const uint8_t *duz, uint32_t n,
                               uint8_t *sifreli, uint8_t etiket[KRIPTO_ETIKET_BOYU])
{
    kripto_sonuc_t sonuc;

    if ((nonce == NULL) || (etiket == NULL) || (n > KRIPTO_AZAMI_VERI) ||
        (aad_n > KRIPTO_AZAMI_AAD) || ((aad == NULL) && (aad_n != 0U)) ||
        ((n != 0U) && ((duz == NULL) || (sifreli == NULL))))
    {
        sonuc = hata();
    }
    else if ((anahtar_id == PSA_KEY_ID_NULL) || (kilit_al(KILIT_KRIPTO) == 0U))
    {
        sonuc = hata();
    }
    else
    {
        sonuc = ic_seal(etkin, nonce, aad, aad_n, duz, n, sifreli, etiket);
        kilit_birak(KILIT_KRIPTO);
        say(sonuc, &g_kripto.seal);
    }
    return sonuc;
}

kripto_sonuc_t crypto_gcm_open(const uint8_t nonce[KRIPTO_NONCE_BOYU],
                               const uint8_t *aad, uint32_t aad_n,
                               const uint8_t *sifreli, uint32_t n,
                               const uint8_t etiket[KRIPTO_ETIKET_BOYU], uint8_t *duz)
{
    kripto_sonuc_t sonuc;

    if ((nonce == NULL) || (etiket == NULL) || (n > KRIPTO_AZAMI_VERI) ||
        (aad_n > KRIPTO_AZAMI_AAD) || ((aad == NULL) && (aad_n != 0U)) ||
        ((n != 0U) && ((duz == NULL) || (sifreli == NULL))))
    {
        sonuc = hata();
    }
    else if ((anahtar_id == PSA_KEY_ID_NULL) || (kilit_al(KILIT_KRIPTO) == 0U))
    {
        sonuc = hata();
    }
    else
    {
        sonuc = ic_open(etkin, nonce, aad, aad_n, sifreli, n, etiket, duz);
        kilit_birak(KILIT_KRIPTO);
        say(sonuc, &g_kripto.open);
    }
    return sonuc;
}

/* HMAC-SHA-256(anahtar, veri): anahtar gecici bir yuvaya alinir, sonra
 * silinir. KILIT_KRIPTO cagirani tarafindan tutulur. */
static psa_status_t hmac(const uint8_t *anahtar, uint32_t anahtar_n,
                         const uint8_t *veri, uint32_t veri_n, uint8_t cikis[32])
{
    psa_key_attributes_t ozellik = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id = PSA_KEY_ID_NULL;
    size_t uzunluk = 0U;
    psa_status_t s;

    psa_set_key_type(&ozellik, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&ozellik, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&ozellik, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    s = psa_import_key(&ozellik, anahtar, anahtar_n, &id);
    if (s == PSA_SUCCESS)
    {
        s = psa_mac_compute(id, PSA_ALG_HMAC(PSA_ALG_SHA_256), veri, veri_n, cikis, 32U, &uzunluk);
        (void)psa_destroy_key(id);
        if ((s == PSA_SUCCESS) && (uzunluk != 32U))
        {
            s = PSA_ERROR_GENERIC_ERROR;
        }
    }
    psa_reset_key_attributes(&ozellik);
    return s;
}

/* RFC 5869: PRK = HMAC(tuz, IKM); OKM = T(1) = HMAC(PRK, bilgi || 0x01).
 * cikis_n <= 32 oldugu icin tek blok yeter. Tuz verilmezse 32 sifir bayt
 * (RFC 5869 2.2). Statik anahtar yuvasi 32 bayt: tuz <= 32 bayt. */
kripto_sonuc_t kripto_hkdf(const uint8_t *ikm, uint32_t ikm_n,
                           const uint8_t *tuz, uint32_t tuz_n,
                           const uint8_t *bilgi, uint32_t bilgi_n,
                           uint8_t *cikis, uint32_t cikis_n)
{
    static const uint8_t sifir_tuz[32] = { 0U };
    kripto_sonuc_t sonuc;

    if ((hazir == 0U) || (ikm == NULL) || (ikm_n == 0U) || (cikis == NULL) ||
        (cikis_n == 0U) || (cikis_n > 32U) || (tuz_n > 32U) || (bilgi_n > KRIPTO_HKDF_AZAMI_BILGI) ||
        ((tuz == NULL) && (tuz_n != 0U)) || ((bilgi == NULL) && (bilgi_n != 0U)))
    {
        sonuc = hata();
    }
    else if (kilit_al(KILIT_KRIPTO) == 0U)
    {
        sonuc = hata();
    }
    else
    {
        static uint8_t ek[KRIPTO_HKDF_AZAMI_BILGI + 1U];
        uint8_t prk[32];
        uint8_t t1[32];
        psa_status_t s = (tuz_n != 0U) ? hmac(tuz, tuz_n, ikm, ikm_n, prk)
                                       : hmac(sifir_tuz, sizeof(sifir_tuz), ikm, ikm_n, prk);

        if (s == PSA_SUCCESS)
        {
            if (bilgi_n != 0U)
            {
                (void)memcpy(ek, bilgi, bilgi_n);
            }
            ek[bilgi_n] = 0x01U;
            s = hmac(prk, sizeof(prk), ek, bilgi_n + 1U, t1);
        }
        if (s == PSA_SUCCESS)
        {
            (void)memcpy(cikis, t1, cikis_n);
        }
        (void)memset(prk, 0, sizeof(prk));
        (void)memset(t1, 0, sizeof(t1));
        (void)memset(ek, 0, sizeof(ek));
        kilit_birak(KILIT_KRIPTO);
        sonuc = psa_sonuc(s);
    }
    return sonuc;
}

uint32_t kripto_esit(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    uint8_t fark = 0U;
    uint32_t i;

    for (i = 0U; i < n; i++)
    {
        fark = (uint8_t)(fark | (uint8_t)(a[i] ^ b[i]));
    }
    return (fark == 0U) ? 1U : 0U;
}

kripto_arka_uc_t kripto_arka_uc(void)
{
    return etkin;
}

/* ---- Oz test: NIST GCM (McGrew-Viega) test durumu 2 ve 4, posta kutusu
 *      bicimi (3 bayt, AAD 15: eksik son blok, NPBLB) ve telemetri bicimi
 *      (yalnizca AAD, 30 bayt). Beklenenler Python cryptography ile de
 *      dogrulandi. */

typedef struct
{
    const uint8_t *anahtar;
    const uint8_t *nonce;
    const uint8_t *aad;
    uint32_t aad_n;
    const uint8_t *duz;
    const uint8_t *sifreli;
    uint32_t n;
    const uint8_t *etiket;
} oz_vektor_t;

static const uint8_t oz_sifir[16] = { 0U };
static const uint8_t oz_tc2_c[16] =
{
    0x03U, 0x88U, 0xDAU, 0xCEU, 0x60U, 0xB6U, 0xA3U, 0x92U, 0xF3U, 0x28U, 0xC2U, 0xB9U, 0x71U, 0xB2U, 0xFEU, 0x78U
};
static const uint8_t oz_tc2_t[16] =
{
    0xABU, 0x6EU, 0x47U, 0xD4U, 0x2CU, 0xECU, 0x13U, 0xBDU, 0xF5U, 0x3AU, 0x67U, 0xB2U, 0x12U, 0x57U, 0xBDU, 0xDFU
};
static const uint8_t oz_tc4_k[16] =
{
    0xFEU, 0xFFU, 0xE9U, 0x92U, 0x86U, 0x65U, 0x73U, 0x1CU, 0x6DU, 0x6AU, 0x8FU, 0x94U, 0x67U, 0x30U, 0x83U, 0x08U
};
static const uint8_t oz_tc4_iv[12] =
{
    0xCAU, 0xFEU, 0xBAU, 0xBEU, 0xFAU, 0xCEU, 0xDBU, 0xADU, 0xDEU, 0xCAU, 0xF8U, 0x88U
};
static const uint8_t oz_tc4_a[20] =
{
    0xFEU, 0xEDU, 0xFAU, 0xCEU, 0xDEU, 0xADU, 0xBEU, 0xEFU, 0xFEU, 0xEDU, 0xFAU, 0xCEU, 0xDEU, 0xADU, 0xBEU, 0xEFU,
    0xABU, 0xADU, 0xDAU, 0xD2U
};
static const uint8_t oz_tc4_p[60] =
{
    0xD9U, 0x31U, 0x32U, 0x25U, 0xF8U, 0x84U, 0x06U, 0xE5U, 0xA5U, 0x59U, 0x09U, 0xC5U, 0xAFU, 0xF5U, 0x26U, 0x9AU,
    0x86U, 0xA7U, 0xA9U, 0x53U, 0x15U, 0x34U, 0xF7U, 0xDAU, 0x2EU, 0x4CU, 0x30U, 0x3DU, 0x8AU, 0x31U, 0x8AU, 0x72U,
    0x1CU, 0x3CU, 0x0CU, 0x95U, 0x95U, 0x68U, 0x09U, 0x53U, 0x2FU, 0xCFU, 0x0EU, 0x24U, 0x49U, 0xA6U, 0xB5U, 0x25U,
    0xB1U, 0x6AU, 0xEDU, 0xF5U, 0xAAU, 0x0DU, 0xE6U, 0x57U, 0xBAU, 0x63U, 0x7BU, 0x39U
};
static const uint8_t oz_tc4_c[60] =
{
    0x42U, 0x83U, 0x1EU, 0xC2U, 0x21U, 0x77U, 0x74U, 0x24U, 0x4BU, 0x72U, 0x21U, 0xB7U, 0x84U, 0xD0U, 0xD4U, 0x9CU,
    0xE3U, 0xAAU, 0x21U, 0x2FU, 0x2CU, 0x02U, 0xA4U, 0xE0U, 0x35U, 0xC1U, 0x7EU, 0x23U, 0x29U, 0xACU, 0xA1U, 0x2EU,
    0x21U, 0xD5U, 0x14U, 0xB2U, 0x54U, 0x66U, 0x93U, 0x1CU, 0x7DU, 0x8FU, 0x6AU, 0x5AU, 0xACU, 0x84U, 0xAAU, 0x05U,
    0x1BU, 0xA3U, 0x0BU, 0x39U, 0x6AU, 0x0AU, 0xACU, 0x97U, 0x3DU, 0x58U, 0xE0U, 0x91U
};
static const uint8_t oz_tc4_t[16] =
{
    0x5BU, 0xC9U, 0x4FU, 0xBCU, 0x32U, 0x21U, 0xA5U, 0xDBU, 0x94U, 0xFAU, 0xE9U, 0x5AU, 0xE7U, 0x12U, 0x1AU, 0x47U
};
/* anahtar 00..0F, nonce 20..2B, AAD 40..4E (15) / 60..7D (30) */
static const uint8_t oz_k[16] =
{
    0x00U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U, 0x09U, 0x0AU, 0x0BU, 0x0CU, 0x0DU, 0x0EU, 0x0FU
};
static const uint8_t oz_iv[12] =
{
    0x20U, 0x21U, 0x22U, 0x23U, 0x24U, 0x25U, 0x26U, 0x27U, 0x28U, 0x29U, 0x2AU, 0x2BU
};
static const uint8_t oz_a15[15] =
{
    0x40U, 0x41U, 0x42U, 0x43U, 0x44U, 0x45U, 0x46U, 0x47U, 0x48U, 0x49U, 0x4AU, 0x4BU, 0x4CU, 0x4DU, 0x4EU
};
static const uint8_t oz_p3[3] = { 0x7AU, 0x01U, 0x02U };
static const uint8_t oz_c3[3] = { 0xBAU, 0xF4U, 0x10U };
static const uint8_t oz_t3[16] =
{
    0x05U, 0x27U, 0xE2U, 0x3FU, 0x54U, 0x57U, 0x07U, 0x3FU, 0xE8U, 0xEBU, 0x84U, 0x55U, 0x26U, 0xB4U, 0x3AU, 0xCDU
};
static const uint8_t oz_a30[30] =
{
    0x60U, 0x61U, 0x62U, 0x63U, 0x64U, 0x65U, 0x66U, 0x67U, 0x68U, 0x69U, 0x6AU, 0x6BU, 0x6CU, 0x6DU, 0x6EU, 0x6FU,
    0x70U, 0x71U, 0x72U, 0x73U, 0x74U, 0x75U, 0x76U, 0x77U, 0x78U, 0x79U, 0x7AU, 0x7BU, 0x7CU, 0x7DU
};
static const uint8_t oz_t30[16] =
{
    0x37U, 0x13U, 0xB6U, 0x44U, 0x5BU, 0xD8U, 0x84U, 0x6AU, 0x95U, 0xF9U, 0x6FU, 0x27U, 0x20U, 0x4AU, 0xACU, 0x01U
};

static const oz_vektor_t oz_vektorleri[] =
{
    { oz_sifir, oz_sifir, NULL, 0U, oz_sifir, oz_tc2_c, 16U, oz_tc2_t },
    { oz_tc4_k, oz_tc4_iv, oz_tc4_a, 20U, oz_tc4_p, oz_tc4_c, 60U, oz_tc4_t },
    { oz_k, oz_iv, oz_a15, 15U, oz_p3, oz_c3, 3U, oz_t3 },
    { oz_k, oz_iv, oz_a30, 30U, NULL, NULL, 0U, oz_t30 }
};

#define OZ_VEKTOR_SAYISI    (sizeof(oz_vektorleri) / sizeof(oz_vektorleri[0]))
#define OZ_BOZUK_DOLGU      0xA5U

static uint32_t oz_esit(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    return ((n == 0U) || (memcmp(a, b, n) == 0)) ? 1U : 0U;
}

/* Bir vektorun uc denetimi: 0 gecti, 1 sifreleme, 2 cozme, 3 bozuk etiket. */
static uint32_t oz_vektor(kripto_arka_uc_t arka_uc, const oz_vektor_t *v)
{
    uint8_t cikis[OZ_AZAMI_VERI];
    uint8_t etiket[KRIPTO_ETIKET_BOYU];
    uint32_t kalan = 0U;
    uint32_t i;

    if (ic_seal(arka_uc, v->nonce, v->aad, v->aad_n, v->duz, v->n, cikis, etiket) != KRIPTO_TAMAM ||
        (oz_esit(cikis, v->sifreli, v->n) == 0U) || (oz_esit(etiket, v->etiket, KRIPTO_ETIKET_BOYU) == 0U))
    {
        kalan = 1U;
    }
    else if ((ic_open(arka_uc, v->nonce, v->aad, v->aad_n, v->sifreli, v->n, v->etiket, cikis) !=
              KRIPTO_TAMAM) || (oz_esit(cikis, v->duz, v->n) == 0U))
    {
        kalan = 2U;
    }
    else
    {
        (void)memcpy(etiket, v->etiket, KRIPTO_ETIKET_BOYU);
        etiket[KRIPTO_ETIKET_BOYU - 1U] ^= 0x01U;
        (void)memset(cikis, OZ_BOZUK_DOLGU, sizeof(cikis));
        if (ic_open(arka_uc, v->nonce, v->aad, v->aad_n, v->sifreli, v->n, etiket, cikis) != KRIPTO_ETIKET)
        {
            kalan = 3U;
        }
        for (i = 0U; (i < v->n) && (kalan == 0U); i++)
        {
            if (cikis[i] != OZ_BOZUK_DOLGU)
            {
                kalan = 3U;     /* etiket tutmadigi halde cikisa yazildi */
            }
        }
    }
    (void)memset(cikis, 0, sizeof(cikis));
    return kalan;
}

uint32_t kripto_oz_test(kripto_arka_uc_t arka_uc)
{
    uint32_t kalan = 0U;
    uint32_t v;

    if ((hazir == 0U) || ((arka_uc == KRIPTO_DONANIM) && (donanim_var == 0U)))
    {
        kalan = 1U;
    }
    for (v = 0U; (v < OZ_VEKTOR_SAYISI) && (kalan == 0U); v++)
    {
        if (kripto_anahtar_yaz(oz_vektorleri[v].anahtar) != KRIPTO_TAMAM)
        {
            kalan = (3U * v) + 1U;
        }
        else if (kilit_al(KILIT_KRIPTO) == 0U)
        {
            kalan = (3U * v) + 1U;
        }
        else
        {
            uint32_t const k = oz_vektor(arka_uc, &oz_vektorleri[v]);

            kilit_birak(KILIT_KRIPTO);
            if (k != 0U)
            {
                kalan = (3U * v) + k;
            }
        }
    }
    kripto_anahtar_sil();
    return kalan;
}

const kripto_olcum_t *kripto_olcum(void)
{
    return &olcum;
}

void kripto_olcum_kodla(uint16_t r[KRIPTO_OLCUM_BOYU])
{
    uint32_t is;
    uint32_t a;

    (void)memset(r, 0, KRIPTO_OLCUM_BOYU * sizeof(uint16_t));
    r[KO_CRYP_DURUM] = olcum.cryp_durum;
    r[KO_OZ_TEST] = (hazir != 0U) ? olcum.oz_test : KRIPTO_OZ_TEST_YOK;
    r[KO_REVIZYON] = olcum.revizyon;
    r[KO_TEKRAR] = olcum.tekrar;
    r[KO_MHZ] = olcum.mhz;
    for (is = 0U; is < KRIPTO_OLCUM_IS; is++)
    {
        for (a = 0U; a < KRIPTO_ARKA_UC_SAYISI; a++)
        {
            kripto_sure_t const *s = &olcum.sure[is][a];
            uint32_t const b = KO_SURE + (4U * ((2U * is) + a));

            r[b] = (uint16_t)(s->soguk_max >> 16);
            r[b + 1U] = (uint16_t)s->soguk_max;
            r[b + 2U] = (uint16_t)(s->sicak_min >> 16);
            r[b + 3U] = (uint16_t)s->sicak_min;
        }
    }
}
