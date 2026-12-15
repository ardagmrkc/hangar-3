/*
 * wdg.c - Gorev watchdog slotlari ve acilis sayaci (bkz. wdg.h)
 */
#include "wdg.h"
#include "fault_kayit.h"
#include "hangar_types.h"

#include <stddef.h>

wdg_slot_t g_wdg[WDG_SLOT];

/* Timeout'lar: gorevin en uzun bekleme suresinin 2-3 kati.
 *  Safety      queue set 50 ms          -> 150
 *  TmrSvc      100 ms zamanlayici       -> 300
 *  ModbusSrv   select 1 s (+ filo yeniden uretimi 250 ms) -> 3000
 *  BusRouter   BusQueue 100 ms          -> 300
 *  NetTx       10 ms tur (ag beklerken 50 ms) -> 150
 *  Dispatcher  50 ms                    -> 150
 *  Logger      100 ms                   -> 300
 *  Monitor     1 s                      -> 3000
 *  Robot       2 ms (500 Hz)            -> 150
 *  Planlayici  2 ms (F8)                -> 150
 * 50 ms'lik bir gorev son check-in'inden (c) sonra takilirsa: degisimi
 * goren tarama s1 <= c + 100, takilma s1 + 200'de (> 150) gorulur; IWDG son
 * kez s1 + 100 <= c + 200'de beslenmistir ve ondan 250 ms (LSI 28 kHz'de
 * 286 ms) sonra resetler: toplam <= 486 ms (dokuman: <= 500 ms). */
static const uint16_t zaman_asimi[WDG_ROBOT0] =
{
    150U, 300U, 3000U, 300U, 150U, 150U, 300U, 3000U
};
#define ROBOT_ZAMAN_ASIMI   150U

static const char *const gorev_adi[WDG_ROBOT0] =
{
    "Safety", "TmrSvc", "ModbusSrv", "BusRouter", "NetTx", "Dispatcher", "Logger", "Monitor"
};

static const char *const robot_adi[16] =
{
    "Robot10", "Robot11", "Robot12", "Robot13", "Robot14", "Robot15", "Robot16", "Robot17",
    "Robot18", "Robot19", "Robot1A", "Robot1B", "Robot1C", "Robot1D", "Robot1E", "Robot1F"
};
static const char planlayici_adi[] = "Planlayici";

void wdg_checkin(wdg_id_t id)
{
    if ((uint32_t)id < (uint32_t)WDG_SLOT)
    {
        uint32_t const yeni = g_wdg[id].alive + 1U;

        g_wdg[id].alive = (yeni == 0U) ? 1U : yeni;
    }
}

void wdg_baslat(void)
{
    uint32_t i;

    for (i = 0U; i < (uint32_t)WDG_SLOT; i++)
    {
        g_wdg[i].alive = 0U;
        g_wdg[i].last_alive = 0U;
        g_wdg[i].last_change_ms = 0U;
        g_wdg[i].timeout_ms = (i < (uint32_t)WDG_ROBOT0) ? zaman_asimi[i] : ROBOT_ZAMAN_ASIMI;
    }
}

uint32_t wdg_tara(uint32_t simdi_ms)
{
    uint32_t takilan = 0U;
    uint32_t i;

    for (i = 0U; i < (uint32_t)WDG_SLOT; i++)
    {
        wdg_slot_t *const s = &g_wdg[i];
        uint32_t const alive = s->alive;

        if ((alive == 0U) || (alive != s->last_alive))
        {
            s->last_alive = alive;
            s->last_change_ms = simdi_ms;
        }
        else if ((simdi_ms - s->last_change_ms) > (uint32_t)s->timeout_ms)
        {
            takilan |= (1U << i);
        }
        else
        {
            /* timeout dolmadi */
        }
    }
    return takilan;
}

uint32_t wdg_takilan_maske(uint32_t simdi_ms)
{
    uint32_t takilan = 0U;
    uint32_t i;

    for (i = 0U; i < (uint32_t)WDG_SLOT; i++)
    {
        wdg_slot_t const *const s = &g_wdg[i];
        uint32_t const alive = s->alive;

        if ((alive != 0U) && (alive == s->last_alive) &&
            ((simdi_ms - s->last_change_ms) > (uint32_t)s->timeout_ms))
        {
            takilan |= (1U << i);
        }
    }
    return takilan;
}

const char *wdg_slot_adi(uint32_t slot)
{
    const char *ad = "?";

    if (slot < (uint32_t)WDG_ROBOT0)
    {
        ad = gorev_adi[slot];
    }
    else if (slot < (uint32_t)WDG_PLANLAYICI)
    {
        ad = robot_adi[slot - (uint32_t)WDG_ROBOT0];
    }
    else if (slot == (uint32_t)WDG_PLANLAYICI)
    {
        ad = planlayici_adi;
    }
    else
    {
        /* gecersiz */
    }
    return ad;
}

const char *wdg_ilk_ad(uint32_t maske)
{
    const char *ad = NULL;
    uint32_t i;

    for (i = 0U; (i < (uint32_t)WDG_SLOT) && (ad == NULL); i++)
    {
        if (((maske >> i) & 1U) != 0U)
        {
            ad = wdg_slot_adi(i);
        }
    }
    return ad;
}

/* ---- Acilis sayaci ------------------------------------------------------ */

static uint32_t acilis_crc(const acilis_kaydi_t *a)
{
    return crc32_hesapla(a, offsetof(acilis_kaydi_t, crc));
}

static void acilis_muhurle(acilis_kaydi_t *a)
{
    a->magic = ACILIS_MAGIC;
    a->crc = acilis_crc(a);
}

uint32_t acilis_karar(acilis_kaydi_t *a, uint16_t neden)
{
    if ((a->magic != ACILIS_MAGIC) || (a->crc != acilis_crc(a)))
    {
        a->ardisik = 0U;            /* guc acilisi: RAM rastgele */
        a->acilis_sayisi = 0U;
    }

    a->acilis_sayisi++;
    if ((neden == HNG_RESET_FAULT) || (neden == HNG_RESET_IWDG))
    {
        if (a->ardisik < 0xFFFFUL)
        {
            a->ardisik++;
        }
    }
    else if ((neden == HNG_RESET_POR) || (neden == HNG_RESET_PIN))
    {
        a->ardisik = 0U;
    }
    else
    {
        /* SW: sayac oldugu gibi */
    }
    acilis_muhurle(a);

    return (a->ardisik >= ACILIS_SAFE_ESIGI) ? 1U : 0U;
}

void acilis_basarili(acilis_kaydi_t *a)
{
    if (a->ardisik != 0U)
    {
        a->ardisik = 0U;
        acilis_muhurle(a);
    }
}
