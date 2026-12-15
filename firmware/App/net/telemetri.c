/*
 * telemetri.c - TELEMETRY cercevesi (UDP 5001, 10 Hz)
 */
#include "telemetri.h"

void tlm_robot_kodla(const robot_t *r, uint8_t cikis[TLM_ROBOT_BOYU])
{
    if ((r != NULL) && (cikis != NULL))
    {
        cikis[0] = r->id;
        cikis[1] = r->state;
        be32_yaz(&cikis[2], (uint32_t)r->pos.x_mm);
        be32_yaz(&cikis[6], (uint32_t)r->pos.y_mm);
        be32_yaz(&cikis[10], (uint32_t)r->pos.z_mm);
        be16_yaz(&cikis[14], (uint16_t)r->vx);
        be16_yaz(&cikis[16], (uint16_t)r->vy);
        be16_yaz(&cikis[18], (uint16_t)r->vz);
        cikis[20] = r->battery_pct;
        cikis[21] = r->fault_code;
        be16_yaz(&cikis[22], r->job_id);
        be16_yaz(&cikis[24], r->job_epoch);
    }
}

void tlm_robot_coz(const uint8_t giris[TLM_ROBOT_BOYU], robot_t *r)
{
    if ((r != NULL) && (giris != NULL))
    {
        r->id = giris[0];
        r->state = giris[1];
        r->pos.x_mm = (int32_t)be32_oku(&giris[2]);
        r->pos.y_mm = (int32_t)be32_oku(&giris[6]);
        r->pos.z_mm = (int32_t)be32_oku(&giris[10]);
        r->vx = (int16_t)be16_oku(&giris[14]);
        r->vy = (int16_t)be16_oku(&giris[16]);
        r->vz = (int16_t)be16_oku(&giris[18]);
        r->battery_pct = giris[20];
        r->fault_code = giris[21];
        r->job_id = be16_oku(&giris[22]);
        r->job_epoch = be16_oku(&giris[24]);
    }
}

cerceve_sonuc_t tlm_cerceve_kodla(const robot_t *robotlar, uint8_t adet, uint16_t sira, uint8_t imzali,
                                  uint8_t *cikis, size_t cikis_boyu, size_t *yazilan)
{
    static const uint8_t etiket_yeri[HNG_ETIKET_BOYU] = { 0U };
    cerceve_sonuc_t sonuc = CERCEVE_HATA_PARAMETRE;

    if ((robotlar != NULL) && (adet > 0U) && (adet <= HNG_AZAMI_ROBOT))
    {
        uint8_t yuk[HNG_AZAMI_ROBOT * TLM_ROBOT_BOYU];
        hng_cerceve_t c;
        uint8_t k;

        for (k = 0U; k < adet; k++)
        {
            tlm_robot_kodla(&robotlar[k], &yuk[(size_t)k * TLM_ROBOT_BOYU]);
        }

        c.tip = HNG_TIP_TELEMETRY;
        c.kaynak = HNG_DUGUM_STM32;
        c.hedef = HNG_DUGUM_PC;
        c.bayraklar = (imzali != 0U) ? (uint8_t)HNG_BAYRAK_AUTH : 0U;
        c.sira = sira;
        c.yuk_boyu = (uint16_t)((uint16_t)adet * TLM_ROBOT_BOYU);
        c.yuk = yuk;
        c.etiket = (imzali != 0U) ? etiket_yeri : NULL;
        sonuc = cerceve_kodla(&c, cikis, cikis_boyu, yazilan);
    }
    return sonuc;
}
