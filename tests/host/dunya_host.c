/*
 * dunya_host.c - PC'de butun filo (bkz. dunya_host.h)
 */
#include "dunya_host.h"
#include "bus_host.h"
#include "dispatcher.h"
#include "fleet_gen.h"
#include "kilit.h"
#include "kinematik.h"
#include "modlar.h"
#include "planlayici.h"
#include "olcum_host.h"

#include <string.h>

#define DUNYA_HB_ADIM   (BUS_HB_PERIYOT_MS / KIN_ADIM_MS)   /* 100 ms */
#define DUNYA_DSP_ADIM  (DSP_PERIYOT_MS / KIN_ADIM_MS)      /* 50 ms  */
_Static_assert((DUNYA_HB_ADIM > 0U) && (DUNYA_HB_ADIM <= 255U), "hb_sayac uint8_t");
_Static_assert((DUNYA_DSP_ADIM > 0U) && (DUNYA_DSP_ADIM <= 255U), "dsp_sayac uint8_t");

static dunya_t *etkin_dunya;
static uint32_t uyari_sayisi;
static uint8_t son_uyarilan;

/* dispatcher.h: kartta robot gorevine task notification. */
void dsp_robot_uyar(uint8_t robot_id)
{
    uyari_sayisi++;
    son_uyarilan = robot_id;
    if ((etkin_dunya != NULL) && (robot_id >= HNG_DUGUM_ROBOT_ILK) &&
        (robot_id < (HNG_DUGUM_ROBOT_ILK + etkin_dunya->adet)))
    {
        davranis_askiya_iste(&etkin_dunya->davranis[robot_id - HNG_DUGUM_ROBOT_ILK]);
    }
}

uint32_t dunya_uyari_sayisi(void)
{
    return uyari_sayisi;
}

uint8_t dunya_son_uyarilan(void)
{
    return son_uyarilan;
}

/* Kartta robot_gorevi.c etkin_yetenek_tazele. */
static uint16_t etkin(dunya_t *w, uint8_t k)
{
    davranis_depo_modlari(&w->davranis[k], w->depo_modu);
    return etkin_yetenek_hesapla(&w->robotlar[k], w->depo_modu);
}

/* F6: robotlarin tipleri (dinleyici servis robotlari). */
static void tipler_al(const dunya_t *w, uint8_t tipler[HNG_AZAMI_ROBOT])
{
    uint8_t k;

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        tipler[k] = (k < w->adet) ? w->robotlar[k].type : 0xFFU;
    }
}

/* Mesaj robot k'ye (kartta inbox -> robot gorevi mesaj_isle). */
static void robota_ver(dunya_t *w, uint8_t k, const bus_mesaj_t *m)
{
    if ((davranis_sessiz(&w->davranis[k]) == 0U) || (m->tip == HNG_TIP_SERVIS))
    {
        davranis_mesaj(&w->davranis[k], &w->robotlar[k], etkin(w, k), m);
        if ((m->tip == HNG_TIP_SERVIS) && (davranis_sessiz(&w->davranis[k]) == 0U))
        {
            w->gorunen[k] = w->robotlar[k];     /* onarim kaydi hemen */
        }
    }
}

static void otobus(dunya_t *w, dunya_ayna_t ayna)
{
    bus_mesaj_t m;
    uint32_t tur;
    uint8_t tipler[HNG_AZAMI_ROBOT];

    tipler_al(w, tipler);

    /* Robot mesaji yeni mesaj uretebilir (ACK); sinirli tur. */
    for (tur = 0U; (tur < 4096U) && (bus_host_al(&m) != 0U); tur++)
    {
        uint8_t const dst = m.hedef;

        /* Kartta BusRouter her mesaji 5002 aynasina da yazar. */
        if (ayna != 0)
        {
            ayna(&m);
        }
        w->aynalanan++;
        {
            uint32_t alicilar = bus_dinleyenler(m.tip, m.kaynak, tipler, w->adet);
            uint8_t k;

            if ((dst >= HNG_DUGUM_ROBOT_ILK) && (dst < (HNG_DUGUM_ROBOT_ILK + w->adet)))
            {
                alicilar |= (uint32_t)1U << (dst - HNG_DUGUM_ROBOT_ILK);
                w->yonlenen++;
            }
            for (k = 0U; k < w->adet; k++)
            {
                if (((alicilar >> k) & 1U) != 0U)
                {
                    robota_ver(w, k, &m);
                }
            }
        }
    }
}

