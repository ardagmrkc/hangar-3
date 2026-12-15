/*
 * posta_kutusu.c - guvenli posta kutusu (F7). Bkz. posta_kutusu.h
 */
#include "posta_kutusu.h"

#include <stddef.h>
#include <string.h>

#include "hangar_types.h"
#include "log_kayit.h"

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8U) | (uint16_t)p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24U) | ((uint32_t)p[1] << 16U) | ((uint32_t)p[2] << 8U) | (uint32_t)p[3];
}

static uint16_t ust16(uint32_t d)
{
    return (uint16_t)(d >> 16U);
}

static uint16_t alt16(uint32_t d)
{
    return (uint16_t)(d & 0xFFFFU);
}

kripto_sonuc_t posta_baslat(posta_kutusu_t *p, const uint8_t oturum_id[OTURUM_ID_BOYU],
                            const uint8_t psk[OTURUM_PSK_BOYU])
{
    kripto_sonuc_t sonuc = KRIPTO_HATA;

    if (p != NULL)
    {
        (void)memset(p, 0, sizeof(*p));
        sonuc = oturum_ac(&p->oturum, oturum_id, psk);
    }
    return sonuc;
}

/* Korumali register'lara yazim; reg_sonuc_t -> posta_sonuc_t. */
static posta_sonuc_t yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet, const uint16_t *d)
{
    return (regmap_guvenli_yaz(a, adres, adet, d) == REG_TAMAM) ? POSTA_TAMAM : POSTA_DEGER;
}

/* Dogrulanmis duz metni uygular. duz[0] tip, duz[1..n-1] yuk. */
static posta_sonuc_t komut_uygula(regmap_ayarlar_t *a, const uint8_t *duz, uint32_t n)
{
    uint8_t const *const y = &duz[1];
    uint32_t const yn = n - 1U;
    posta_sonuc_t s = POSTA_DEGER;
    uint16_t r[REG_HR_SYS_SAYISI];

    switch (duz[0])
    {
    case HNG_TIP_ESTOP:
        if ((yn == 1U) && (y[0] == 0U))
        {
            r[0] = SYS_KOMUT_ESTOP_KALDIR;
            r[1] = 0U;
            r[2] = 0U;
            s = yaz(a, REG_HR_SYS_KOMUT, REG_HR_SYS_SAYISI, r);
        }
        else if ((yn == 1U) && (y[0] == 1U))
        {
            s = (regmap_coil_yaz(a, REG_COIL_ESTOP_ENGAGE, 1U) == REG_TAMAM) ? POSTA_TAMAM : POSTA_DEGER;
        }
        else
        {
            /* POSTA_DEGER */
        }
        break;
    case HNG_TIP_MODE_SET:
        if (yn == 2U)
        {
            r[0] = SYS_KOMUT_MOD;
            r[1] = y[0];
            r[2] = y[1];
            s = yaz(a, REG_HR_SYS_KOMUT, REG_HR_SYS_SAYISI, r);
        }
        break;
    case HNG_TIP_CAPS_OVERRIDE:
        if (yn == 3U)
        {
            r[0] = SYS_KOMUT_CAPS;
            r[1] = y[0];
            r[2] = be16(&y[1]);
            s = yaz(a, REG_HR_SYS_KOMUT, REG_HR_SYS_SAYISI, r);
        }
        break;
    case HNG_TIP_ORDER_NEW:
        if (yn == 4U)
        {
            /* HR 10-12: sku, km, komut */
            r[0] = y[1];
            r[1] = be16(&y[2]);
            r[2] = y[0];
            s = (r[2] == 0U) ? POSTA_DEGER : yaz(a, REG_HR_ORDER_SKU, REG_HR_SIPARIS_SAYISI, r);
        }
        break;
    case HNG_TIP_SISTEM:
        if (yn == 5U)
        {
            r[0] = y[0];
            r[1] = be16(&y[1]);
            r[2] = be16(&y[3]);
            if ((r[0] != SYS_KOMUT_KARA_KUTU) && (r[0] != SYS_KOMUT_ENJEKSIYON) &&
                (r[0] != SYS_KOMUT_ROBOT_ARIZA) && (r[0] != SYS_KOMUT_ZAMANLAMA_SIFIRLA))
            {
                s = POSTA_TIP;      /* ESTOP / MOD / CAPS kendi tipleriyle gelir */
            }
            else if (((r[0] == SYS_KOMUT_ENJEKSIYON) && (a->enjeksiyon_izinli == 0U)) ||
                     ((r[0] == SYS_KOMUT_ROBOT_ARIZA) && (a->robot_ariza_izinli == 0U)))
            {
                s = POSTA_IZIN;
            }
            else
            {
                s = yaz(a, REG_HR_SYS_KOMUT, REG_HR_SYS_SAYISI, r);
            }
        }
        break;
    case HNG_TIP_FILO_URET:
        if (a->filo_uretimi_izinli == 0U)
        {
            s = POSTA_IZIN;
        }
        else if (yn == 4U)
        {
            r[0] = be16(&y[0]);
            r[1] = be16(&y[2]);
            s = yaz(a, REG_HR_RNG_SEED, 2U, r);
        }
        else
        {
            /* POSTA_DEGER */
        }
        break;
    default:
        s = POSTA_TIP;
        break;
    }
    return s;
}

