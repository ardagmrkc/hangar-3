/*
 * siparis_agaci.c - siparis karar agaci
 */
#include "siparis_agaci.h"
#include "is_tablosu.h"
#include "envanter.h"

#include <stddef.h>

uint8_t siparis_kargo(uint16_t km)
{
    return (km <= ENV_ARDA_KM_AZAMI) ? KARGO_ARDA : KARGO_BASKA;
}

static agac_karar_t karar(uint8_t eylem, uint8_t is_tur, uint8_t sonraki, uint8_t neden)
{
    agac_karar_t k;

    k.eylem = eylem;
    k.is_tur = is_tur;
    k.sonraki_adim = sonraki;
    k.neden = neden;
    k.kargo = KARGO_YOK;
    return k;
}

static agac_karar_t sec_adimi(const agac_girdi_t *g)
{
    agac_karar_t k;

    if (g->urun_var == 0U)
    {
        /* Stokta var mi? -- hayir */
        if (g->otomatik_stok == 0U)
        {
            k = karar(AGAC_BASARISIZ, 0U, SIP_ADIM_SEC, SIP_NEDEN_STOK_YOK);
        }
        else if (g->stok_bekleme_ms >= AGAC_STOK_BEKLEME_MS)
        {
            k = karar(AGAC_BASARISIZ, 0U, SIP_ADIM_SEC, SIP_NEDEN_STOK_YOK);
        }
        else
        {
            k = karar(AGAC_STOK_BEKLE, 0U, SIP_ADIM_SEC, SIP_NEDEN_YOK);
        }
    }
    else if (g->paketli != 0U)
    {
        /* Paketlendi mi? -- evet: kontrol atlanir, rampaya */
        k = karar(AGAC_IS, IS_TUR_TRANSFER, SIP_ADIM_TRANSFER, SIP_NEDEN_YOK);
    }
    else if (g->k_yer_var != 0U)
    {
        /* hayir: PICK + INSPECT */
        k = karar(AGAC_IS, IS_TUR_PICK, SIP_ADIM_PICK, SIP_NEDEN_YOK);
    }
    else
    {
        /* kontrol tablasi dolu: urun ayrili kalir, yer acilinca PICK */
        k = karar(AGAC_BEKLE, 0U, SIP_ADIM_SEC, SIP_NEDEN_YOK);
    }
    return k;
}

agac_karar_t siparis_karar(const agac_girdi_t *g)
{
    agac_karar_t k = karar(AGAC_BEKLE, 0U, SIP_ADIM_SEC, SIP_NEDEN_YOK);

    if (g != NULL)
    {
        k.sonraki_adim = g->adim;
        if (g->adim == SIP_ADIM_SEC)
        {
            k = sec_adimi(g);
        }
        else if (g->is_bitti == 0U)
        {
            /* adimin isi suruyor */
        }
        else
        {
            switch (g->adim)
            {
            case SIP_ADIM_PICK:
                k = karar(AGAC_IS, IS_TUR_INSPECT, SIP_ADIM_INSPECT, SIP_NEDEN_YOK);
                break;
            case SIP_ADIM_INSPECT:
                if (g->hasarli != 0U)
                {
                    /* Hasarli mi? -- evet: iade rafi, baska stok ara */
                    k = karar(AGAC_IADE, IS_TUR_IADE, SIP_ADIM_SEC, SIP_NEDEN_YOK);
                }
                else
                {
                    k = karar(AGAC_IS, IS_TUR_TRANSFER, SIP_ADIM_TRANSFER, SIP_NEDEN_YOK);
                }
                break;
            case SIP_ADIM_TRANSFER:
                /* YUKLEYICI paketi rampadan alir; kargo mesafeye gore */
                k = karar(AGAC_IS, IS_TUR_LOAD, SIP_ADIM_LOAD, SIP_NEDEN_YOK);
                k.kargo = siparis_kargo(g->km);
                break;
            case SIP_ADIM_LOAD:
                k = karar(AGAC_TESLIM, 0U, SIP_ADIM_BITTI, SIP_NEDEN_YOK);
                k.kargo = siparis_kargo(g->km);
                break;
            default:
                k = karar(AGAC_BEKLE, 0U, g->adim, SIP_NEDEN_YOK);
                break;
            }
        }
    }
    return k;
}
