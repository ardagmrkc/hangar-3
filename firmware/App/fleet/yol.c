/*
 * yol.c - BFS yol planlama (sabit ust sinirli, ozyinelemesiz)
 */
#include "yol.h"

#include <stddef.h>

/* Ortak BFS. son != HRT_YOK: son'a; aksi halde isaret'te yasak olmayan ilk
 * hucreye. Gecilmezlik: engel[n] != 0 (yol_bul) ya da isaret[n] & ENGEL.
 * Dondurur: bulunan dugum, HRT_YOK: yok. */
static dugum_t bfs(dugum_t bas, dugum_t son, uint8_t ucan, const uint8_t *engel,
                   const uint8_t *isaret, yol_calisma_t *c)
{
    uint32_t i;
    uint32_t bas_ind = 0U;
    uint32_t son_ind = 0U;
    dugum_t bulunan = (dugum_t)HRT_YOK;

    for (i = 0U; i < HRT_DUGUM_SAYISI; i++)
    {
        c->onceki[i] = (dugum_t)HRT_YOK;
    }
    c->onceki[bas] = bas;
    c->kuyruk[son_ind] = bas;
    son_ind++;

    /* Her dugum en fazla bir kez kuyruga girer: dongu en fazla 384 tur. */
    while ((bulunan == (dugum_t)HRT_YOK) && (bas_ind < son_ind))
    {
        dugum_t komsu[4];
        dugum_t const d = c->kuyruk[bas_ind];
        uint8_t const adet = harita_komsular(d, ucan, komsu);
        uint8_t k;

        bas_ind++;
        for (k = 0U; (k < adet) && (bulunan == (dugum_t)HRT_YOK); k++)
        {
            dugum_t const n = komsu[k];
            uint8_t const engelli = (engel != NULL) ? engel[n] :
                                    ((isaret != NULL) ? (uint8_t)(isaret[n] & YOL_ISARET_ENGEL) : 0U);

            if ((c->onceki[n] == (dugum_t)HRT_YOK) && (engelli == 0U))
            {
                c->onceki[n] = d;
                c->kuyruk[son_ind] = n;
                son_ind++;
                if (son != (dugum_t)HRT_YOK)
                {
                    if (n == son)
                    {
                        bulunan = n;
                    }
                }
                else if ((isaret != NULL) && ((isaret[n] & YOL_ISARET_YASAK) == 0U))
                {
                    bulunan = n;
                }
                else
                {
                    /* aramaya devam */
                }
            }
        }
    }
    return bulunan;
}

/* onceki zincirinden bas..son yolunu yazar. Dondurur: dugum sayisi, sigmazsa 0. */
static uint16_t yolu_yaz(dugum_t bas, dugum_t son, const yol_calisma_t *c,
                         dugum_t yol[YOL_AZAMI_BOY])
{
    dugum_t d = son;
    uint32_t n = 1U;
    uint16_t boy = 0U;

    while ((d != bas) && (n <= HRT_DUGUM_SAYISI))
    {
        d = c->onceki[d];
        n++;
    }
    if (n <= YOL_AZAMI_BOY)
    {
        uint32_t i;

        d = son;
        for (i = n; i > 0U; i--)
        {
            yol[i - 1U] = d;
            d = c->onceki[d];
        }
        boy = (uint16_t)n;
    }
    return boy;
}

uint16_t yol_bul(dugum_t bas, dugum_t son, uint8_t ucan, const uint8_t *engel,
                 yol_calisma_t *c, dugum_t yol[YOL_AZAMI_BOY])
{
    uint16_t boy = 0U;

    if ((c != NULL) && (yol != NULL) && (bas < HRT_DUGUM_SAYISI) && (son < HRT_DUGUM_SAYISI))
    {
        if (bas == son)
        {
            yol[0] = bas;
            boy = 1U;
        }
        else if ((harita_gecilir(son, ucan) != 0U) && ((engel == NULL) || (engel[son] == 0U)) &&
                 (bfs(bas, son, ucan, engel, NULL, c) == son))
        {
            boy = yolu_yaz(bas, son, c, yol);
        }
        else
        {
            /* yol yok */
        }
    }
    return boy;
}

void yol_agac(dugum_t bas, uint8_t ucan, const uint8_t *engel, yol_calisma_t *c)
{
    if (c != NULL)
    {
        if (bas < HRT_DUGUM_SAYISI)
        {
            (void)bfs(bas, (dugum_t)HRT_YOK, ucan, engel, NULL, c);  /* hedefsiz: tam arama */
        }
        else
        {
            uint32_t i;

            for (i = 0U; i < HRT_DUGUM_SAYISI; i++)
            {
                c->onceki[i] = (dugum_t)HRT_YOK;
            }
        }
    }
}

uint16_t yol_cikar(const yol_calisma_t *c, dugum_t bas, dugum_t son,
                   dugum_t yol[YOL_AZAMI_BOY])
{
    uint16_t boy = 0U;

    if ((c != NULL) && (yol != NULL) && (bas < HRT_DUGUM_SAYISI) && (son < HRT_DUGUM_SAYISI) &&
        (c->onceki[bas] == bas))
    {
        if (bas == son)
        {
            yol[0] = bas;
            boy = 1U;
        }
        else if (c->onceki[son] != (dugum_t)HRT_YOK)
        {
            boy = yolu_yaz(bas, son, c, yol);
        }
        else
        {
            /* ulasilamaz */
        }
    }
    return boy;
}

uint16_t yol_en_yakin(dugum_t bas, uint8_t ucan, const uint8_t *isaret,
                      yol_calisma_t *c, dugum_t yol[YOL_AZAMI_BOY])
{
    uint16_t boy = 0U;

    if ((c != NULL) && (yol != NULL) && (isaret != NULL) && (bas < HRT_DUGUM_SAYISI))
    {
        dugum_t const n = bfs(bas, (dugum_t)HRT_YOK, ucan, NULL, isaret, c);

        if (n != (dugum_t)HRT_YOK)
        {
            boy = yolu_yaz(bas, n, c, yol);
        }
    }
    return boy;
}
