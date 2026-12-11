/*
 * policer.c - giris polislemesi icin jeton kovasi
 */
#include "policer.h"

#include <stddef.h>

#define MILI                1000U
/* Bu kadar ms bosluk kovayi her durumda doldurur (oran >= 1 jeton/s,
 * kapasite <= 100 000 jeton -> en fazla 100 000 000 ms gerekir; 32 bitte
 * carpim tasmasin diye gecen sure burada kesilir). */
#define GECEN_AZAMI_MS      100000U

static uint32_t sinirla(uint32_t deger, uint32_t asgari, uint32_t azami)
{
    uint32_t sonuc = deger;

    if (sonuc < asgari)
    {
        sonuc = asgari;
    }
    else if (sonuc > azami)
    {
        sonuc = azami;
    }
    else
    {
        /* aralikta */
    }
    return sonuc;
}

void kova_baslat(kova_t *k, uint32_t oran_hz, uint32_t kapasite, uint32_t simdi_ms)
{
    if (k != NULL)
    {
        k->oran_hz = sinirla(oran_hz, 1U, KOVA_ORAN_AZAMI);
        k->kapasite = sinirla(kapasite, 1U, KOVA_KAPASITE_AZAMI);
        k->milijeton = k->kapasite * MILI;
        k->son_ms = simdi_ms;
        k->dusurulen = 0U;
    }
}

int kova_izin(kova_t *k, uint32_t simdi_ms)
{
    int izin = 0;

    if (k != NULL)
    {
        uint32_t const tavan = k->kapasite * MILI;
        uint32_t gecen = simdi_ms - k->son_ms;     /* isaretsiz: tasma dogru islenir */
        uint32_t eklenen;

        if (gecen > GECEN_AZAMI_MS)
        {
            gecen = GECEN_AZAMI_MS;
        }
        eklenen = gecen * k->oran_hz;               /* <= 1e5 * 1e4 = 1e9 */
        k->son_ms = simdi_ms;

        if (eklenen >= (tavan - k->milijeton))
        {
            k->milijeton = tavan;
        }
        else
        {
            k->milijeton += eklenen;
        }

        if (k->milijeton >= MILI)
        {
            k->milijeton -= MILI;
            izin = 1;
        }
        else
        {
            k->dusurulen++;
        }
    }

    return izin;
}
