/*
 * kripto.c - AES-128-GCM / HKDF-SHA-256 sarici, yazilim arka ucu
 *            (TF-PSA-Crypto 1.3.0, PSA API). Bkz. kripto.h.
 *
 * PSA cekirdegi butun sonucu (sifreli metin + etiket) tek tamponda ister;
 * arayuzde etiket ayridir. Ara tampon statiktir ve KILIT_KRIPTO altinda
 * kullanilir. Cozmede etiket tutmazsa PSA cikisa yazmaz; biz de cagiranin
 * tamponuna hicbir sey kopyalamayiz (dokuman: "Etiket dogrulanmadan duz
 * metne gore hicbir islem yapilmaz").
 */
#include "kripto.h"

#include <stddef.h>
#include <string.h>

#include "kilit.h"
#include "psa/crypto.h"

kripto_sayac_t g_kripto;

static uint8_t hazir;
static psa_key_id_t anahtar_id;         /* PSA_KEY_ID_NULL: anahtar yok */
static uint8_t ara[KRIPTO_AZAMI_VERI + KRIPTO_ETIKET_BOYU];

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
            g_kripto.seal++;
            sonuc = KRIPTO_TAMAM;
        }
        else
        {
            sonuc = (s != PSA_SUCCESS) ? psa_sonuc(s) : hata();
        }
        (void)memset(ara, 0, sizeof(ara));
        kilit_birak(KILIT_KRIPTO);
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
        static uint8_t cikis[KRIPTO_AZAMI_VERI];
        size_t uzunluk = 0U;
        psa_status_t s;

        if (n != 0U)
        {
            (void)memcpy(ara, sifreli, n);
        }
        (void)memcpy(&ara[n], etiket, KRIPTO_ETIKET_BOYU);
        s = psa_aead_decrypt(anahtar_id, PSA_ALG_GCM, nonce, KRIPTO_NONCE_BOYU,
                             aad, aad_n, ara, (size_t)n + KRIPTO_ETIKET_BOYU,
                             cikis, sizeof(cikis), &uzunluk);
        if ((s == PSA_SUCCESS) && (uzunluk == n))
        {
            if (n != 0U)
            {
                (void)memcpy(duz, cikis, n);
            }
            g_kripto.open++;
            sonuc = KRIPTO_TAMAM;
        }
        else
        {
            sonuc = (s != PSA_SUCCESS) ? psa_sonuc(s) : hata();
        }
        (void)memset(cikis, 0, sizeof(cikis));
        (void)memset(ara, 0, sizeof(ara));
        kilit_birak(KILIT_KRIPTO);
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
    return KRIPTO_YAZILIM;
}
