/*
 * modlar.c - Depo modlari, yetenek maskeleri ve Safety komutlari (bkz. modlar.h)
 */
#include "modlar.h"

#include <string.h>

#define CAP_MOVE    HNG_CAP_MOVE
#define CAP_CARRY   HNG_CAP_CARRY
#define CAP_HEAVY   HNG_CAP_HEAVY
#define CAP_HAZMAT  HNG_CAP_HAZMAT

/* Dokumandaki mod tablosu. SIZINTI satiri robotun HAZMAT yetenegine gore
 * mod_maskesi'nde secilir. */
static const uint16_t mode_mask[MOD_SAYISI] =
{
    HNG_CAP_HEPSI,                                  /* NORMAL  */
    HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_DETECT,   /* YANGIN  */
    0x0000U,                                        /* SIZINTI (HAZMAT robotlarinda hepsi) */
    0x0000U                                         /* BAKIM   */
};

bool caps_valid(uint16_t c)
{
    if (((c & CAP_CARRY) != 0u) && ((c & CAP_MOVE) == 0u))                 { return false; }
    if (((c & (CAP_HEAVY | CAP_HAZMAT)) != 0u) && ((c & CAP_CARRY) == 0u)) { return false; }
    return true;
}

uint16_t mod_maskesi(uint8_t mod, uint16_t caps)
{
    uint16_t maske = 0U;

    if (mod < MOD_SAYISI)
    {
        maske = mode_mask[mod];
        if ((mod == HNG_MOD_SIZINTI) && ((caps & HNG_CAP_HAZMAT) != 0U))
        {
            maske = HNG_CAP_HEPSI;
        }
    }
    return maske;
}

uint16_t etkin_yetenek_hesapla(const robot_t *r, const uint8_t depo_modu[HNG_DEPO_SAYISI])
{
    uint16_t eff = 0U;

    if ((r != NULL) && (r->depot < HNG_DEPO_SAYISI))
    {
        eff = (uint16_t)(r->caps & r->caps_override & mod_maskesi(depo_modu[r->depot], r->caps));
    }
    return eff;
}

uint32_t mod_bitleri(const uint8_t depo_modu[HNG_DEPO_SAYISI])
{
    uint32_t bitler = 0U;
    uint32_t d;

    for (d = 0U; d < HNG_DEPO_SAYISI; d++)
    {
        uint8_t const m = depo_modu[d];

        if ((m > HNG_MOD_NORMAL) && (m < MOD_SAYISI))
        {
            bitler |= 1UL << (MOD_BIT_ILK + (3U * d) + ((uint32_t)m - 1U));
        }
    }
    return bitler;
}

void mod_bitlerinden(uint32_t bitler, uint8_t depo_modu[HNG_DEPO_SAYISI])
{
    uint32_t d;

    for (d = 0U; d < HNG_DEPO_SAYISI; d++)
    {
        uint32_t m;

        depo_modu[d] = HNG_MOD_NORMAL;
        /* Birden fazla bit kurulu olamaz (tek yazar Safety); olsa da en
         * kisitlayici (buyuk numarali) mod secilir. */
        for (m = 1U; m < MOD_SAYISI; m++)
        {
            if (((bitler >> (MOD_BIT_ILK + (3U * d) + (m - 1U))) & 1U) != 0U)
            {
                depo_modu[d] = (uint8_t)m;
            }
        }
    }
}

void safety_durum_baslat(safety_durum_t *d)
{
    uint32_t k;

    (void)memset(d, 0, sizeof(*d));
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        d->caps_override[k] = HNG_CAP_HEPSI;
    }
}

uint8_t safety_isle(safety_durum_t *d, const safety_msg_t *m)
{
    uint8_t sonuc = SAFETY_RED;

    if ((d != NULL) && (m != NULL))
    {
        switch (m->tur)
        {
            case SAFETY_ESTOP:
                if (d->estop == 0U)
                {
                    d->estop = 1U;
                    d->estop_kaynak = m->a;
                    d->estop_sayisi++;
                    sonuc = SAFETY_TAMAM;
                }
                else
                {
                    sonuc = SAFETY_DEGISMEDI;
                }
                break;

            case SAFETY_ESTOP_KALDIR:
                /* TODO(F7): kaldirma kimlik dogrulamali guvenli posta kutusundan
                 * gelmeli (dokuman "Hangi komut neyi gerektirir"). F5'te duz
                 * register; bilerek boyle birakildi. */
                if (d->estop != 0U)
                {
                    d->estop = 0U;
                    d->estop_kaynak = ESTOP_SRC_YOK;
                    sonuc = SAFETY_TAMAM;
                }
                else
                {
                    sonuc = SAFETY_DEGISMEDI;
                }
                break;

            case SAFETY_MOD:
                if ((m->a < HNG_DEPO_SAYISI) && (m->b < MOD_SAYISI))
                {
                    if (d->depo_modu[m->a] != (uint8_t)m->b)
                    {
                        d->depo_modu[m->a] = (uint8_t)m->b;
                        sonuc = SAFETY_TAMAM;
                    }
                    else
                    {
                        sonuc = SAFETY_DEGISMEDI;
                    }
                }
                break;

            case SAFETY_CAPS:
                if ((m->a < HNG_AZAMI_ROBOT) && caps_valid(m->b))
                {
                    d->caps_override[m->a] = m->b;
                    sonuc = SAFETY_TAMAM;
                }
                else
                {
                    d->caps_red++;
                }
                break;

            default:
                /* bilinmeyen komut: RED */
                break;
        }
    }
    return sonuc;
}
