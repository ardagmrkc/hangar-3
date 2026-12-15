/*
 * kripto_cryp_host.c - kripto_cryp.h'nin PC karsiligi (host testleri ve
 *                      simulator). Kartta firmware/App/sec/kripto_cryp.c.
 *
 * PC'de CRYP birimi ve DWT dongu sayaci yoktur: kripto.c yazilim arka
 * ucunda kalir, acilis olcumu yapilmaz. Oz test vektorleri yine de yazilim
 * arka ucuyla host'ta denetlenir (test_kripto.c).
 */
#include <stddef.h>

#include "kripto_cryp.h"

uint32_t cryp_hazirla(void)
{
    return 0U;
}

uint32_t cryp_revizyon(void)
{
    return 0U;
}

kripto_sonuc_t cryp_gcm(uint32_t sifrele, const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU],
                        const uint8_t nonce[KRIPTO_NONCE_BOYU],
                        const uint8_t *aad, uint32_t aad_n,
                        const uint8_t *giris, uint32_t n,
                        uint8_t *cikis, uint8_t etiket[KRIPTO_ETIKET_BOYU])
{
    (void)sifrele;
    (void)anahtar;
    (void)nonce;
    (void)aad;
    (void)aad_n;
    (void)giris;
    (void)n;
    (void)cikis;
    (void)etiket;
    return KRIPTO_HATA;
}

uint32_t kripto_dongu_ac(void)
{
    return 0U;
}

uint32_t kripto_dongu(void)
{
    return 0U;
}

uint32_t kripto_dongu_mhz(void)
{
    return 0U;
}

void kripto_onbellek_bosalt(void)
{
}
