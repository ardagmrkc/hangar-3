/*
 * yol.c - hucre grafi uzerinde BFS yol planlama
 *
 * Calisma alani (kuyruk, ata, ziyaret) cagiranin yiginindadir: 3 x 134
 * bayt. Fonksiyon yeniden girilebilir; ayni anda birden fazla robot gorevi
 * cagirabilir. En kotu durum: her dugum bir kez kuyruga girer, her dugumun
 * en fazla 5 komsusu vardir.
 */
#include "yol.h"

#include <stddef.h>
#include <string.h>

#define HUCRE_DEPO      (HNG_IZGARA_KENAR * HNG_IZGARA_KENAR)  /* 36 */
#define YARIM_HUCRE     (HNG_HUCRE_MM / 2)
#define KORIDOR_Y_MM    (-4000)
#define DEPO_KENAR_MM   ((int32_t)HNG_IZGARA_KENAR * HNG_HUCRE_MM)  /* 24000 */
#define KOMSU_AZAMI     5U

uint8_t yol_hucre(uint8_t depo, uint8_t satir, uint8_t sutun)
{
    uint8_t d = YOL_GECERSIZ;

    if ((depo < HNG_DEPO_SAYISI) && (satir < HNG_IZGARA_KENAR) && (sutun < HNG_IZGARA_KENAR))
    {
        d = (uint8_t)((depo * HUCRE_DEPO) + (satir * HNG_IZGARA_KENAR) + sutun);
    }
    return d;
}

uint8_t yol_dugum_deposu(uint8_t dugum)
{
    uint8_t depo = HNG_DEPO_SAYISI;

    if (dugum < YOL_HUCRE_SAYISI)
    {
        depo = (uint8_t)(dugum / HUCRE_DEPO);
    }
    return depo;
}

pos_t yol_dugum_konumu(uint8_t dugum)
{
    pos_t p = { 0, 0, 0 };

    if (dugum < YOL_HUCRE_SAYISI)
    {
        uint32_t const depo = (uint32_t)dugum / HUCRE_DEPO;
        uint32_t const h = (uint32_t)dugum % HUCRE_DEPO;

        p.x_mm = ((int32_t)depo * HNG_DEPO_ARALIGI_MM) + YARIM_HUCRE +
                 ((int32_t)(h % HNG_IZGARA_KENAR) * HNG_HUCRE_MM);
        p.y_mm = YARIM_HUCRE + ((int32_t)(h / HNG_IZGARA_KENAR) * HNG_HUCRE_MM);
    }
    else if (dugum < YOL_DUGUM_SAYISI)
    {
        p.x_mm = YARIM_HUCRE + ((int32_t)(dugum - YOL_HUCRE_SAYISI) * HNG_HUCRE_MM);
        p.y_mm = KORIDOR_Y_MM;
    }
    else
    {
        /* gecersiz dugum */
    }
    return p;
}

uint8_t yol_konumdan_dugum(pos_t p)
{
    uint8_t d = YOL_GECERSIZ;

    if ((p.y_mm >= 0) && (p.y_mm < DEPO_KENAR_MM) && (p.x_mm >= 0))
    {
        int32_t const depo = p.x_mm / HNG_DEPO_ARALIGI_MM;
        int32_t const yerel_x = p.x_mm - (depo * HNG_DEPO_ARALIGI_MM);

        if ((depo < (int32_t)HNG_DEPO_SAYISI) && (yerel_x < DEPO_KENAR_MM))
        {
            d = yol_hucre((uint8_t)depo, (uint8_t)(p.y_mm / HNG_HUCRE_MM),
                          (uint8_t)(yerel_x / HNG_HUCRE_MM));
        }
    }
    else if ((p.y_mm < 0) && (p.y_mm >= (KORIDOR_Y_MM - YARIM_HUCRE)) && (p.x_mm >= 0))
    {
        int32_t const i = p.x_mm / HNG_HUCRE_MM;

        if (i < (int32_t)YOL_KORIDOR_SAYISI)
        {
            d = (uint8_t)(YOL_HUCRE_SAYISI + (uint32_t)i);
        }
    }
    else
    {
        /* disarida */
    }
    return d;
}