/* Yanit cercevesi: VER, DIR 02, istegin sayaci, sifreli (ACK, tip, sonuc), etiket. */
static void yanit_muhurle(posta_kutusu_t *p, uint8_t birim, uint32_t sayac, uint8_t tip, posta_sonuc_t s)
{
    uint8_t const duz[POSTA_YANIT_DUZ_BOYU] = { HNG_TIP_ACK, tip, (uint8_t)s };
    uint8_t nonce[KRIPTO_NONCE_BOYU];
    uint8_t aad[OTURUM_AAD_BOYU];
    uint8_t *const c = p->yanit;

    oturum_nonce(&p->oturum, OTURUM_YON_YANIT, sayac, nonce);
    oturum_aad(&p->oturum, OTURUM_YON_YANIT, sayac, birim, aad);
    (void)memcpy(c, aad, POSTA_BASLIK_BOYU);    /* VER, DIR, CTR = AAD'nin ilk 6 bayti */
    if (crypto_gcm_seal(nonce, aad, OTURUM_AAD_BOYU, duz, POSTA_YANIT_DUZ_BOYU,
                        &c[POSTA_BASLIK_BOYU], &c[POSTA_BASLIK_BOYU + POSTA_YANIT_DUZ_BOYU]) == KRIPTO_TAMAM)
    {
        p->yanit_boyu = (uint16_t)(POSTA_BASLIK_BOYU + POSTA_YANIT_DUZ_BOYU + KRIPTO_ETIKET_BOYU);
    }
    else
    {
        p->yanit_boyu = 0U;     /* kripto hatasi: yanit yok (g_kripto.hata) */
    }
}

/* Register'lardan cerceveyi cikarir ve basligi denetler. */
static posta_sonuc_t cerceve_al(const uint16_t *regs, uint16_t adet, uint8_t *cerceve, uint32_t *boy)
{
    posta_sonuc_t s = POSTA_BICIM;
    uint32_t const b = regs[0];

    if ((b >= POSTA_CERCEVE_ASGARI) && (b <= POSTA_CERCEVE_AZAMI) &&
        ((uint32_t)adet == (1U + ((b + 1U) / 2U))))
    {
        uint32_t i;

        for (i = 0U; i < b; i++)
        {
            uint16_t const w = regs[1U + (i / 2U)];

            cerceve[i] = ((i % 2U) == 0U) ? (uint8_t)(w >> 8U) : (uint8_t)(w & 0xFFU);
        }
        if ((cerceve[0] == OTURUM_VER) && (cerceve[1] == OTURUM_YON_ISTEK))
        {
            *boy = b;
            s = POSTA_TAMAM;
        }
    }
    return s;
}

