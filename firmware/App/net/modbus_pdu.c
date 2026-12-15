/*
 * modbus_pdu.c - Modbus TCP cerceveleme ve istek isleme
 *
 * Denetim sirasi spesifikasyondaki gibidir: fonksiyon kodu (01) -> adet ve
 * PDU uzunlugu (03) -> adres araligi (02) -> deger (03). Hatali istek
 * register haritasina hicbir sey yazmaz.
 */
#include "modbus_pdu.h"
#include "frame.h"          /* be16_oku / be16_yaz */

#include <string.h>

#define MBAP_TID        0U
#define MBAP_PID        2U
#define MBAP_LEN        4U
#define MBAP_UNIT       6U
#define PDU_FC          7U
#define PDU_VERI        8U      /* fonksiyon kodundan sonraki ilk bayt */

#define LEN_ASGARI      2U      /* unit id + fonksiyon kodu */
#define LEN_AZAMI       (1U + MB_PDU_AZAMI)

#define COIL_ACIK       0xFF00U
#define COIL_KAPALI     0x0000U

mb_adu_t modbus_adu_bul(const uint8_t *tampon, size_t mevcut, size_t *adu_boyu)
{
    mb_adu_t sonuc = MB_ADU_EKSIK;

    if ((tampon == NULL) || (adu_boyu == NULL))
    {
        sonuc = MB_ADU_GECERSIZ;
    }
    else if (mevcut < MB_MBAP_BOYU)
    {
        /* basligin tamami gelmedi; ilk 4 bayt geldiyse protocol id'ye bakilabilir */
        if ((mevcut >= 4U) && (be16_oku(&tampon[MBAP_PID]) != 0U))
        {
            sonuc = MB_ADU_GECERSIZ;
        }
    }
    else
    {
        uint16_t const uzunluk = be16_oku(&tampon[MBAP_LEN]);

        if ((be16_oku(&tampon[MBAP_PID]) != 0U) || (uzunluk < LEN_ASGARI) || (uzunluk > LEN_AZAMI))
        {
            sonuc = MB_ADU_GECERSIZ;
        }
        else if (mevcut >= (6U + (size_t)uzunluk))
        {
            *adu_boyu = 6U + (size_t)uzunluk;
            sonuc = MB_ADU_TAM;
        }
        else
        {
            /* govde eksik */
        }
    }

    return sonuc;
}

/* MBAP basligini yazar; pdu_boyu fonksiyon kodu dahil PDU uzunlugudur. */
static size_t cevap_bitir(const uint8_t *istek, uint8_t *cevap, size_t pdu_boyu)
{
    cevap[MBAP_TID] = istek[MBAP_TID];
    cevap[MBAP_TID + 1U] = istek[MBAP_TID + 1U];
    be16_yaz(&cevap[MBAP_PID], 0U);
    be16_yaz(&cevap[MBAP_LEN], (uint16_t)(1U + pdu_boyu));
    cevap[MBAP_UNIT] = istek[MBAP_UNIT];
    return MB_MBAP_BOYU + pdu_boyu;        /* ADU = MBAP (unit id dahil 7 bayt) + PDU */
}

static size_t hata_cevabi(const uint8_t *istek, uint8_t *cevap, uint8_t kod)
{
    cevap[PDU_FC] = (uint8_t)(istek[PDU_FC] | 0x80U);
    cevap[PDU_VERI] = kod;
    return cevap_bitir(istek, cevap, 2U);
}

