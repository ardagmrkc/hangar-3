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

uint32_t bus_dinleyenler(uint8_t tip, uint8_t kaynak, const uint8_t tipler[HNG_AZAMI_ROBOT],
                         uint8_t robot_sayisi)
{
    uint32_t maske = 0U;
    uint8_t const adet = (robot_sayisi <= HNG_AZAMI_ROBOT) ? robot_sayisi : (uint8_t)HNG_AZAMI_ROBOT;
    uint8_t k;

    if ((tipler != NULL) &&
        ((tip == HNG_TIP_HEARTBEAT) || (tip == HNG_TIP_FAULT_REPORT) || (tip == HNG_TIP_SERVIS)))
    {
        for (k = 0U; k < adet; k++)
        {
            if ((tipler[k] == HNG_ROBOT_SERVIS) && ((uint8_t)(HNG_DUGUM_ROBOT_ILK + k) != kaynak))
            {
                maske |= (uint32_t)1U << k;
            }
        }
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

void bus_hb_hazirla(bus_mesaj_t *m, const robot_t *r, uint16_t dugum, uint16_t sira)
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
        m->yuk[4] = (uint8_t)(dugum >> 8U);
        m->yuk[5] = (uint8_t)(dugum & 0xFFU);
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

void bus_mesaj_baslat(bus_mesaj_t *m, uint8_t tip, uint8_t kaynak, uint8_t hedef,
                      uint16_t sira)
{
    if (m != NULL)
    {
        (void)memset(m, 0, sizeof(*m));
        m->tip = tip;
        m->kaynak = kaynak;
        m->hedef = hedef;
        m->sira = sira;
    }
}

void bus_ekle8(bus_mesaj_t *m, uint8_t deger)
{
    if ((m != NULL) && (m->yuk_boyu < BUS_YUK_AZAMI))
    {
        m->yuk[m->yuk_boyu] = deger;
        m->yuk_boyu++;
    }
}

void bus_ekle16(bus_mesaj_t *m, uint16_t deger)
{
    if ((m != NULL) && ((m->yuk_boyu + 2U) <= BUS_YUK_AZAMI))
    {
        m->yuk[m->yuk_boyu] = (uint8_t)(deger >> 8U);
        m->yuk[m->yuk_boyu + 1U] = (uint8_t)(deger & 0xFFU);
        m->yuk_boyu = (uint16_t)(m->yuk_boyu + 2U);
    }
}

uint8_t bus_oku8(const bus_mesaj_t *m, uint16_t ofs)
{
    return ((m != NULL) && (ofs < m->yuk_boyu) && (ofs < BUS_YUK_AZAMI)) ? m->yuk[ofs] : 0U;
}

uint16_t bus_oku16(const bus_mesaj_t *m, uint16_t ofs)
{
    uint16_t d = 0U;

    if ((m != NULL) && (((uint32_t)ofs + 2U) <= m->yuk_boyu) && (((uint32_t)ofs + 2U) <= BUS_YUK_AZAMI))
    {
        d = (uint16_t)(((uint16_t)m->yuk[ofs] << 8U) | (uint16_t)m->yuk[ofs + 1U]);
    }
    return d;
}

void bus_gorev_kodla(bus_mesaj_t *m, uint8_t robot, uint16_t sira, const bus_gorev_t *g)
{
    if ((m != NULL) && (g != NULL))
    {
        bus_mesaj_baslat(m, HNG_TIP_TASK_ASSIGN, HNG_DUGUM_STM32, robot, sira);
        bus_ekle16(m, g->is_id);
        bus_ekle16(m, g->epoch);
        bus_ekle8(m, g->tur);
        bus_ekle8(m, g->oncelik);
        bus_ekle16(m, g->urun);
        bus_ekle16(m, g->kaynak);
        bus_ekle16(m, g->hedef);
        bus_ekle16(m, (uint16_t)g->kaynak_z);
        bus_ekle16(m, (uint16_t)g->hedef_z);
        bus_ekle16(m, g->siparis);
        bus_ekle16(m, g->req_caps);
        bus_ekle16(m, g->km);
    }
}

uint32_t bus_gorev_coz(const bus_mesaj_t *m, bus_gorev_t *g)
{
    uint32_t gecerli = 0U;

    if ((m != NULL) && (g != NULL) && (m->tip == HNG_TIP_TASK_ASSIGN) &&
        (m->yuk_boyu == BUS_GOREV_YUK_BOYU))
    {
        g->is_id = bus_oku16(m, 0U);
        g->epoch = bus_oku16(m, 2U);
        g->tur = bus_oku8(m, 4U);
        g->oncelik = bus_oku8(m, 5U);
        g->urun = bus_oku16(m, 6U);
        g->kaynak = bus_oku16(m, 8U);
        g->hedef = bus_oku16(m, 10U);
        g->kaynak_z = (int16_t)bus_oku16(m, 12U);
        g->hedef_z = (int16_t)bus_oku16(m, 14U);
        g->siparis = bus_oku16(m, 16U);
        g->req_caps = bus_oku16(m, 18U);
        g->km = bus_oku16(m, 20U);
        gecerli = 1U;
    }
    return gecerli;
}
