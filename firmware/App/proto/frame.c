/*
 * frame.c - HANGAR-3 cercevesini kodlama / cozme (bkz. frame.h)
 *
 * Fonksiyonlarin tek cikis noktasi vardir; hata kodu bir degiskende
 * tutulur ve sonda dondurulur (MISRA C:2012 15.5).
 */
#include <string.h>

#include "frame.h"
#include "crc16.h"

size_t cerceve_boyu(uint16_t yuk_boyu, uint8_t bayraklar)
{
    size_t boy = (size_t)HNG_BASLIK_BOYU + (size_t)yuk_boyu + (size_t)HNG_CRC_BOYU;

    if (((uint32_t)bayraklar & HNG_BAYRAK_AUTH) != 0U)
    {
        boy += (size_t)HNG_ETIKET_BOYU;
    }

    return boy;
}

cerceve_sonuc_t cerceve_kodla(const hng_cerceve_t *c,
                              uint8_t *cikis, size_t cikis_boyu,
                              size_t *yazilan)
{
    cerceve_sonuc_t sonuc = CERCEVE_TAMAM;

    if ((c == NULL) || (cikis == NULL) || (yazilan == NULL))
    {
        sonuc = CERCEVE_HATA_PARAMETRE;
    }
    else if ((c->yuk_boyu > 0U) && (c->yuk == NULL))
    {
        sonuc = CERCEVE_HATA_PARAMETRE;
    }
    else if ((((uint32_t)c->bayraklar & HNG_BAYRAK_AUTH) != 0U) && (c->etiket == NULL))
    {
        sonuc = CERCEVE_HATA_PARAMETRE;
    }
    else if (c->yuk_boyu > HNG_AZAMI_YUK)
    {
        sonuc = CERCEVE_HATA_UZUNLUK;
    }
    else if (cerceve_boyu(c->yuk_boyu, c->bayraklar) > cikis_boyu)
    {
        sonuc = CERCEVE_HATA_YER;
    }
    else
    {
        /* CRC alani yukun hemen arkasinda; CRC, VER'den yukun sonuna kadar. */
        size_t crc_ofs = (size_t)HNG_OFS_YUK + (size_t)c->yuk_boyu;
        uint16_t crc;

        cikis[HNG_OFS_SYNC]      = (uint8_t)HNG_SYNC0;
        cikis[HNG_OFS_SYNC + 1U] = (uint8_t)HNG_SYNC1;
        cikis[HNG_OFS_VER]       = (uint8_t)HNG_SURUM;
        cikis[HNG_OFS_TYPE]      = c->tip;
        cikis[HNG_OFS_SRC]       = c->kaynak;
        cikis[HNG_OFS_DST]       = c->hedef;
        cikis[HNG_OFS_FLAGS]     = c->bayraklar;
        cikis[HNG_OFS_RSV]       = 0U;
        be16_yaz(&cikis[HNG_OFS_SEQ], c->sira);
        be16_yaz(&cikis[HNG_OFS_LEN], c->yuk_boyu);

        /* Yuk cikis tamponuyla cakismamali (memcpy). */
        if (c->yuk_boyu > 0U)
        {
            (void)memcpy(&cikis[HNG_OFS_YUK], c->yuk, (size_t)c->yuk_boyu);
        }

        crc = crc16_ccitt(&cikis[HNG_OFS_VER], crc_ofs - (size_t)HNG_OFS_VER);
        be16_yaz(&cikis[crc_ofs], crc);

        if (((uint32_t)c->bayraklar & HNG_BAYRAK_AUTH) != 0U)
        {
            (void)memcpy(&cikis[crc_ofs + (size_t)HNG_CRC_BOYU], c->etiket,
                         (size_t)HNG_ETIKET_BOYU);
        }

        *yazilan = cerceve_boyu(c->yuk_boyu, c->bayraklar);
    }

    return sonuc;
}

cerceve_sonuc_t cerceve_coz(const uint8_t *tampon, size_t boy,
                            hng_cerceve_t *c)
{
    cerceve_sonuc_t sonuc = CERCEVE_TAMAM;
    uint16_t yuk_boyu = 0U;
    uint8_t bayraklar = 0U;
    size_t crc_ofs = 0U;

    if ((tampon == NULL) || (c == NULL))
    {
        sonuc = CERCEVE_HATA_PARAMETRE;
    }
    else if (boy < ((size_t)HNG_BASLIK_BOYU + (size_t)HNG_CRC_BOYU))
    {
        sonuc = CERCEVE_HATA_KISA;
    }
    else if ((tampon[HNG_OFS_SYNC] != (uint8_t)HNG_SYNC0) ||
             (tampon[HNG_OFS_SYNC + 1U] != (uint8_t)HNG_SYNC1))
    {
        sonuc = CERCEVE_HATA_SYNC;
    }
    else if (tampon[HNG_OFS_VER] != (uint8_t)HNG_SURUM)
    {
        sonuc = CERCEVE_HATA_SURUM;
    }
    else
    {
        yuk_boyu  = be16_oku(&tampon[HNG_OFS_LEN]);
        bayraklar = tampon[HNG_OFS_FLAGS];

        /* LEN once sinira, sonra datagram boyuna karsi denetlenir; boylece
         * CRC okunmadan once tamponun disina tasmayacagi kesinlesir. */
        if ((yuk_boyu > HNG_AZAMI_YUK) || (cerceve_boyu(yuk_boyu, bayraklar) != boy))
        {
            sonuc = CERCEVE_HATA_UZUNLUK;
        }
        else
        {
            crc_ofs = (size_t)HNG_OFS_YUK + (size_t)yuk_boyu;

            if (crc16_ccitt(&tampon[HNG_OFS_VER], crc_ofs - (size_t)HNG_OFS_VER) !=
                be16_oku(&tampon[crc_ofs]))
            {
                sonuc = CERCEVE_HATA_CRC;
            }
        }
    }

    if (sonuc == CERCEVE_TAMAM)
    {
        c->tip       = tampon[HNG_OFS_TYPE];
        c->kaynak    = tampon[HNG_OFS_SRC];
        c->hedef     = tampon[HNG_OFS_DST];
        c->bayraklar = bayraklar;
        c->sira      = be16_oku(&tampon[HNG_OFS_SEQ]);
        c->yuk_boyu  = yuk_boyu;
        c->yuk       = (yuk_boyu > 0U) ? &tampon[HNG_OFS_YUK] : NULL;
        c->etiket    = (((uint32_t)bayraklar & HNG_BAYRAK_AUTH) != 0U)
                       ? &tampon[crc_ofs + (size_t)HNG_CRC_BOYU] : NULL;
    }

    return sonuc;
}
