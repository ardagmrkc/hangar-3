/*
 * bus.c - robot otobusu mesajlari ve yonlendirme kurali
 */
#include "bus.h"

#include <string.h>

uint32_t bus_alicilar(uint8_t hedef, const uint8_t depolar[HNG_AZAMI_ROBOT],
                      uint8_t robot_sayisi)
{
    uint32_t maske = 0U;
    uint8_t const adet = (robot_sayisi <= HNG_AZAMI_ROBOT) ? robot_sayisi : (uint8_t)HNG_AZAMI_ROBOT;
    uint8_t k;

    if (hedef == HNG_HEDEF_HERKES)
    {
        maske = ((uint32_t)1U << adet) - 1U;      /* adet <= 16 */
    }
    else if ((hedef >= HNG_HEDEF_DEPO_A) && (hedef <= HNG_HEDEF_DEPO_C))
    {
        uint8_t const depo = (uint8_t)(hedef - HNG_HEDEF_DEPO_A);

        if (depolar != NULL)
        {
            for (k = 0U; k < adet; k++)
            {
                if (depolar[k] == depo)
                {
                    maske |= (uint32_t)1U << k;
                }
            }
        }
    }
    else if ((hedef >= HNG_DUGUM_ROBOT_ILK) && (hedef <= HNG_DUGUM_ROBOT_SON))
    {
        uint8_t const i = (uint8_t)(hedef - HNG_DUGUM_ROBOT_ILK);

        if (i < adet)
        {
            maske = (uint32_t)1U << i;
        }
    }
    else
    {
        /* PC, cekirdek ya da tanimsiz: robota teslim yok */
    }
    return maske;
}

cerceve_sonuc_t bus_kodla(const bus_mesaj_t *m, uint8_t *cikis, size_t cikis_boyu,
                          size_t *yazilan)
{
    cerceve_sonuc_t sonuc = CERCEVE_HATA_PARAMETRE;

    if ((m != NULL) && (m->yuk_boyu <= BUS_YUK_AZAMI))
    {
        hng_cerceve_t c;

        c.tip = m->tip;
        c.kaynak = m->kaynak;
        c.hedef = m->hedef;
        c.bayraklar = (uint8_t)(m->bayraklar & (uint8_t)(~HNG_BAYRAK_AUTH));   /* etiket F7 */
        c.sira = m->sira;
        c.yuk_boyu = m->yuk_boyu;
        c.yuk = (m->yuk_boyu > 0U) ? m->yuk : NULL;
        c.etiket = NULL;
        sonuc = cerceve_kodla(&c, cikis, cikis_boyu, yazilan);
    }
    return sonuc;
}

void bus_hb_hazirla(bus_mesaj_t *m, const robot_t *r, uint16_t sira)
{
    if ((m != NULL) && (r != NULL))
    {
        (void)memset(m, 0, sizeof(*m));
        m->tip = HNG_TIP_HEARTBEAT;
        m->kaynak = r->id;
        m->hedef = HNG_DUGUM_STM32;
        m->sira = sira;
        m->yuk_boyu = BUS_HB_YUK_BOYU;
        m->yuk[0] = r->state;
        m->yuk[1] = r->battery_pct;
        m->yuk[2] = r->fault_code;
        m->yuk[3] = 0U;
    }
}

void bus_estop_hazirla(bus_mesaj_t *m, uint16_t sira)
{
    if (m != NULL)
    {
        (void)memset(m, 0, sizeof(*m));
        m->tip = HNG_TIP_ESTOP;
        m->kaynak = HNG_DUGUM_STM32;
        m->hedef = HNG_HEDEF_HERKES;
        m->sira = sira;
        m->yuk_boyu = BUS_ESTOP_YUK_BOYU;
        m->yuk[0] = BUS_ESTOP_GLOBAL;
    }
}
