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

#include <string.h>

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

static void otobus(dunya_t *w, dunya_ayna_t ayna)
{
    bus_mesaj_t m;
    uint32_t tur;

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
        if ((dst >= HNG_DUGUM_ROBOT_ILK) && (dst < (HNG_DUGUM_ROBOT_ILK + w->adet)))
        {
            uint8_t const k = (uint8_t)(dst - HNG_DUGUM_ROBOT_ILK);
            robot_t *r = &w->robotlar[k];

            davranis_mesaj(&w->davranis[k], r, etkin(w, k), &m);
            w->yonlenen++;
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
    dispatcher_dunya_kur(tohum);
    dispatcher_baslat(tohum);
    dispatcher_depo_modlari(w->depo_modu);     /* hepsi NORMAL */
    w->adet = filo_uret(tohum, w->robotlar);
    for (k = 0U; k < w->adet; k++)
    {
        davranis_baslat(&w->davranis[k], &w->robotlar[k], tohum);
    }
}

void dunya_adim(dunya_t *w, uint32_t izin, dunya_ayna_t ayna)
{
    uint8_t k;

    w->simdi_ms += KIN_ADIM_MS;
    for (k = 0U; k < w->adet; k++)
    {
        davranis_adim(&w->davranis[k], &w->robotlar[k], etkin(w, k), izin, KIN_ADIM_MS);
    }
    otobus(w, ayna);
    dispatcher_depo_modlari(w->depo_modu);
    dispatcher_adim(w->robotlar, w->adet, w->simdi_ms);
    otobus(w, ayna);
}
