/*
 * regmap.c - Modbus register haritasi (ICD)
 *
 * Tek kaynak regmap.h'dir; bu dosya adresleri degerlere cevirir. Butun
 * donguler adet ile sinirlidir (FC03/04 en fazla 125).
 */
#include "regmap.h"

#include <stddef.h>

typedef struct
{
    uint16_t taban;
    uint16_t boy;
} blok_t;

/* Input register bloklari. Sonraki fazlarin bloklari (fault kaydi, zamanlama
 * tablosu, guvenli yanit) simdiden okunabilir ve 0 doner: GUI'nin yoklama
 * plani ilk gunden son haliyle calisir. */
static const blok_t input_bloklari[] =
{
    { REG_IN_FW_VERSION,   REG_IN_SISTEM_BOYU },
    { REG_IN_ROBOT_TABAN,  REG_IN_ROBOT_BOYU },
    { REG_IN_FAULT_RECORD, REG_IN_FAULT_RECORD_BOYU },
    { REG_IN_TIMING_TABLE, REG_IN_TIMING_TABLE_BOYU },
    { REG_IN_SECURE_RESP,  REG_IN_SECURE_RESP_BOYU }
};

#define INPUT_BLOK_SAYISI   (sizeof(input_bloklari) / sizeof(input_bloklari[0]))

/* [adres, adres+adet) blogun icinde mi? 32 bitte hesaplanir, tasma olmaz. */
static int aralik_icinde(uint16_t adres, uint16_t adet, uint16_t taban, uint16_t boy)
{
    uint32_t const bas = adres;
    uint32_t const son = (uint32_t)adres + (uint32_t)adet;

    return ((adet > 0U) && (bas >= taban) && (son <= ((uint32_t)taban + (uint32_t)boy))) ? 1 : 0;
}

static uint16_t ust16(uint32_t deger)
{
    return (uint16_t)(deger >> 16U);
}

static uint16_t alt16(uint32_t deger)
{
    return (uint16_t)(deger & 0xFFFFU);
}

static uint16_t bayt_cifti(uint8_t ust, uint8_t alt)
{
    return (uint16_t)(((uint16_t)ust << 8U) | (uint16_t)alt);
}

void regmap_ayarlar_varsayilan(regmap_ayarlar_t *a)
{
    if (a != NULL)
    {
        a->telem_periyot_ms = REG_TELEM_PERIYOT_VARSAYILAN;
        a->log_seviyesi = HNG_LOG_INFO;
        a->rng_tohumu = 0U;
        a->estop_istendi = 0U;
        a->telemetri_acik = 1U;     /* F3: acilista yayin (dokuman deney 5) */
        a->log_akisi_acik = 0U;
    }
}

void regmap_robot_kodla(const robot_t *r, uint16_t etkin_yetenek, uint16_t hb_yasi_ms,
                        uint16_t blok[REG_ROBOT_BLOK_BOYU])
{
    uint32_t const x = (uint32_t)r->pos.x_mm;
    uint32_t const y = (uint32_t)r->pos.y_mm;
    uint32_t const z = (uint32_t)r->pos.z_mm;

    blok[REG_ROBOT_ID_TIP] = bayt_cifti(r->id, r->type);
    blok[REG_ROBOT_DEPO_DURUM] = bayt_cifti(r->depot, r->state);
    blok[REG_ROBOT_CAPS] = r->caps;
    blok[REG_ROBOT_EFF_CAPS] = etkin_yetenek;
    blok[REG_ROBOT_X] = ust16(x);
    blok[REG_ROBOT_X + 1U] = alt16(x);
    blok[REG_ROBOT_Y] = ust16(y);
    blok[REG_ROBOT_Y + 1U] = alt16(y);
    blok[REG_ROBOT_Z] = ust16(z);
    blok[REG_ROBOT_Z + 1U] = alt16(z);
    blok[REG_ROBOT_BATARYA_ARIZA] = bayt_cifti(r->battery_pct, r->fault_code);
    blok[REG_ROBOT_JOB_ID] = r->job_id;
    blok[REG_ROBOT_JOB_EPOCH] = r->job_epoch;
    blok[REG_ROBOT_HB_YASI] = hb_yasi_ms;
    blok[14] = 0U;
    blok[15] = 0U;
}

