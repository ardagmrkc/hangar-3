/*
 * log_host.c - log_olay()'in PC uygulamasi (bkz. log_host.h)
 */
#include "log_host.h"
#include "hangar_types.h"

#include <stddef.h>

static log_rec_t kuyruk[LOG_HOST_AZAMI];
static uint32_t bas;
static uint32_t adet;
static uint32_t kapasite = LOG_HOST_AZAMI;
static uint32_t kayip;
static uint32_t yazilan;
static uint16_t seq;
static uint8_t seviye = HNG_LOG_DEBUG;
static uint32_t saat_us;

void log_host_sifirla(void)
{
    bas = 0U;
    adet = 0U;
    kapasite = LOG_HOST_AZAMI;
    kayip = 0U;
    yazilan = 0U;
    seq = 0U;
    seviye = HNG_LOG_DEBUG;
    saat_us = 0U;
}

void log_host_seviye(uint8_t s)
{
    seviye = s;
}

void log_host_kapasite(uint32_t k)
{
    kapasite = ((k == 0U) || (k > LOG_HOST_AZAMI)) ? LOG_HOST_AZAMI : k;
}

void log_host_saat_us(uint32_t us)
{
    saat_us = us;
}

void log_olay(uint8_t src, uint8_t level, uint16_t event, const void *arg, uint32_t arg_boy)
{
    if (level <= seviye)
    {
        uint16_t const bu = seq;

        seq++;
        if (adet < kapasite)
        {
            log_kayit_doldur(&kuyruk[(bas + adet) % LOG_HOST_AZAMI], saat_us, bu, src, level,
                             event, arg, arg_boy);
            adet++;
            yazilan++;
        }
        else
        {
            kayip++;
        }
    }
}

uint32_t log_host_al(log_rec_t *hedef, uint32_t azami)
{
    uint32_t n = 0U;

    while ((n < azami) && (adet > 0U) && (hedef != NULL))
    {
        hedef[n] = kuyruk[bas];
        bas = (bas + 1U) % LOG_HOST_AZAMI;
        adet--;
        n++;
    }
    return n;
}

uint32_t log_host_bekleyen(void) { return adet; }
uint32_t log_host_kayip(void) { return kayip; }
uint32_t log_host_yazilan(void) { return yazilan; }
uint16_t log_host_seq(void) { return seq; }

const log_rec_t *log_host_son(uint16_t event)
{
    const log_rec_t *bulunan = NULL;
    uint32_t i;

    for (i = 0U; i < adet; i++)
    {
        const log_rec_t *const k = &kuyruk[(bas + i) % LOG_HOST_AZAMI];

        if (k->event == event)
        {
            bulunan = k;
        }
    }
    return bulunan;
}
