/*
 * rezervasyon.c - hucre rezervasyonu (ReservationMutex, kilit 2)
 *
 * Tablo 2 x 384 bayt; robot basina kayitlar 16 robot icin. Butun donguler
 * dugum sayisi ya da parca boyu ile sinirlidir.
 */
#include "rezervasyon.h"
#include "kilit.h"
#include "robot.h"

#include <stddef.h>
#include <string.h>

rez_sayac_t g_rez;

static uint8_t sahip[REZ_KATMAN_SAYISI][HRT_DUGUM_SAYISI];
static uint8_t bekledigi[HNG_AZAMI_ROBOT];
static dugum_t hedefler[HNG_AZAMI_ROBOT];
static dugum_t konumlar[HNG_AZAMI_ROBOT];
static uint8_t hareketsiz[HNG_AZAMI_ROBOT];     /* F6: arizali robot */

static uint32_t robot_indeksi(uint8_t robot, uint32_t *k)
{
    uint32_t gecerli = 0U;

    if ((robot >= HNG_DUGUM_ROBOT_ILK) && (robot <= HNG_DUGUM_ROBOT_SON))
    {
        *k = (uint32_t)robot - HNG_DUGUM_ROBOT_ILK;
        gecerli = 1U;
    }
    return gecerli;
}

static uint32_t kilitle(void)
{
    uint32_t const alindi = kilit_al(KILIT_REZERVASYON);

    if (alindi == 0U)
    {
        g_rez.kilit_hatasi++;
    }
    return alindi;
}

void rez_sifirla(void)
{
    uint32_t k;

    if (kilitle() != 0U)
    {
        (void)memset(sahip, (int)REZ_BOS, sizeof(sahip));
        for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
        {
            bekledigi[k] = REZ_BOS;
            hedefler[k] = (dugum_t)HRT_YOK;
            konumlar[k] = (dugum_t)HRT_YOK;
            hareketsiz[k] = 0U;
        }
        kilit_birak(KILIT_REZERVASYON);
    }
}

uint32_t rez_al(uint8_t robot, uint8_t katman, dugum_t d)
{
    uint32_t alindi = 0U;
    uint32_t k;

    if ((katman < REZ_KATMAN_SAYISI) && (d < HRT_DUGUM_SAYISI) &&
        (robot_indeksi(robot, &k) != 0U) && (kilitle() != 0U))
    {
        if ((sahip[katman][d] == REZ_BOS) || (sahip[katman][d] == robot))
        {
            if (sahip[katman][d] == REZ_BOS)
            {
                g_rez.alinan++;
            }
            sahip[katman][d] = robot;
            alindi = 1U;
        }
        else
        {
            g_rez.engellenen++;
        }
        kilit_birak(KILIT_REZERVASYON);
    }
    return alindi;
}

uint16_t rez_yol_al(uint8_t robot, uint8_t katman, const dugum_t *yol, uint16_t bas,
                    uint16_t son, uint8_t *engelleyen)
{
    uint16_t alinan = 0U;
    uint32_t k;

    if (engelleyen != NULL)
    {
        *engelleyen = REZ_BOS;
    }
    if ((yol != NULL) && (katman < REZ_KATMAN_SAYISI) && (son > bas) &&
        (robot_indeksi(robot, &k) != 0U) && (kilitle() != 0U))
    {
        uint16_t i;
        uint8_t dur = 0U;

        for (i = (uint16_t)(bas + 1U); (i <= son) && (dur == 0U); i++)
        {
            dugum_t const d = yol[i];

            if (d >= HRT_DUGUM_SAYISI)
            {
                dur = 1U;
            }
            else if ((sahip[katman][d] == REZ_BOS) || (sahip[katman][d] == robot))
            {
                if (sahip[katman][d] == REZ_BOS)
                {
                    g_rez.alinan++;
                }
                sahip[katman][d] = robot;
                alinan++;
            }
            else
            {
                if ((alinan == 0U) && (engelleyen != NULL))
                {
                    *engelleyen = sahip[katman][d];
                }
                g_rez.engellenen++;
                dur = 1U;
            }
        }
        bekledigi[k] = ((alinan == 0U) && (engelleyen != NULL)) ? *engelleyen : REZ_BOS;
        kilit_birak(KILIT_REZERVASYON);
    }
    return alinan;
}

void rez_birak(uint8_t robot, uint8_t katman, dugum_t d)
{
    if ((katman < REZ_KATMAN_SAYISI) && (d < HRT_DUGUM_SAYISI) && (kilitle() != 0U))
    {
        if (sahip[katman][d] == robot)
        {
            sahip[katman][d] = REZ_BOS;
        }
        kilit_birak(KILIT_REZERVASYON);
    }
}