/* FC01 / FC02 */
static size_t bit_oku(const uint8_t *istek, size_t pdu_boyu, uint8_t *cevap,
                      const modbus_baglam_t *b)
{
    size_t boy;

    if (pdu_boyu != 5U)
    {
        boy = hata_cevabi(istek, cevap, MB_HATA_DEGER);
    }
    else
    {
        uint16_t const adres = be16_oku(&istek[PDU_VERI]);
        uint16_t const adet = be16_oku(&istek[PDU_VERI + 2U]);

        if ((adet == 0U) || (adet > MB_BIT_OKUMA_AZAMI))
        {
            boy = hata_cevabi(istek, cevap, MB_HATA_DEGER);
        }
        else
        {
            uint8_t bitler[REG_BIT_AZAMI];
            reg_sonuc_t s;

            if (istek[PDU_FC] == MB_FC_READ_COILS)
            {
                s = regmap_coil_oku(b->ayarlar, adres, adet, bitler);
            }
            else
            {
                s = regmap_discrete_oku(b->goruntu, adres, adet, bitler);
            }

            if (s != REG_TAMAM)
            {
                boy = hata_cevabi(istek, cevap, (uint8_t)s);
            }
            else
            {
                /* Haritadaki en buyuk bit tablosu REG_BIT_AZAMI'dir; gecerli
                 * aralik en fazla 1 bayt tutar. */
                uint8_t const bayt_sayisi = (uint8_t)((adet + 7U) / 8U);
                uint16_t i;

                (void)memset(&cevap[PDU_VERI + 1U], 0, bayt_sayisi);
                for (i = 0U; i < adet; i++)
                {
                    if (bitler[i] != 0U)
                    {
                        cevap[PDU_VERI + 1U + (i / 8U)] |= (uint8_t)(1U << (i % 8U));
                    }
                }
                cevap[PDU_FC] = istek[PDU_FC];
                cevap[PDU_VERI] = bayt_sayisi;
                boy = cevap_bitir(istek, cevap, 2U + (size_t)bayt_sayisi);
            }
        }
    }
    return boy;
}

/* FC03 / FC04 */
static size_t register_oku(const uint8_t *istek, size_t pdu_boyu, uint8_t *cevap,
                           const modbus_baglam_t *b)
{
    size_t boy;

    if (pdu_boyu != 5U)
    {
        boy = hata_cevabi(istek, cevap, MB_HATA_DEGER);
    }
    else
    {
        uint16_t const adres = be16_oku(&istek[PDU_VERI]);
        uint16_t const adet = be16_oku(&istek[PDU_VERI + 2U]);

        if ((adet == 0U) || (adet > MB_REG_OKUMA_AZAMI))
        {
            boy = hata_cevabi(istek, cevap, MB_HATA_DEGER);
        }
        else
        {
            uint16_t regs[MB_REG_OKUMA_AZAMI];
            reg_sonuc_t s;

            if (istek[PDU_FC] == MB_FC_READ_HOLDING)
            {
                s = regmap_holding_oku(b->ayarlar, adres, adet, regs);
            }
            else
            {
                s = regmap_input_oku(b->goruntu, adres, adet, regs);
            }

            if (s != REG_TAMAM)
            {
                boy = hata_cevabi(istek, cevap, (uint8_t)s);
            }
            else
            {
                uint16_t i;

                for (i = 0U; i < adet; i++)
                {
                    be16_yaz(&cevap[PDU_VERI + 1U + (2U * (size_t)i)], regs[i]);
                }
                cevap[PDU_FC] = istek[PDU_FC];
                cevap[PDU_VERI] = (uint8_t)(2U * adet);
                boy = cevap_bitir(istek, cevap, 2U + (2U * (size_t)adet));
            }
        }
    }
    return boy;
}

/* FC05 / FC06: cevap istegin aynisidir. */
static size_t tek_yaz(const uint8_t *istek, size_t pdu_boyu, uint8_t *cevap,
                      const modbus_baglam_t *b)
{
    size_t boy;

    if (pdu_boyu != 5U)
    {
        boy = hata_cevabi(istek, cevap, MB_HATA_DEGER);
    }
    else
    {
        uint16_t const adres = be16_oku(&istek[PDU_VERI]);
        uint16_t const deger = be16_oku(&istek[PDU_VERI + 2U]);
        reg_sonuc_t s;

        if (istek[PDU_FC] == MB_FC_WRITE_COIL)
        {
            if ((deger != COIL_ACIK) && (deger != COIL_KAPALI))
            {
                s = REG_HATA_DEGER;
            }
            else if (adres >= REG_COIL_SAYISI)
            {
                s = REG_HATA_ADRES;
            }
            else
            {
                s = regmap_coil_yaz(b->ayarlar, adres, (deger == COIL_ACIK) ? 1U : 0U);
            }
        }
        else
        {
            uint16_t const regs[1] = { deger };

            s = regmap_holding_yaz(b->ayarlar, adres, 1U, regs);
        }

        if (s != REG_TAMAM)
        {
            boy = hata_cevabi(istek, cevap, (uint8_t)s);
        }
        else
        {
            (void)memcpy(&cevap[PDU_FC], &istek[PDU_FC], 5U);
            boy = cevap_bitir(istek, cevap, 5U);
        }
    }
    return boy;
}

