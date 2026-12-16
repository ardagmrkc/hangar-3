/*
 * wcet_cekirdek.c - F8 olcume dayali WCET (bkz. wcet_cekirdek.h)
 *
 * Zaman farklari uint32_t ile alinir: DWT CYCCNT 480 MHz'de 8,9 s'de bir
 * tasar, tek bir is bundan kisa oldugu surece fark dogrudur.
 */
#include "wcet_cekirdek.h"

#include <stddef.h>
#include <string.h>

#define DOYAN16     0xFFFFU

/* Dokumandaki gorev tablosu (C butcesi, D). Robot periyodu F8 oncesi 50 ms'den
 * 2 ms'ye indi (README "Hiz ve akicilik"): D = T = 2 ms. Telemetri de 500 Hz:
 * NetTx 2 ms'de bir uyanir, D = T = 2 ms (dokumanda 10 ms). */
const wcet_sinif_tanimi_t wcet_siniflar[WCET_SINIF_SAYISI] =
{
    /* WCET_SAFETY     */ {   60U,    2000U, 0U },
    /* WCET_EMAC       */ {   60U,    1000U, 1U },
    /* WCET_IP         */ {   60U,    1000U, 1U },
    /* WCET_TMRSVC     */ {   10U,    5000U, 1U },
    /* WCET_MODBUS     */ {  250U,   10000U, 0U },
    /* WCET_BUSROUTER  */ {   50U,   10000U, 0U },
    /* WCET_NETTX      */ {  700U,    2000U, 0U },
    /* WCET_DISPATCHER */ {  650U,   20000U, 0U },  /* dokumanda 400; olcumle (README F8) */
    /* WCET_ROBOT      */ {   40U,    2000U, 0U },
    /* WCET_WDGMGR     */ {   20U,  100000U, 0U },
    /* WCET_LOGGER     */ {  500U,  100000U, 0U },
    /* WCET_MONITOR    */ {  300U, 1000000U, 0U },
    /* WCET_PLANLAYICI */ {  600U,    2000U, 0U },  /* gecici: T_PLAN ve b olcumle secilir */
};

static wcet_slot_t slotlar[WCET_SLOT_SAYISI];
static uint32_t    dongu_mhz = 1U;
static uint32_t    bfs_max;         /* dongu */
static uint32_t    bfs_cagri;
static uint16_t    is_bfs_max;

uint8_t wcet_slot_sinifi(uint8_t slot)
{
    uint8_t s;

    if (slot < WCET_SLOT_ROBOT0)
    {
        s = slot;
    }
    else if (slot < WCET_SLOT_WDGMGR)
    {
        s = WCET_ROBOT;
    }
    else if (slot < WCET_SLOT_SAYISI)
    {
        s = (uint8_t)(WCET_WDGMGR + (slot - WCET_SLOT_WDGMGR));
    }
    else
    {
        s = WCET_SINIF_SAYISI;
    }
    return s;
}

static uint16_t topla16(uint16_t a, uint16_t b)
{
    uint32_t const t = (uint32_t)a + b;

    return (t > DOYAN16) ? (uint16_t)DOYAN16 : (uint16_t)t;
}

static wcet_slot_t *slot_al(uint8_t slot)
{
    return ((slot < WCET_SLOT_SAYISI) && (slotlar[slot].kayitli != 0U)) ? &slotlar[slot] : NULL;
}

static uint8_t oto_mu(uint8_t slot)
{
    return wcet_siniflar[wcet_slot_sinifi(slot)].oto;
}

void wcet_c_baslat(uint32_t mhz)
{
    (void)memset(slotlar, 0, sizeof(slotlar));
    dongu_mhz = (mhz != 0U) ? mhz : 1U;
    bfs_max = 0U;
    bfs_cagri = 0U;
    is_bfs_max = 0U;
}

void wcet_c_sifirla(void)
{
    uint32_t i;

    for (i = 0U; i < WCET_SLOT_SAYISI; i++)
    {
        slotlar[i].c_max = 0U;
        slotlar[i].r_max = 0U;
        slotlar[i].is_sayisi = 0U;
        slotlar[i].kacirma = 0U;
        slotlar[i].asim = 0U;
    }
    bfs_max = 0U;
    bfs_cagri = 0U;
    is_bfs_max = 0U;
}

void wcet_c_kaydet(uint8_t slot)
{
    if (slot < WCET_SLOT_SAYISI)
    {
        slotlar[slot].kayitli = 1U;
    }
}

void wcet_c_hazir(uint8_t slot, uint32_t t)
{
    wcet_slot_t *const s = slot_al(slot);

    if ((s != NULL) && (s->is_aktif == 0U))
    {
        s->serbest = t;
        s->serbest_var = 1U;
    }
}

void wcet_c_iceri(uint8_t slot, uint32_t t)
{
    wcet_slot_t *const s = slot_al(slot);

    if (s != NULL)
    {
        s->iceri = t;
        s->calisiyor = 1U;
        if ((oto_mu(slot) != 0U) && (s->is_aktif == 0U))
        {
            s->is_aktif = 1U;
            s->c = 0U;
            s->is_kesinti = 0U;
            s->is_bloke = 0U;
            if (s->serbest_var == 0U)
            {
                s->serbest = t;
            }
        }
    }
}