void rez_robotu_birak(uint8_t robot, uint8_t katman, dugum_t haric)
{
    rez_robotu_birak_iki(robot, katman, haric, (dugum_t)HRT_YOK);
}

void rez_robotu_birak_iki(uint8_t robot, uint8_t katman, dugum_t haric1, dugum_t haric2)
{
    if ((katman < REZ_KATMAN_SAYISI) && (kilitle() != 0U))
    {
        uint32_t d;

        for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
        {
            if ((sahip[katman][d] == robot) && (d != (uint32_t)haric1) && (d != (uint32_t)haric2))
            {
                sahip[katman][d] = REZ_BOS;
            }
        }
        kilit_birak(KILIT_REZERVASYON);
    }
}

uint8_t rez_sahibi(uint8_t katman, dugum_t d)
{
    return ((katman < REZ_KATMAN_SAYISI) && (d < HRT_DUGUM_SAYISI)) ? sahip[katman][d] : REZ_BOS;
}

void rez_engeller(uint8_t robot, uint8_t katman, uint8_t engel[HRT_DUGUM_SAYISI])
{
    if ((engel != NULL) && (katman < REZ_KATMAN_SAYISI))
    {
        uint32_t d;

        if (kilitle() != 0U)
        {
            for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
            {
                engel[d] = ((sahip[katman][d] != REZ_BOS) && (sahip[katman][d] != robot)) ? 1U : 0U;
            }
            kilit_birak(KILIT_REZERVASYON);
        }
        else
        {
            (void)memset(engel, 0, HRT_DUGUM_SAYISI);
        }
    }
}

void rez_hareketsiz_engeller(uint8_t robot, uint8_t katman, uint8_t engel[HRT_DUGUM_SAYISI])
{
    if ((engel != NULL) && (katman < REZ_KATMAN_SAYISI))
    {
        uint32_t d;

        (void)memset(engel, 0, HRT_DUGUM_SAYISI);
        if (kilitle() != 0U)
        {
            for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
            {
                uint8_t const s = sahip[katman][d];
                uint32_t k;

                if ((s != REZ_BOS) && (s != robot) && (robot_indeksi(s, &k) != 0U) &&
                    (hareketsiz[k] != 0U))
                {
                    engel[d] = 1U;
                }
            }
            kilit_birak(KILIT_REZERVASYON);
        }
    }
}

uint32_t rez_robot_hucre_sayisi(uint8_t robot, uint8_t katman)
{
    uint32_t adet = 0U;
    uint32_t d;

    if (katman < REZ_KATMAN_SAYISI)
    {
        for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
        {
            if (sahip[katman][d] == robot)
            {
                adet++;
            }
        }
    }
    return adet;
}

void rez_hedef_yaz(uint8_t robot, dugum_t hedef)
{
    uint32_t k;

    if (robot_indeksi(robot, &k) != 0U)
    {
        hedefler[k] = hedef;
    }
}

dugum_t rez_hedef(uint8_t robot)
{
    uint32_t k;
    dugum_t h = (dugum_t)HRT_YOK;

    if (robot_indeksi(robot, &k) != 0U)
    {
        h = hedefler[k];
    }
    return h;
}

void rez_konum_yaz(uint8_t robot, dugum_t konum)
{
    uint32_t k;

    if (robot_indeksi(robot, &k) != 0U)
    {
        konumlar[k] = konum;
    }
}

dugum_t rez_konum(uint8_t robot)
{
    uint32_t k;
    dugum_t h = (dugum_t)HRT_YOK;

    if (robot_indeksi(robot, &k) != 0U)
    {
        h = konumlar[k];
    }
    return h;
}

uint8_t rez_bekledigi(uint8_t robot)
{
    uint32_t k;
    uint8_t b = REZ_BOS;

    if (robot_indeksi(robot, &k) != 0U)
    {
        b = bekledigi[k];
    }
    return b;
}

void rez_hareketsiz_yaz(uint8_t robot, uint8_t evet)
{
    uint32_t k;

    if (robot_indeksi(robot, &k) != 0U)
    {
        hareketsiz[k] = (evet != 0U) ? 1U : 0U;
    }
}

uint8_t rez_hareketsiz(uint8_t robot)
{
    uint32_t k;
    uint8_t h = 0U;

    if (robot_indeksi(robot, &k) != 0U)
    {
        h = hareketsiz[k];
    }
    return h;
}

void rez_bekleme_sil(uint8_t robot)
{
    uint32_t k;

    if (robot_indeksi(robot, &k) != 0U)
    {
        bekledigi[k] = REZ_BOS;
    }
}