/* FC16 */
static size_t coklu_yaz(const uint8_t *istek, size_t pdu_boyu, uint8_t *cevap,
                        const modbus_baglam_t *b)
{
    size_t boy;
    uint16_t adet = 0U;

    if (pdu_boyu >= 6U)
    {
        adet = be16_oku(&istek[PDU_VERI + 2U]);
    }

    if ((pdu_boyu < 6U) || (adet == 0U) || (adet > MB_REG_YAZMA_AZAMI) ||
        ((size_t)istek[PDU_VERI + 4U] != (2U * (size_t)adet)) ||
        (pdu_boyu != (6U + (2U * (size_t)adet))))
    {
        boy = hata_cevabi(istek, cevap, MB_HATA_DEGER);
    }
    else
    {
        uint16_t const adres = be16_oku(&istek[PDU_VERI]);
        uint16_t regs[MB_REG_YAZMA_AZAMI];
        reg_sonuc_t s;
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            regs[i] = be16_oku(&istek[PDU_VERI + 5U + (2U * (size_t)i)]);
        }

        if ((adres == REG_HR_SECURE_REQ) && (b->posta != NULL))
        {
            /* F7: dogrulanamayan istek exception 03; dogrulanmis NACK
             * yanit blogundadir. */
            posta_sonuc_t const p = posta_isle(b->posta, b->ayarlar, istek[MBAP_UNIT], regs, adet);

            s = (p < POSTA_BICIM) ? REG_TAMAM : REG_HATA_DEGER;
        }
        else
        {
            s = regmap_holding_yaz(b->ayarlar, adres, adet, regs);
        }
        if (s != REG_TAMAM)
        {
            boy = hata_cevabi(istek, cevap, (uint8_t)s);
        }
        else
        {
            (void)memcpy(&cevap[PDU_FC], &istek[PDU_FC], 5U);   /* fc + adres + adet */
            boy = cevap_bitir(istek, cevap, 5U);
        }
    }
    return boy;
}

size_t modbus_isle(const uint8_t *istek, size_t istek_boyu, uint8_t cevap[MB_ADU_AZAMI],
                   const modbus_baglam_t *baglam, int mesgul)
{
    size_t boy = 0U;
    size_t adu_boyu = 0U;

    if ((istek == NULL) || (cevap == NULL) || (baglam == NULL) ||
        (modbus_adu_bul(istek, istek_boyu, &adu_boyu) != MB_ADU_TAM) ||
        (adu_boyu != istek_boyu))
    {
        boy = 0U;   /* gecersiz cerceve: cevap yok */
    }
    else
    {
        size_t const pdu_boyu = istek_boyu - MB_MBAP_BOYU;     /* fc dahil; length >= 2 oldugu icin >= 1 */

        if (mesgul != 0)
        {
            boy = hata_cevabi(istek, cevap, MB_HATA_MESGUL);
        }
        else if (istek[MBAP_UNIT] != MB_UNIT_ID)
        {
            boy = hata_cevabi(istek, cevap, MB_HATA_HEDEF_YOK);
        }
        else
        {
            switch (istek[PDU_FC])
            {
            case MB_FC_READ_COILS:
            case MB_FC_READ_DISCRETE:
                boy = bit_oku(istek, pdu_boyu, cevap, baglam);
                break;
            case MB_FC_READ_HOLDING:
            case MB_FC_READ_INPUT:
                boy = register_oku(istek, pdu_boyu, cevap, baglam);
                break;
            case MB_FC_WRITE_COIL:
            case MB_FC_WRITE_REGISTER:
                boy = tek_yaz(istek, pdu_boyu, cevap, baglam);
                break;
            case MB_FC_WRITE_REGISTERS:
                boy = coklu_yaz(istek, pdu_boyu, cevap, baglam);
                break;
            default:
                boy = hata_cevabi(istek, cevap, MB_HATA_FONKSIYON);
                break;
            }
        }
    }

    return boy;
}