/* Sistem blogundaki (0-21) tek bir register. */
static uint16_t sistem_registeri(const regmap_goruntu_t *g, uint16_t adres)
{
    uint16_t d;

    switch (adres)
    {
    case REG_IN_FW_VERSION:             d = REG_FW_SURUMU; break;
    case REG_IN_SYSTEM_STATE:           d = g->sistem_durumu; break;
    case REG_IN_UPTIME_S:               d = ust16(g->calisma_s); break;
    case REG_IN_UPTIME_S + 1U:          d = alt16(g->calisma_s); break;
    case REG_IN_ROBOT_COUNT:            d = g->robot_sayisi; break;
    case REG_IN_DEPOT_MODE_A:           d = g->depo_modu[0]; break;
    case REG_IN_DEPOT_MODE_A + 1U:      d = g->depo_modu[1]; break;
    case REG_IN_DEPOT_MODE_A + 2U:      d = g->depo_modu[2]; break;
    case REG_IN_CPU_LOAD_PERMILLE:      d = g->cpu_yuku_binde; break;
    case REG_IN_ACTIVE_JOBS:            d = g->aktif_is; break;
    case REG_IN_PENDING_JOBS:           d = g->bekleyen_is; break;
    case REG_IN_LOG_DROPS:              d = g->log_kaybi; break;
    case REG_IN_NET_POLICED_DROPS:      d = g->polis_kaybi; break;
    case REG_IN_MIN_FREE_NET_BUFFERS:   d = g->min_bos_tampon; break;
    case REG_IN_SESSION_ID:             d = g->oturum[0]; break;
    case REG_IN_SESSION_ID + 1U:        d = g->oturum[1]; break;
    case REG_IN_SESSION_ID + 2U:        d = g->oturum[2]; break;
    case REG_IN_SESSION_ID + 3U:        d = g->oturum[3]; break;
    case REG_IN_LAST_RESET_CAUSE:       d = g->son_reset; break;
    case REG_IN_BUILD_HASH:             d = ust16(g->surum_ozeti); break;
    case REG_IN_BUILD_HASH + 1U:        d = alt16(g->surum_ozeti); break;
    default:                            d = 0U; break;     /* 19: yedek */
    }
    return d;
}

reg_sonuc_t regmap_input_oku(const regmap_goruntu_t *g, uint16_t adres, uint16_t adet,
                             uint16_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;
    size_t b;

    for (b = 0U; b < INPUT_BLOK_SAYISI; b++)
    {
        if (aralik_icinde(adres, adet, input_bloklari[b].taban, input_bloklari[b].boy) != 0)
        {
            sonuc = REG_TAMAM;
            break;
        }
    }

    if ((sonuc == REG_TAMAM) && (g != NULL) && (cikis != NULL))
    {
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            uint16_t const a = (uint16_t)(adres + i);
            uint16_t d = 0U;

            if (a < REG_IN_SISTEM_BOYU)
            {
                d = sistem_registeri(g, a);
            }
            else if ((a >= REG_IN_ROBOT_TABAN) && (a < (REG_IN_ROBOT_TABAN + REG_IN_ROBOT_BOYU)))
            {
                uint16_t const k = (uint16_t)((a - REG_IN_ROBOT_TABAN) / REG_ROBOT_BLOK_BOYU);
                uint16_t const ofs = (uint16_t)((a - REG_IN_ROBOT_TABAN) % REG_ROBOT_BLOK_BOYU);

                /* Filoda olmayan robotun blogu sifirdir (id 0 = bos). */
                if (k < g->robot_sayisi)
                {
                    uint16_t blok[REG_ROBOT_BLOK_BOYU];

                    regmap_robot_kodla(&g->robotlar[k], g->etkin_yetenek[k], g->hb_yasi_ms[k], blok);
                    d = blok[ofs];
                }
            }
            else
            {
                d = 0U;     /* F5/F7/F8 bloklari: henuz doldurulmuyor */
            }
            cikis[i] = d;
        }
    }
    else if (sonuc == REG_TAMAM)
    {
        sonuc = REG_HATA_ADRES;     /* NULL parametre: guvenli tarafta kal */
    }
    else
    {
        /* adres hatasi: cikisa dokunulmaz */
    }

    return sonuc;
}

reg_sonuc_t regmap_holding_oku(const regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               uint16_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (cikis != NULL) &&
        (aralik_icinde(adres, adet, REG_HR_TELEM_PERIOD_MS, REG_HR_SAYISI) != 0))
    {
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            uint16_t d;

            switch ((uint16_t)(adres + i))
            {
            case REG_HR_TELEM_PERIOD_MS:    d = a->telem_periyot_ms; break;
            case REG_HR_LOG_LEVEL:          d = a->log_seviyesi; break;
            case REG_HR_RNG_SEED:           d = ust16(a->rng_tohumu); break;
            default:                        d = alt16(a->rng_tohumu); break;   /* RNG_SEED + 1 */
            }
            cikis[i] = d;
        }
        sonuc = REG_TAMAM;
    }

    return sonuc;
}