/* Komsulari sabit sirayla yazar, sayisini dondurur. */
static uint8_t komsular(uint8_t d, uint8_t k[KOMSU_AZAMI])
{
    uint8_t n = 0U;

    if (d < YOL_HUCRE_SAYISI)
    {
        uint8_t const depo = (uint8_t)(d / HUCRE_DEPO);
        uint8_t const h = (uint8_t)(d % HUCRE_DEPO);
        uint8_t const satir = (uint8_t)(h / HNG_IZGARA_KENAR);
        uint8_t const sutun = (uint8_t)(h % HNG_IZGARA_KENAR);

        if ((sutun + 1U) < HNG_IZGARA_KENAR)
        {
            k[n] = (uint8_t)(d + 1U);
            n++;
        }
        if (sutun > 0U)
        {
            k[n] = (uint8_t)(d - 1U);
            n++;
        }
        if ((satir + 1U) < HNG_IZGARA_KENAR)
        {
            k[n] = (uint8_t)(d + HNG_IZGARA_KENAR);
            n++;
        }
        if (satir > 0U)
        {
            k[n] = (uint8_t)(d - HNG_IZGARA_KENAR);
            n++;
        }
        else
        {
            /* 0. satir koridora acilir: ayni x'teki koridor dugumu */
            uint32_t const i = ((uint32_t)depo * (uint32_t)(HNG_DEPO_ARALIGI_MM / HNG_HUCRE_MM)) + sutun;

            k[n] = (uint8_t)(YOL_HUCRE_SAYISI + i);
            n++;
        }
    }
    else if (d < YOL_DUGUM_SAYISI)
    {
        uint32_t const i = (uint32_t)d - YOL_HUCRE_SAYISI;
        uint32_t const kolon_depo = (uint32_t)(HNG_DEPO_ARALIGI_MM / HNG_HUCRE_MM);  /* 10 */
        uint32_t const depo = i / kolon_depo;
        uint32_t const sutun = i % kolon_depo;

        if ((i + 1U) < YOL_KORIDOR_SAYISI)
        {
            k[n] = (uint8_t)(d + 1U);
            n++;
        }
        if (i > 0U)
        {
            k[n] = (uint8_t)(d - 1U);
            n++;
        }
        if ((depo < HNG_DEPO_SAYISI) && (sutun < HNG_IZGARA_KENAR))
        {
            k[n] = yol_hucre((uint8_t)depo, 0U, (uint8_t)sutun);
            n++;
        }
    }
    else
    {
        /* gecersiz dugum: komsu yok */
    }
    return n;
}

uint8_t yol_bul(uint8_t bas, uint8_t son, const uint8_t *engel,
                uint8_t yol[YOL_DUGUM_SAYISI])
{
    uint8_t ata[YOL_DUGUM_SAYISI];
    uint8_t kuyruk[YOL_DUGUM_SAYISI];
    uint8_t n = 0U;

    if ((yol != NULL) && (bas < YOL_DUGUM_SAYISI) && (son < YOL_DUGUM_SAYISI) &&
        ((engel == NULL) || (engel[son] == 0U) || (bas == son)))
    {
        uint32_t bas_i = 0U;
        uint32_t son_i = 0U;
        uint32_t bulundu = 0U;

        (void)memset(ata, YOL_GECERSIZ, sizeof(ata));
        ata[bas] = bas;
        kuyruk[son_i] = bas;
        son_i++;

        while ((bas_i < son_i) && (bulundu == 0U))
        {
            uint8_t const d = kuyruk[bas_i];
            uint8_t k[KOMSU_AZAMI];
            uint8_t const kn = komsular(d, k);
            uint8_t j;

            bas_i++;
            if (d == son)
            {
                bulundu = 1U;
            }
            for (j = 0U; (j < kn) && (bulundu == 0U); j++)
            {
                uint8_t const c = k[j];

                if ((ata[c] == YOL_GECERSIZ) && ((engel == NULL) || (engel[c] == 0U)))
                {
                    ata[c] = d;
                    kuyruk[son_i] = c;      /* her dugum en fazla bir kez */
                    son_i++;
                }
            }
        }

        if (ata[son] != YOL_GECERSIZ)
        {
            uint8_t d = son;
            uint32_t tur;

            /* Sondan basa: once uzunluk, sonra ters sirayla yaz. */
            n = 1U;
            for (tur = 0U; (tur < YOL_DUGUM_SAYISI) && (d != bas); tur++)
            {
                d = ata[d];
                n++;
            }
            d = son;
            for (tur = 0U; tur < n; tur++)
            {
                yol[n - 1U - tur] = d;
                d = ata[d];
            }
        }
    }
    return n;
}
