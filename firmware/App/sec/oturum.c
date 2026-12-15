/*
 * oturum.c - guvenli oturum: anahtar turetimi, nonce, AAD (F7). Bkz. oturum.h
 */
#include "oturum.h"

#include <stddef.h>
#include <string.h>

static void be32_yaz(uint8_t *p, uint32_t d)
{
    p[0] = (uint8_t)(d >> 24U);
    p[1] = (uint8_t)(d >> 16U);
    p[2] = (uint8_t)(d >> 8U);
    p[3] = (uint8_t)d;
}

kripto_sonuc_t oturum_ac(oturum_t *o, const uint8_t id[OTURUM_ID_BOYU],
                         const uint8_t psk[OTURUM_PSK_BOYU])
{
    static const uint8_t bilgi[] = OTURUM_BILGI;
    kripto_sonuc_t sonuc = KRIPTO_HATA;

    if ((o != NULL) && (id != NULL) && (psk != NULL))
    {
        uint8_t anahtar[KRIPTO_ANAHTAR_BOYU];

        o->hazir = 0U;
        (void)memcpy(o->id, id, OTURUM_ID_BOYU);
        /* sizeof(bilgi) - 1: sondaki NUL dahil edilmez */
        sonuc = kripto_hkdf(psk, OTURUM_PSK_BOYU, id, OTURUM_ID_BOYU,
                            bilgi, (uint32_t)(sizeof(bilgi) - 1U), anahtar, KRIPTO_ANAHTAR_BOYU);
        if (sonuc == KRIPTO_TAMAM)
        {
            sonuc = kripto_anahtar_yaz(anahtar);
        }
        (void)memset(anahtar, 0, sizeof(anahtar));
        if (sonuc == KRIPTO_TAMAM)
        {
            o->hazir = 1U;
        }
    }
    return sonuc;
}

void oturum_id_reg(const uint8_t id[OTURUM_ID_BOYU], uint16_t reg[4])
{
    uint32_t i;

    for (i = 0U; i < 4U; i++)
    {
        reg[i] = (uint16_t)(((uint16_t)id[2U * i] << 8U) | (uint16_t)id[(2U * i) + 1U]);
    }
}

void oturum_nonce(const oturum_t *o, uint8_t yon, uint32_t sayac, uint8_t nonce[KRIPTO_NONCE_BOYU])
{
    (void)memcpy(nonce, o->id, 7U);
    nonce[7] = yon;
    be32_yaz(&nonce[8], sayac);
}

void oturum_aad(const oturum_t *o, uint8_t yon, uint32_t sayac, uint8_t birim,
                uint8_t aad[OTURUM_AAD_BOYU])
{
    aad[0] = OTURUM_VER;
    aad[1] = yon;
    be32_yaz(&aad[2], sayac);
    aad[6] = birim;
    (void)memcpy(&aad[7], o->id, OTURUM_ID_BOYU);
}

static uint32_t tlm_gecerli(const oturum_t *o, const uint8_t *cerceve, uint32_t boy)
{
    return ((o != NULL) && (o->hazir != 0U) && (cerceve != NULL) &&
            (boy > KRIPTO_ETIKET_BOYU) && ((boy - KRIPTO_ETIKET_BOYU) <= KRIPTO_AZAMI_AAD)) ? 1U : 0U;
}

kripto_sonuc_t oturum_tlm_imzala(const oturum_t *o, uint32_t sayac, uint8_t *cerceve, uint32_t boy)
{
    kripto_sonuc_t sonuc = KRIPTO_HATA;

    if (tlm_gecerli(o, cerceve, boy) != 0U)
    {
        uint32_t const n = boy - KRIPTO_ETIKET_BOYU;
        uint8_t nonce[KRIPTO_NONCE_BOYU];

        oturum_nonce(o, OTURUM_YON_TELEMETRI, sayac, nonce);
        sonuc = crypto_gcm_seal(nonce, cerceve, n, NULL, 0U, NULL, &cerceve[n]);
    }
    return sonuc;
}

kripto_sonuc_t oturum_tlm_dogrula(const oturum_t *o, uint32_t sayac, const uint8_t *cerceve,
                                  uint32_t boy)
{
    kripto_sonuc_t sonuc = KRIPTO_HATA;

    if (tlm_gecerli(o, cerceve, boy) != 0U)
    {
        uint32_t const n = boy - KRIPTO_ETIKET_BOYU;
        uint8_t nonce[KRIPTO_NONCE_BOYU];

        oturum_nonce(o, OTURUM_YON_TELEMETRI, sayac, nonce);
        sonuc = crypto_gcm_open(nonce, cerceve, n, NULL, 0U, &cerceve[n], NULL);
    }
    return sonuc;
}
