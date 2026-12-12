/*
 * bus_host.c - PC tarafinda bus_gonder(): sabit boyutlu FIFO
 */
#include "bus_host.h"
#include "bus_router.h"

static bus_mesaj_t kuyruk[BUS_HOST_KUYRUK];
static uint32_t bas;
static uint32_t adet;
static uint32_t dusen;

void bus_host_temizle(void)
{
    bas = 0U;
    adet = 0U;
    dusen = 0U;
}

uint32_t bus_gonder(const bus_mesaj_t *m)
{
    uint32_t tamam = 0U;

    if ((m != 0) && (adet < BUS_HOST_KUYRUK))
    {
        kuyruk[(bas + adet) % BUS_HOST_KUYRUK] = *m;
        adet++;
        tamam = 1U;
    }
    else
    {
        dusen++;
    }
    return tamam;
}

uint32_t bus_host_al(bus_mesaj_t *m)
{
    uint32_t tamam = 0U;

    if ((m != 0) && (adet > 0U))
    {
        *m = kuyruk[bas];
        bas = (bas + 1U) % BUS_HOST_KUYRUK;
        adet--;
        tamam = 1U;
    }
    return tamam;
}

uint32_t bus_host_adet(void)
{
    return adet;
}

uint32_t bus_host_dusen(void)
{
    return dusen;
}
