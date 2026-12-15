/*
 * kinematik.c - x-y-z kinematik: duz parca uzerinde trapez hiz profili
 */
#include "kinematik.h"

#include <stddef.h>

#define UM_MM       1000U

static int64_t fark(int32_t son, int32_t bas)
{
    return (int64_t)son - (int64_t)bas;
}

uint32_t kin_karekok(uint64_t n)
{
    uint64_t kalan = n;
    uint64_t sonuc = 0U;
    uint64_t bit = (uint64_t)1U << 62U;
    uint32_t tur;

    /* Bit bit karekok: en fazla 32 tur. */
    for (tur = 0U; (tur < 32U) && (bit > n); tur++)
    {
        bit >>= 2U;
    }
    for (tur = 0U; (tur < 32U) && (bit != 0U); tur++)
    {
        if (kalan >= (sonuc + bit))
        {
            kalan -= sonuc + bit;
            sonuc = (sonuc >> 1U) + bit;
        }
        else
        {
            sonuc >>= 1U;
        }
        bit >>= 2U;
    }
    return (uint32_t)sonuc;
}

void kin_parca_baslat(kin_parca_t *p, pos_t bas, pos_t son)
{
    if (p != NULL)
    {
        int64_t const dx = fark(son.x_mm, bas.x_mm);
        int64_t const dy = fark(son.y_mm, bas.y_mm);
        int64_t const dz = fark(son.z_mm, bas.z_mm);

        p->bas = bas;
        p->son = son;
        p->boy_mm = kin_karekok((uint64_t)((dx * dx) + (dy * dy) + (dz * dz)));
        p->yol_um = 0U;
        p->hiz = 0U;
        if (p->boy_mm == 0U)
        {
            /* Sifir boylu parca (ya da 1 mm'den kisa): hemen varilmis say. */
            p->bas = son;
        }
    }
}

uint32_t kin_parca_uzat(kin_parca_t *p, pos_t yeni_son)
{
    uint32_t uzadi = 0U;

    if ((p != NULL) && (p->boy_mm != 0U) && (yeni_son.z_mm == p->son.z_mm))
    {
        int64_t const ax = fark(p->son.x_mm, p->bas.x_mm);
        int64_t const ay = fark(p->son.y_mm, p->bas.y_mm);
        int64_t const bx = fark(yeni_son.x_mm, p->son.x_mm);
        int64_t const by = fark(yeni_son.y_mm, p->son.y_mm);

        /* Ayni dogrultu (capraz carpim 0) ve ileri (ic carpim > 0); z sabit. */
        if ((((ax * by) - (ay * bx)) == 0) && (((ax * bx) + (ay * by)) > 0) &&
            (p->son.z_mm == p->bas.z_mm))
        {
            int64_t const dx = fark(yeni_son.x_mm, p->bas.x_mm);
            int64_t const dy = fark(yeni_son.y_mm, p->bas.y_mm);

            p->son = yeni_son;
            p->boy_mm = kin_karekok((uint64_t)((dx * dx) + (dy * dy)));
            uzadi = 1U;
        }
    }
    return uzadi;
}

uint32_t kin_uzatma_esigi_um(const kin_parca_t *p, uint32_t a_max, uint32_t dt_ms)
{
    uint64_t esik = 0U;

    if (p != NULL)
    {
        uint64_t const dv_ham = ((uint64_t)a_max * (uint64_t)dt_ms) / 1000U;
        uint64_t const dv = (dv_ham > 0U) ? dv_ham : 1U;
        uint64_t const kuantum_um = dv * (uint64_t)dt_ms;
        uint64_t const n = ((uint64_t)p->hiz / dv) + 2U;

        /* kin_adim n*dv hizi ancak kalan >= kuantum * n(n+1)/2 ise surdurur. */
        esik = (kuantum_um * n * (n + 1U)) / 2U;
    }
    return (esik > 0xFFFFFFFFU) ? 0xFFFFFFFFU : (uint32_t)esik;
}

