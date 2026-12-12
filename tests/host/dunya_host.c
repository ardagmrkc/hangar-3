/*
 * dunya_host.c - PC'de butun filo (bkz. dunya_host.h)
 */
#include "dunya_host.h"
#include "bus_host.h"
#include "dispatcher.h"
#include "fleet_gen.h"
#include "kilit.h"
#include "kinematik.h"

#include <string.h>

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

            davranis_mesaj(&w->davranis[k], r, (uint16_t)(r->caps & r->caps_override), &m);
            w->yonlenen++;
        }
    }
}

void dunya_kur(dunya_t *w, uint32_t tohum)
{
    uint8_t k;

    (void)memset(w, 0, sizeof(*w));
    w->tohum = tohum;
    kilit_baslat();
    bus_host_temizle();
    dispatcher_dunya_kur(tohum);
    dispatcher_baslat(tohum);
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
        robot_t *r = &w->robotlar[k];

        davranis_adim(&w->davranis[k], r, (uint16_t)(r->caps & r->caps_override), izin, KIN_ADIM_MS);
    }
    otobus(w, ayna);
    dispatcher_adim(w->robotlar, w->adet, w->simdi_ms);
    otobus(w, ayna);
}
