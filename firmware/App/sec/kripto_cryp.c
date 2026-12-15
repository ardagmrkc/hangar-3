/*
 * kripto_cryp.c - H753 CRYP birimiyle AES-128-GCM (register seviyesi), DWT
 *                 dongu sayaci ve onbellek kancalari (F7). Bkz. kripto_cryp.h
 *
 * RM0433 "CRYP: GCM" sirasi, her cagrida bastan:
 *   1. hazirlik (GCM_CCMPH 00): anahtar K2-K3, IV = nonce || 00000002,
 *      CRYPEN = 1; birim H = E(K, 0) hesaplayip CRYPEN'i kendisi sifirlar.
 *   2. baslik (01): AAD 16 baytlik bloklar, son blok sifirla tamamlanir.
 *   3. yuk (10): her blok yazilir, cikis okunur. Sifrelemede eksik son
 *      blok icin NPBLB = dolgu bayti yazilir (rev V; rev Y'de bu alan yok
 *      ve etiket yanlis cikar: acilis oz testi bunu yakalar, kripto.c
 *      yazilim arka ucunda kalir). n = 0 ise (GMAC) bu faz atlanir.
 *   4. son (11, ALGODIR 0): len(A) || len(C) bit olarak; cikis etikettir.
 * DATATYPE 00 (kelime, takas yok): baytlar buyuk uclu kelimelere burada
 * paketlenir; anahtar ve IV register'lari da buyuk ucludur.
 * Her bekleme CRYP_BEKLEME_SINIRI ile sinirlidir (WCET kurali: sinirsiz
 * dongu yok); asilirsa birim kapatilir ve KRIPTO_HATA doner.
 * Islem bitince birim kapatilir ve anahtar register'lari sifirlanir.
 */
#include "kripto_cryp.h"

#include <stddef.h>
#include <string.h>

#include "stm32h7xx.h"

#define CRYP_BEKLEME_SINIRI 20000U          /* SR yoklamasi; blok basina ~100 dongu yeter */
#define BLOK                16U
#define CR_GCM              CRYP_CR_ALGOMODE_3                      /* ALGOMODE 01000 */
#define FAZ_HAZIRLIK        0U
#define FAZ_BASLIK          CRYP_CR_GCM_CCMPH_0
#define FAZ_YUK             CRYP_CR_GCM_CCMPH_1
#define FAZ_SON             (CRYP_CR_GCM_CCMPH_0 | CRYP_CR_GCM_CCMPH_1)
#define GCM_ILK_SAYAC       2U                                      /* inc32(J0) */
#define DWT_KILIT_ANAHTARI  0xC5ACCE55U

static uint32_t hazir;