static reg_sonuc_t holding_degeri_gecerli(uint16_t adres, uint16_t deger)
{
    reg_sonuc_t sonuc = REG_TAMAM;

    if (adres == REG_HR_TELEM_PERIOD_MS)
    {
        if ((deger < REG_TELEM_PERIYOT_ASGARI) || (deger > REG_TELEM_PERIYOT_AZAMI))
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (adres == REG_HR_LOG_LEVEL)
    {
        if (deger > HNG_LOG_DEBUG)
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else
    {
        /* RNG_SEED: her deger gecerli */
    }
    return sonuc;
}

reg_sonuc_t regmap_holding_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (giris != NULL) &&
        (aralik_icinde(adres, adet, REG_HR_TELEM_PERIOD_MS, REG_HR_SAYISI) != 0))
    {
        uint16_t i;

        sonuc = REG_TAMAM;
        for (i = 0U; i < adet; i++)
        {
            if (holding_degeri_gecerli((uint16_t)(adres + i), giris[i]) != REG_TAMAM)
            {
                sonuc = REG_HATA_DEGER;
                break;
            }
        }

        if (sonuc == REG_TAMAM)
        {
            for (i = 0U; i < adet; i++)
            {
                uint16_t const d = giris[i];

                switch ((uint16_t)(adres + i))
                {
                case REG_HR_TELEM_PERIOD_MS:
                    a->telem_periyot_ms = d;
                    break;
                case REG_HR_LOG_LEVEL:
                    a->log_seviyesi = d;
                    break;
                case REG_HR_RNG_SEED:
                    a->rng_tohumu = ((uint32_t)d << 16U) | (a->rng_tohumu & 0xFFFFU);
                    break;
                default:    /* RNG_SEED + 1 */
                    a->rng_tohumu = (a->rng_tohumu & 0xFFFF0000U) | (uint32_t)d;
                    break;
                }
            }
        }
    }

    return sonuc;
}

reg_sonuc_t regmap_coil_oku(const regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                            uint8_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (cikis != NULL) &&
        (aralik_icinde(adres, adet, REG_COIL_ESTOP_ENGAGE, REG_COIL_SAYISI) != 0))
    {
        uint8_t const bitler[REG_COIL_SAYISI] =
        {
            a->estop_istendi, a->telemetri_acik, a->log_akisi_acik
        };
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            cikis[i] = bitler[adres + i];
        }
        sonuc = REG_TAMAM;
    }

    return sonuc;
}

reg_sonuc_t regmap_discrete_oku(const regmap_goruntu_t *g, uint16_t adres, uint16_t adet,
                                uint8_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((g != NULL) && (cikis != NULL) &&
        (aralik_icinde(adres, adet, REG_DI_ESTOP_ACTIVE, REG_DI_SAYISI) != 0))
    {
        uint8_t bitler[REG_DI_SAYISI];
        uint8_t ariza = 0U;
        uint16_t i;
        uint8_t k;

        for (k = 0U; (k < g->robot_sayisi) && (k < HNG_AZAMI_ROBOT); k++)
        {
            if (g->robotlar[k].state == HNG_RDURUM_FAULT)
            {
                ariza = 1U;
            }
        }

        bitler[REG_DI_ESTOP_ACTIVE] = (g->sistem_durumu == HNG_SISTEM_ESTOP) ? 1U : 0U;
        bitler[REG_DI_ANY_FAULT] = ariza;
        bitler[REG_DI_SECURE_SESSION_READY] = (g->guvenli_oturum_hazir != 0U) ? 1U : 0U;
        bitler[REG_DI_LAST_BOOT_WAS_FAULT] = (g->son_acilis_fault != 0U) ? 1U : 0U;

        for (i = 0U; i < adet; i++)
        {
            cikis[i] = bitler[adres + i];
        }
        sonuc = REG_TAMAM;
    }

    return sonuc;
}

reg_sonuc_t regmap_coil_yaz(regmap_ayarlar_t *a, uint16_t adres, uint8_t deger)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (adres < REG_COIL_SAYISI))
    {
        sonuc = REG_TAMAM;
        if (deger > 1U)
        {
            sonuc = REG_HATA_DEGER;
        }
        else if (adres == REG_COIL_ESTOP_ENGAGE)
        {
            if (deger == 1U)
            {
                a->estop_istendi = 1U;
            }
            else if (a->estop_istendi != 0U)
            {
                sonuc = REG_HATA_DEGER;     /* kaldirma yalnizca guvenli kanaldan */
            }
            else
            {
                /* zaten kapali: degisiklik yok */
            }
        }
        else if (adres == REG_COIL_TELEMETRY_ENABLE)
        {
            a->telemetri_acik = deger;
        }
        else
        {
            a->log_akisi_acik = deger;
        }
    }

    return sonuc;
}