/* Etiket, tazelik, komut. cerceve basligi denetlenmis olmali. */
static posta_sonuc_t dogrula_uygula(posta_kutusu_t *p, regmap_ayarlar_t *a, uint8_t birim,
                                    const uint8_t *cerceve, uint32_t boy)
{
    static uint8_t duz[POSTA_DUZ_AZAMI];
    uint32_t const sayac = be32(&cerceve[2]);
    uint32_t const n = boy - POSTA_BASLIK_BOYU - KRIPTO_ETIKET_BOYU;
    uint8_t nonce[KRIPTO_NONCE_BOYU];
    uint8_t aad[OTURUM_AAD_BOYU];
    posta_sonuc_t s;
    kripto_sonuc_t k;

    oturum_nonce(&p->oturum, OTURUM_YON_ISTEK, sayac, nonce);
    oturum_aad(&p->oturum, OTURUM_YON_ISTEK, sayac, birim, aad);
    k = crypto_gcm_open(nonce, aad, OTURUM_AAD_BOYU, &cerceve[POSTA_BASLIK_BOYU], n,
                        &cerceve[POSTA_BASLIK_BOYU + n], duz);
    if (k == KRIPTO_ETIKET)
    {
        s = POSTA_ETIKET;
        p->etiket_hatasi++;
        p->olay = EVT_SEC_TAG_FAIL;
        p->olay_sayac = sayac;
    }
    else if (k != KRIPTO_TAMAM)
    {
        s = POSTA_BICIM;        /* kripto katmani hatasi: g_kripto.hata */
        p->bicim++;
    }
    else if (sayac <= p->son_sayac)
    {
        s = POSTA_REPLAY;
        p->replay++;
        p->olay = EVT_SEC_REPLAY;
        p->olay_sayac = sayac;
    }
    else
    {
        /* Dogrulandi ve taze: sayac komut gecersiz olsa da tuketilir. */
        p->son_sayac = sayac;
        p->son_tip = duz[0];
        s = komut_uygula(a, duz, n);
        if (s == POSTA_TAMAM)
        {
            p->kabul++;
        }
        yanit_muhurle(p, birim, sayac, duz[0], s);
    }
    (void)memset(duz, 0, sizeof(duz));
    return s;
}

posta_sonuc_t posta_isle(posta_kutusu_t *p, regmap_ayarlar_t *a, uint8_t birim,
                         const uint16_t *regs, uint16_t adet)
{
    static uint8_t cerceve[POSTA_CERCEVE_AZAMI];
    posta_sonuc_t s = POSTA_BICIM;

    if ((p != NULL) && (a != NULL) && (regs != NULL) && (adet != 0U))
    {
        uint32_t boy = 0U;

        if (p->oturum.hazir == 0U)
        {
            s = POSTA_OTURUM_YOK;
        }
        else if (cerceve_al(regs, adet, cerceve, &boy) != POSTA_TAMAM)
        {
            s = POSTA_BICIM;
            p->bicim++;
        }
        else
        {
            s = dogrula_uygula(p, a, birim, cerceve, boy);
        }
        p->son_sonuc = (uint8_t)s;
    }
    return s;
}

void posta_kodla(const posta_kutusu_t *p, uint32_t tlm_sayac, uint16_t arka_uc,
                 uint16_t yanit[REG_IN_SECURE_RESP_BOYU], uint16_t sayac[REG_IN_SECURE_STAT_BOYU])
{
    uint32_t i;

    (void)memset(yanit, 0, REG_IN_SECURE_RESP_BOYU * sizeof(uint16_t));
    (void)memset(sayac, 0, REG_IN_SECURE_STAT_BOYU * sizeof(uint16_t));
    yanit[0] = p->yanit_boyu;
    for (i = 0U; i < p->yanit_boyu; i++)
    {
        uint16_t *const w = &yanit[1U + (i / 2U)];

        if ((i % 2U) == 0U)
        {
            *w = (uint16_t)((uint16_t)p->yanit[i] << 8U);
        }
        else
        {
            *w = (uint16_t)(*w | (uint16_t)p->yanit[i]);
        }
    }
    sayac[REG_GS_SON_SAYAC] = ust16(p->son_sayac);
    sayac[REG_GS_SON_SAYAC + 1U] = alt16(p->son_sayac);
    sayac[REG_GS_KABUL] = ust16(p->kabul);
    sayac[REG_GS_KABUL + 1U] = alt16(p->kabul);
    sayac[REG_GS_ETIKET_HATASI] = ust16(p->etiket_hatasi);
    sayac[REG_GS_ETIKET_HATASI + 1U] = alt16(p->etiket_hatasi);
    sayac[REG_GS_REPLAY] = ust16(p->replay);
    sayac[REG_GS_REPLAY + 1U] = alt16(p->replay);
    sayac[REG_GS_BICIM] = (p->bicim > 0xFFFFU) ? 0xFFFFU : (uint16_t)p->bicim;
    sayac[REG_GS_SON_SONUC] = p->son_sonuc;
    sayac[REG_GS_SON_TIP] = p->son_tip;
    sayac[REG_GS_TLM_SAYAC] = ust16(tlm_sayac);
    sayac[REG_GS_TLM_SAYAC + 1U] = alt16(tlm_sayac);
    sayac[REG_GS_ARKA_UC] = arka_uc;
}