static uint32_t be_oku(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void be_yaz(uint8_t *p, uint32_t w)
{
    p[0] = (uint8_t)(w >> 24);
    p[1] = (uint8_t)(w >> 16);
    p[2] = (uint8_t)(w >> 8);
    p[3] = (uint8_t)w;
}

/* (SR & maske) == deger olana kadar bekler: 1 tamam, 0 zaman asimi. */
static uint32_t sr_bekle(uint32_t maske, uint32_t deger)
{
    uint32_t i = 0U;

    while (((CRYP->SR & maske) != deger) && (i < CRYP_BEKLEME_SINIRI))
    {
        i++;
    }
    return ((CRYP->SR & maske) == deger) ? 1U : 0U;
}

static uint32_t crypen_bekle(void)
{
    uint32_t i = 0U;

    while (((CRYP->CR & CRYP_CR_CRYPEN) != 0U) && (i < CRYP_BEKLEME_SINIRI))
    {
        i++;
    }
    return ((CRYP->CR & CRYP_CR_CRYPEN) == 0U) ? 1U : 0U;
}

/* Birim kapaliyken CR'nin 'maske' alanina 'deger' yazar, sonra acar. */
static void cr_degistir(uint32_t maske, uint32_t deger)
{
    CRYP->CR &= ~CRYP_CR_CRYPEN;
    CRYP->CR = (CRYP->CR & ~maske) | deger;
    CRYP->CR |= CRYP_CR_CRYPEN;
}

/* n <= 16 bayti sifirla tamamlanmis tek blok olarak DIN'e yazar. */
static void blok_yaz(const uint8_t *p, uint32_t n)
{
    uint8_t b[BLOK];
    uint32_t i;

    (void)memset(b, 0, sizeof(b));
    (void)memcpy(b, p, n);
    for (i = 0U; i < BLOK; i += 4U)
    {
        CRYP->DIN = be_oku(&b[i]);
    }
}

static void blok_oku(uint8_t b[BLOK])
{
    uint32_t i;

    for (i = 0U; i < BLOK; i += 4U)
    {
        be_yaz(&b[i], CRYP->DOUT);
    }
}

uint32_t cryp_hazirla(void)
{
    RCC->AHB2ENR |= RCC_AHB2ENR_CRYPEN;
    (void)RCC->AHB2ENR;                     /* saat acilmadan register'a erisilmez */
    RCC->AHB2RSTR |= RCC_AHB2RSTR_CRYPRST;
    RCC->AHB2RSTR &= ~RCC_AHB2RSTR_CRYPRST;
    hazir = 1U;
    return hazir;
}

uint32_t cryp_revizyon(void)
{
    return (DBGMCU->IDCODE & DBGMCU_IDCODE_REV_ID) >> DBGMCU_IDCODE_REV_ID_Pos;
}

kripto_sonuc_t cryp_gcm(uint32_t sifrele, const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU],
                        const uint8_t nonce[KRIPTO_NONCE_BOYU],
                        const uint8_t *aad, uint32_t aad_n,
                        const uint8_t *giris, uint32_t n,
                        uint8_t *cikis, uint8_t etiket[KRIPTO_ETIKET_BOYU])
{
    uint32_t tamam = 0U;
    uint32_t i;

    if ((hazir != 0U) && (anahtar != NULL) && (nonce != NULL) && (etiket != NULL) &&
        (n <= KRIPTO_AZAMI_VERI) && (aad_n <= KRIPTO_AZAMI_AAD) && ((aad != NULL) || (aad_n == 0U)) &&
        ((n == 0U) || ((giris != NULL) && (cikis != NULL))))
    {
        /* 1. hazirlik */
        CRYP->CR = 0U;
        CRYP->CR = CR_GCM | FAZ_HAZIRLIK | ((sifrele != 0U) ? 0U : CRYP_CR_ALGODIR);
        CRYP->CR |= CRYP_CR_FFLUSH;
        CRYP->K2LR = be_oku(&anahtar[0]);
        CRYP->K2RR = be_oku(&anahtar[4]);
        CRYP->K3LR = be_oku(&anahtar[8]);
        CRYP->K3RR = be_oku(&anahtar[12]);
        CRYP->IV0LR = be_oku(&nonce[0]);
        CRYP->IV0RR = be_oku(&nonce[4]);
        CRYP->IV1LR = be_oku(&nonce[8]);
        CRYP->IV1RR = GCM_ILK_SAYAC;
        CRYP->CR |= CRYP_CR_CRYPEN;
        tamam = crypen_bekle();
    }

    /* 2. baslik (AAD) */
    if (tamam != 0U)
    {
        cr_degistir(CRYP_CR_GCM_CCMPH, FAZ_BASLIK);
        for (i = 0U; (i < aad_n) && (tamam != 0U); i += BLOK)
        {
            blok_yaz(&aad[i], ((aad_n - i) < BLOK) ? (aad_n - i) : BLOK);
            tamam = sr_bekle(CRYP_SR_IFEM, CRYP_SR_IFEM);
        }
        if (tamam != 0U)
        {
            tamam = sr_bekle(CRYP_SR_BUSY, 0U);
        }
    }

    /* 3. yuk */
    if ((tamam != 0U) && (n != 0U))
    {
        cr_degistir(CRYP_CR_GCM_CCMPH, FAZ_YUK);
        for (i = 0U; (i < n) && (tamam != 0U); i += BLOK)
        {
            uint32_t const k = ((n - i) < BLOK) ? (n - i) : BLOK;
            uint8_t b[BLOK];

            if ((k < BLOK) && (sifrele != 0U))
            {
                cr_degistir(CRYP_CR_NPBLB, (BLOK - k) << CRYP_CR_NPBLB_Pos);
            }
            blok_yaz(&giris[i], k);
            tamam = sr_bekle(CRYP_SR_OFNE, CRYP_SR_OFNE);
            if (tamam != 0U)
            {
                blok_oku(b);
                (void)memcpy(&cikis[i], b, k);
            }
            (void)memset(b, 0, sizeof(b));
        }
        if (tamam != 0U)
        {
            tamam = sr_bekle(CRYP_SR_BUSY, 0U);
        }
    }

    /* 4. son: uzunluk blogu, cikis etiket */
    if (tamam != 0U)
    {
        cr_degistir(CRYP_CR_GCM_CCMPH | CRYP_CR_ALGODIR | CRYP_CR_NPBLB, FAZ_SON);
        CRYP->DIN = 0U;
        CRYP->DIN = aad_n * 8U;
        CRYP->DIN = 0U;
        CRYP->DIN = n * 8U;
        tamam = sr_bekle(CRYP_SR_OFNE, CRYP_SR_OFNE);
        if (tamam != 0U)
        {
            blok_oku(etiket);
        }
    }

    if (hazir != 0U)
    {
        CRYP->CR = 0U;
        CRYP->K2LR = 0U;
        CRYP->K2RR = 0U;
        CRYP->K3LR = 0U;
        CRYP->K3RR = 0U;
    }
    return (tamam != 0U) ? KRIPTO_TAMAM : KRIPTO_HATA;
}

uint32_t kripto_dongu_ac(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = DWT_KILIT_ANAHTARI;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    return ((DWT->CTRL & DWT_CTRL_NOCYCCNT_Msk) == 0U) ? 1U : 0U;
}

uint32_t kripto_dongu(void)
{
    return DWT->CYCCNT;
}

uint32_t kripto_dongu_mhz(void)
{
    return SystemCoreClock / 1000000U;
}

void kripto_onbellek_bosalt(void)
{
    SCB_CleanInvalidateDCache();
    SCB_InvalidateICache();
}
