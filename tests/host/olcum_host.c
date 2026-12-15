/*
 * olcum_host.c - bfs_olcum.h'nin PC uygulamasi (host testleri ve simulator)
 *
 * Sure olculmez (0); cagrilar sayilir: testler bir isteki BFS sayisini
 * (ornek: yanasma secimi tek BFS) bununla denetler. Planlayici beklemesi
 * simulasyon saatiyle (an_us) olculur.
 */
#include "bfs_olcum.h"
#include "olcum_host.h"

olcum_host_t g_olcum_host;

uint32_t bfs_olcum_basla(void)
{
    return 0U;
}

void bfs_olcum_bitir(uint32_t baslangic)
{
    (void)baslangic;
    g_olcum_host.bfs++;
}

uint32_t bfs_olcum_an(void)
{
    return g_olcum_host.an_us;
}

uint32_t bfs_olcum_us(uint32_t fark)
{
    return fark;
}

void bfs_olcum_is(uint32_t n)
{
    g_olcum_host.is++;
    if (n > g_olcum_host.is_bfs_max)
    {
        g_olcum_host.is_bfs_max = n;
    }
}