void dunya_kur(dunya_t *w, uint32_t tohum)
{
    uint8_t k;

    (void)memset(w, 0, sizeof(*w));
    etkin_dunya = w;
    w->tohum = tohum;
    kilit_baslat();
    bus_host_temizle();
    planlayici_baslat();            /* F8: yuvalar bos */
    g_olcum_host.an_us = 0U;
    dispatcher_dunya_kur(tohum);
    dispatcher_baslat(tohum);
    dispatcher_depo_modlari(w->depo_modu);     /* hepsi NORMAL */
    w->adet = filo_uret(tohum, w->robotlar);
    for (k = 0U; k < w->adet; k++)
    {
        davranis_baslat(&w->davranis[k], &w->robotlar[k], tohum);
        w->gorunen[k] = w->robotlar[k];
    }
}

void dunya_ariza(dunya_t *w, uint8_t k, uint8_t kod)
{
    if ((w != NULL) && (k < w->adet))
    {
        davranis_ariza(&w->davranis[k], &w->robotlar[k], kod);
        if (davranis_sessiz(&w->davranis[k]) == 0U)
        {
            w->gorunen[k] = w->robotlar[k];
        }
    }
}

void dunya_adim(dunya_t *w, uint32_t izin, dunya_ayna_t ayna)
{
    uint8_t k;

    uint16_t hb[HNG_AZAMI_ROBOT];

    w->simdi_ms += KIN_ADIM_MS;
    w->hb_sayac = (uint8_t)((w->hb_sayac + 1U) % DUNYA_HB_ADIM);
    (void)memset(hb, 0, sizeof(hb));
    uint8_t tipler[HNG_AZAMI_ROBOT];

    tipler_al(w, tipler);
    for (k = 0U; k < w->adet; k++)
    {
        davranis_adim(&w->davranis[k], &w->robotlar[k], etkin(w, k), izin, KIN_ADIM_MS);
        if (davranis_sessiz(&w->davranis[k]) == 0U)
        {
            w->gorunen[k] = w->robotlar[k];     /* kartta filo_robot_yaz */
            if (w->hb_sayac == 0U)
            {
                /* 100 ms heartbeat: Dispatcher yasi, dinleyen servis
                 * robotlari mesaji (kartta BusRouter; aynaya burada
                 * yazilmaz, modbus_sim kendisi yazar). */
                bus_mesaj_t hb;
                uint32_t const dinleyen = bus_dinleyenler(HNG_TIP_HEARTBEAT, w->robotlar[k].id,
                                                          tipler, w->adet);
                uint8_t j;

                w->son_hb_ms[k] = w->simdi_ms;
                bus_hb_hazirla(&hb, &w->robotlar[k], w->davranis[k].dugum, 0U);
                for (j = 0U; j < w->adet; j++)
                {
                    if (((dinleyen >> j) & 1U) != 0U)
                    {
                        robota_ver(w, j, &hb);
                    }
                }
            }
        }
        hb[k] = (uint16_t)(((w->simdi_ms - w->son_hb_ms[k]) > 0xFFFFU) ?
                           0xFFFFU : (w->simdi_ms - w->son_hb_ms[k]));
    }
    /* F8: yol planlayici (kartta kendi gorevi, PLAN_T_MS = robot adimi):
     * robotlarin bu adimda biraktigi istekler; sonuc bir sonraki adimda. */
    g_olcum_host.an_us = w->simdi_ms * 1000U;
    planlayici_cerceve();
    otobus(w, ayna);
    w->dsp_sayac = (uint8_t)((w->dsp_sayac + 1U) % DUNYA_DSP_ADIM);
    if (w->dsp_sayac == 0U)
    {
        /* Dispatcher kartta kendi gorevinde DSP_PERIYOT_MS'de bir calisir. */
        dispatcher_depo_modlari(w->depo_modu);
        dispatcher_hb_yaslari(hb);
        dispatcher_adim(w->gorunen, w->adet, w->simdi_ms);
        otobus(w, ayna);
    }
}