uint32_t kin_adim(kin_parca_t *p, uint32_t v_max, uint32_t a_max, uint32_t dt_ms)
{
    uint32_t varildi = 0U;

    if (p == NULL)
    {
        varildi = 1U;
    }
    else
    {
        uint32_t const boy_um = p->boy_mm * UM_MM;
        uint32_t const kalan_um = (p->yol_um < boy_um) ? (boy_um - p->yol_um) : 0U;

        if ((kalan_um == 0U) || (p->boy_mm == 0U))
        {
            p->yol_um = boy_um;
            p->hiz = 0U;
            varildi = 1U;
        }
        else if (v_max == 0U)
        {
            p->hiz = 0U;
        }
        else
        {
            uint64_t const dv_ham = ((uint64_t)a_max * (uint64_t)dt_ms) / 1000U;
            uint64_t const dv = (dv_ham > 0U) ? dv_ham : 1U;           /* mm/s / adim */
            uint64_t const kuantum_um = dv * (uint64_t)dt_ms;            /* dv hizla 1 adim */
            /* Ayrik frenleme: n*dv hizdan dv'lik adimlarla durmak icin gereken
             * yol kuantum * n(n+1)/2. Kalan yola sigan en buyuk n: */
            uint64_t const m = (8U * (uint64_t)kalan_um) / kuantum_um;
            uint64_t const n = ((uint64_t)kin_karekok(1U + m) - 1U) / 2U;
            uint64_t yeni = n * dv;
            uint64_t adim_um;

            if (yeni > (uint64_t)v_max)
            {
                yeni = (uint64_t)v_max;
            }
            /* a_max: hiz adim basina en fazla dv degisir. */
            if (yeni > ((uint64_t)p->hiz + dv))
            {
                yeni = (uint64_t)p->hiz + dv;
            }
            else if ((yeni + dv) < (uint64_t)p->hiz)
            {
                yeni = (uint64_t)p->hiz - dv;
            }
            else
            {
                /* frenleme egrisi uzerinde */
            }

            adim_um = yeni * (uint64_t)dt_ms;
            if ((yeni == 0U) || (adim_um >= (uint64_t)kalan_um))
            {
                if ((uint64_t)p->hiz <= dv)
                {
                    /* Hedefte dur: hiz en fazla dv'den 0'a. */
                    p->yol_um = boy_um;
                    p->hiz = 0U;
                    varildi = 1U;
                }
                else
                {
                    /* Bu adimda hedefe gelinir ama hiz bir adimda 0 olamaz:
                     * hedefin 1 um onunde dv kadar yavasla, sonraki adimda dur. */
                    p->yol_um = boy_um - 1U;
                    p->hiz = (uint32_t)yeni;
                }
            }
            else
            {
                p->yol_um += (uint32_t)adim_um;
                p->hiz = (uint32_t)yeni;
            }
        }
    }
    return varildi;
}

uint32_t kin_frenle(kin_parca_t *p, uint32_t a_max, uint32_t dt_ms)
{
    uint32_t varildi = 0U;

    if (p == NULL)
    {
        varildi = 1U;
    }
    else
    {
        uint32_t const boy_um = p->boy_mm * UM_MM;
        uint32_t const kalan_um = (p->yol_um < boy_um) ? (boy_um - p->yol_um) : 0U;
        uint64_t const dv_ham = ((uint64_t)a_max * (uint64_t)dt_ms) / 1000U;
        uint32_t const dv = (dv_ham > 0U) ? (uint32_t)dv_ham : 1U;
        uint32_t const yeni = (p->hiz > dv) ? (p->hiz - dv) : 0U;
        uint64_t const adim_um = (uint64_t)yeni * (uint64_t)dt_ms;

        if ((kalan_um == 0U) || (p->boy_mm == 0U) || (adim_um >= (uint64_t)kalan_um))
        {
            /* Egri uzerinde olmayan (olmamali) durumda da sonu asma. */
            p->yol_um = boy_um;
            p->hiz = 0U;
            varildi = 1U;
        }
        else
        {
            p->yol_um += (uint32_t)adim_um;
            p->hiz = yeni;
        }
    }
    return varildi;
}

static int32_t ara_deger(int32_t bas, int32_t son, uint32_t yol_um, uint32_t boy_mm)
{
    int32_t sonuc = son;

    if (boy_mm != 0U)
    {
        int64_t const d = fark(son, bas);
        int64_t const pay = d * (int64_t)yol_um;
        int64_t const payda = (int64_t)boy_mm * (int64_t)UM_MM;

        sonuc = (int32_t)((int64_t)bas + (pay / payda));
    }
    return sonuc;
}

pos_t kin_konum(const kin_parca_t *p)
{
    pos_t k = { 0, 0, 0 };

    if (p != NULL)
    {
        k.x_mm = ara_deger(p->bas.x_mm, p->son.x_mm, p->yol_um, p->boy_mm);
        k.y_mm = ara_deger(p->bas.y_mm, p->son.y_mm, p->yol_um, p->boy_mm);
        k.z_mm = ara_deger(p->bas.z_mm, p->son.z_mm, p->yol_um, p->boy_mm);
    }
    return k;
}

static int16_t bilesen(int32_t bas, int32_t son, uint32_t hiz, uint32_t boy_mm)
{
    int16_t sonuc = 0;

    if (boy_mm != 0U)
    {
        int64_t const v = (fark(son, bas) * (int64_t)hiz) / (int64_t)boy_mm;

        if (v > (int64_t)INT16_MAX)
        {
            sonuc = INT16_MAX;
        }
        else if (v < (int64_t)INT16_MIN)
        {
            sonuc = INT16_MIN;
        }
        else
        {
            sonuc = (int16_t)v;
        }
    }
    return sonuc;
}

void kin_hiz_vektoru(const kin_parca_t *p, int16_t *vx, int16_t *vy, int16_t *vz)
{
    if ((p != NULL) && (vx != NULL) && (vy != NULL) && (vz != NULL))
    {
        *vx = bilesen(p->bas.x_mm, p->son.x_mm, p->hiz, p->boy_mm);
        *vy = bilesen(p->bas.y_mm, p->son.y_mm, p->hiz, p->boy_mm);
        *vz = bilesen(p->bas.z_mm, p->son.z_mm, p->hiz, p->boy_mm);
    }
}

void kin_durdur(kin_parca_t *p)
{
    if (p != NULL)
    {
        p->hiz = 0U;
    }
}
