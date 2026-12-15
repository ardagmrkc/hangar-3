/*
 * fault_kayit.c - Fault kaydi: CRC ve Modbus kodlamasi (bkz. fault_kayit.h)
 */
#include "fault_kayit.h"

#include <string.h>

#define CRC32_POLINOM       0xEDB88320U

uint32_t crc32_hesapla(const void *veri, size_t boy)
{
    const uint8_t *p = (const uint8_t *)veri;
    uint32_t crc = 0xFFFFFFFFUL;
    size_t i;

    for (i = 0U; (p != NULL) && (i < boy); i++)
    {
        uint32_t b;

        crc ^= (uint32_t)p[i];
        for (b = 0U; b < 8U; b++)
        {
            uint32_t const maske = 0U - (crc & 1U);

            crc = (crc >> 1U) ^ (CRC32_POLINOM & maske);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

void fault_muhurle(fault_record_t *f)
{
    if (f != NULL)
    {
        f->magic = FAULT_MAGIC;
        f->crc = crc32_hesapla(f, offsetof(fault_record_t, crc));
    }
}

uint32_t fault_gecerli(const fault_record_t *f)
{
    uint32_t gecerli = 0U;

    if ((f != NULL) && (f->magic == FAULT_MAGIC) &&
        (f->crc == crc32_hesapla(f, offsetof(fault_record_t, crc))))
    {
        gecerli = 1U;
    }
    return gecerli;
}

void fault_gorev_adi_yaz(fault_record_t *f, const char *ad)
{
    if (f != NULL)
    {
        uint32_t i;

        (void)memset(f->task, 0, sizeof(f->task));
        if (ad == NULL)
        {
            f->task[0] = '?';       /* ad bilinmiyor */
        }
        else
        {
            for (i = 0U; (i < (FAULT_GOREV_ADI - 1U)) && (ad[i] != '\0'); i++)
            {
                f->task[i] = ad[i];
            }
        }
    }
}

static void yaz32(uint16_t r[FREG_BOYU], uint32_t ofs, uint32_t deger)
{
    r[ofs] = (uint16_t)(deger >> 16U);
    r[ofs + 1U] = (uint16_t)(deger & 0xFFFFU);
}

void fault_regmap_kodla(const fault_record_t *f, uint16_t r[FREG_BOYU])
{
    (void)memset(r, 0, FREG_BOYU * sizeof(uint16_t));

    if ((f != NULL) && (f->type != FAULT_YOK))
    {
        uint32_t i;

        r[FREG_TIP] = (uint16_t)f->type;
        r[FREG_ARDISIK] = (f->boot_fail_count > 0xFFFFUL) ? 0xFFFFU : (uint16_t)f->boot_fail_count;
        yaz32(r, FREG_PC, f->pc);
        yaz32(r, FREG_LR, f->lr);
        yaz32(r, FREG_CFSR, f->cfsr);
        yaz32(r, FREG_HFSR, f->hfsr);
        yaz32(r, FREG_MMFAR, f->mmfar);
        yaz32(r, FREG_BFAR, f->bfar);
        yaz32(r, FREG_WDG_MASKE, f->wdg_maske);
        yaz32(r, FREG_TICK, f->tick);
        yaz32(r, FREG_SATIR, f->line);
        for (i = 0U; i < (FAULT_GOREV_ADI / 2U); i++)
        {
            uint16_t const ust = (uint16_t)(uint8_t)f->task[2U * i];
            uint16_t const alt = (uint16_t)(uint8_t)f->task[(2U * i) + 1U];

            r[FREG_GOREV + i] = (uint16_t)((uint16_t)(ust << 8U) | alt);
        }
        r[FREG_GOREV + (FAULT_GOREV_ADI / 2U) - 1U] &= 0xFF00U;  /* son karakter her zaman 0 */
        yaz32(r, FREG_XPSR, f->xpsr);
        yaz32(r, FREG_EXC_RETURN, f->exc_return);
    }
}