static uint32_t is_kapat(uint8_t slot, wcet_slot_t *s, uint32_t t, wcet_is_t *is)
{
    wcet_sinif_tanimi_t const *const k = &wcet_siniflar[wcet_slot_sinifi(slot)];
    uint32_t const r = t - s->serbest;
    uint32_t olay = 0U;

    if (s->c > s->c_max)
    {
        s->c_max = s->c;
    }
    if (r > s->r_max)
    {
        s->r_max = r;
    }
    s->is_sayisi++;
    if ((k->butce_us != 0U) && ((s->c / dongu_mhz) > k->butce_us))
    {
        olay |= WCET_OLAY_ASIM;
        if (s->asim < DOYAN16)
        {
            s->asim++;
        }
    }
    if ((r / dongu_mhz) > k->d_us)
    {
        olay |= WCET_OLAY_KACIRMA;
        if (s->kacirma < DOYAN16)
        {
            s->kacirma++;
        }
    }
    if (is != NULL)
    {
        is->c_us = s->c / dongu_mhz;
        is->r_us = r / dongu_mhz;
    }
    s->is_aktif = 0U;
    s->serbest_var = 0U;
    s->c = 0U;
    return olay;
}

void wcet_c_disari(uint8_t slot, uint32_t t, uint32_t bloke)
{
    wcet_slot_t *const s = slot_al(slot);

    if ((s != NULL) && (s->calisiyor != 0U))
    {
        s->calisiyor = 0U;
        if (s->is_aktif != 0U)
        {
            s->c += t - s->iceri;
            if (bloke != 0U)
            {
                s->is_bloke = topla16(s->is_bloke, 1U);
            }
            else
            {
                s->is_kesinti = topla16(s->is_kesinti, 1U);
            }
            if ((oto_mu(slot) != 0U) && (bloke != 0U))
            {
                (void)is_kapat(slot, s, t, NULL);
            }
        }
    }
}

void wcet_c_basla(uint8_t slot, uint32_t t)
{
    wcet_slot_t *const s = slot_al(slot);

    if ((s != NULL) && (oto_mu(slot) == 0U))
    {
        s->is_aktif = 1U;
        s->c = 0U;
        s->is_kesinti = 0U;
        s->is_bloke = 0U;
        s->iceri = t;           /* gorev su an calisiyor */
        s->calisiyor = 1U;
        if (s->serbest_var == 0U)
        {
            s->serbest = t;     /* bloke olmadan yeni is: hemen serbest */
        }
    }
}

uint32_t wcet_c_bitir(uint8_t slot, uint32_t t, wcet_is_t *is)
{
    wcet_slot_t *const s = slot_al(slot);
    uint32_t olay = 0U;

    if ((s != NULL) && (oto_mu(slot) == 0U) && (s->is_aktif != 0U))
    {
        if (s->calisiyor != 0U)
        {
            s->c += t - s->iceri;
            s->iceri = t;
        }
        olay = is_kapat(slot, s, t, is);
    }
    return olay;
}

uint32_t wcet_c_is_c(uint8_t slot, uint32_t t)
{
    wcet_slot_t const *const s = slot_al(slot);
    uint32_t c = 0U;

    if ((s != NULL) && (s->is_aktif != 0U))
    {
        c = s->c;
        if (s->calisiyor != 0U)
        {
            c += t - s->iceri;
        }
    }
    return c;
}

void wcet_c_is_sayac(uint8_t slot, uint32_t *kesinti, uint32_t *bloke)
{
    wcet_slot_t const *const s = slot_al(slot);
    uint32_t k = 0U;
    uint32_t b = 0U;

    if ((s != NULL) && (s->is_aktif != 0U))
    {
        k = s->is_kesinti;
        b = s->is_bloke;
    }
    if (kesinti != NULL)
    {
        *kesinti = k;
    }
    if (bloke != NULL)
    {
        *bloke = b;
    }
}

void wcet_c_bfs(uint32_t dongu)
{
    bfs_cagri++;
    if (dongu > bfs_max)
    {
        bfs_max = dongu;
    }
}

void wcet_c_is_bfs(uint32_t n)
{
    uint16_t const k = (n > DOYAN16) ? (uint16_t)DOYAN16 : (uint16_t)n;

    if (k > is_bfs_max)
    {
        is_bfs_max = k;
    }
}

void wcet_c_ozet(wcet_ozet_t *o)
{
    uint8_t i;

    if (o == NULL)
    {
        return;
    }
    for (i = 0U; i < WCET_SINIF_SAYISI; i++)
    {
        o->sinif[i].c_max_us = 0U;
        o->sinif[i].r_max_us = 0U;
        o->sinif[i].is_sayisi = 0U;
        o->sinif[i].kacirma = 0U;
        o->sinif[i].asim = 0U;
    }
    for (i = 0U; i < WCET_SLOT_SAYISI; i++)
    {
        wcet_slot_t const *const s = &slotlar[i];
        wcet_sinif_ozet_t *const z = &o->sinif[wcet_slot_sinifi(i)];
        uint32_t const c = s->c_max / dongu_mhz;
        uint32_t const r = s->r_max / dongu_mhz;

        if (c > z->c_max_us)
        {
            z->c_max_us = c;
        }
        if (r > z->r_max_us)
        {
            z->r_max_us = r;
        }
        z->is_sayisi += s->is_sayisi;
        z->kacirma = topla16(z->kacirma, s->kacirma);
        z->asim = topla16(z->asim, s->asim);
    }
    o->plan.bfs_max_us = bfs_max / dongu_mhz;
    o->plan.bfs_cagri = bfs_cagri;
    o->plan.is_bfs_max = is_bfs_max;
}

const wcet_slot_t *wcet_c_slot(uint8_t slot)
{
    return (slot < WCET_SLOT_SAYISI) ? &slotlar[slot] : NULL;
}
