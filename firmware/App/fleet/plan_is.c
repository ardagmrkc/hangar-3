/*
 * plan_is.c - F8: robotun yol planlama isi (bkz. plan_is.h)
 *
 * Asamalar (her biri en fazla bir arama):
 *   HEDEF   gidilecek hucre: rampa yuvasi, hedefin kendisi ya da yanasma
 *           yeri (hedefin dort komsusuna tek arama, yol_agac)
 *   YOL     hedefe yol
 * Siralar: GIT = HEDEF -> YOL, YOL = YOL.
 *
 * Robotlar birbirinin uzerinden gecer: aramalarda engel yoktur (yalnizca
 * sabit harita); is paylasilan tabloya bakmaz, kilit almaz.
 */
#include "plan_is.h"
#include "davranis.h"
#include "harita.h"
#include "bfs_olcum.h"
#include "hangar_types.h"

#include <stddef.h>
#include <string.h>

#define ASAMA_YOK       0U
#define ASAMA_HEDEF     1U
#define ASAMA_YOL       2U
#define ASAMA_BITTI     3U

_Static_assert(PLAN_YER_RAMPA == DV_YER_RAMPA, "davranis.h ile ayni");
_Static_assert(PLAN_YER_YANAS == DV_YER_YANAS, "davranis.h ile ayni");

/* ---- Olculen aramalar --------------------------------------------------- */

static uint16_t ara_yol(plan_yuva_t *y, plan_calisma_t *c, dugum_t bas, dugum_t son,
                        dugum_t yol[YOL_AZAMI_BOY])
{
    uint32_t const t0 = bfs_olcum_basla();
    uint16_t const n = yol_bul(bas, son, y->istek.ucan, NULL, &c->c, yol);

    bfs_olcum_bitir(t0);
    y->is.bfs++;
    return n;
}

static void ara_agac(plan_yuva_t *y, plan_calisma_t *c)
{
    uint32_t const t0 = bfs_olcum_basla();

    yol_agac(y->istek.bas, y->istek.ucan, NULL, &c->c);
    bfs_olcum_bitir(t0);
    y->is.bfs++;
}

/* ---- Asamalar ------------------------------------------------------------ */

/* Gecilemeyen hedefin (raf, kontrol istasyonu, iade rafi) yanasilacak
 * hucresi: koridor komsularindan yolu en kisa olan. Robot zaten bir
 * komsudaysa orada kalir. Uygun komsu yoksa harita_erisim. Butun komsularin
 * yolu tek aramadan (yol_agac) cikarilir; yol_cikar yol_bul ile ayni yolu
 * verir. */
static dugum_t yanasma_sec(plan_yuva_t *y, plan_calisma_t *c, dugum_t hedef,
                           dugum_t yol[YOL_AZAMI_BOY])
{
    dugum_t komsu[4];
    uint8_t const n = harita_komsular(hedef, 0U, komsu);
    dugum_t en_iyi = harita_erisim(hedef);
    uint32_t en_iyi_puan = 0xFFFFFFFFU;
    uint8_t agac_var = 0U;
    uint8_t i;

    for (i = 0U; i < n; i++)
    {
        dugum_t const k = komsu[i];
        uint32_t puan;

        if (harita_tur(k) != HRT_KORIDOR)
        {
            continue;
        }
        if (k == y->istek.bas)
        {
            puan = 0U;
        }
        else
        {
            if (agac_var == 0U)
            {
                ara_agac(y, c);
                agac_var = 1U;
            }
            puan = yol_cikar(&c->c, y->istek.bas, k, yol);
            if (puan == 0U)
            {
                continue;
            }
        }
        if (puan < en_iyi_puan)
        {
            en_iyi_puan = puan;
            en_iyi = k;
        }
    }
    return en_iyi;
}

/* GIT isleminin gidilecek hucresi: rampa icin ayrilan yuva, gecilemeyen
 * hedef icin yanasma yeri, digerlerinde hedefin kendisi. */
static dugum_t git_hedefi(plan_yuva_t *y, plan_calisma_t *c, dugum_t yol[YOL_AZAMI_BOY])
{
    plan_istek_t const *const i = &y->istek;
    dugum_t h;

    if (i->op_yer == PLAN_YER_RAMPA)
    {
        h = harita_rampa(i->rampa);
    }
    else if (i->op_yer == PLAN_YER_YANAS)
    {
        h = yanasma_sec(y, c, i->op_dugum, yol);    /* F6: hucrede arizali robot var */
    }
    else if (harita_gecilir(i->op_dugum, i->ucan) != 0U)
    {
        h = i->op_dugum;
    }
    else
    {
        h = yanasma_sec(y, c, i->op_dugum, yol);
    }
    return h;
}

uint32_t plan_is_adim(plan_yuva_t *y, plan_calisma_t *c)
{
    uint32_t bitti = 0U;

    if ((y == NULL) || (c == NULL))
    {
        return 1U;
    }
    {
        plan_istek_t const *const i = &y->istek;
        dugum_t *const yol = y->yol[(i->tampon != 0U) ? 1U : 0U];

        if (y->is.asama == ASAMA_YOK)
        {
            y->is.bfs = 0U;
            y->is.yol_boyu = 0U;
            y->is.hedef = i->git_hedef;
            y->is.asama = (i->tur == PLAN_GIT) ? ASAMA_HEDEF : ASAMA_YOL;
        }

        if (y->is.asama == ASAMA_HEDEF)
        {
            y->is.hedef = git_hedefi(y, c, yol);
            y->is.asama = ASAMA_YOL;
        }
        else
        {
            y->is.yol_boyu = ara_yol(y, c, i->bas, y->is.hedef, yol);
            y->is.asama = ASAMA_BITTI;
        }

        if (y->is.asama == ASAMA_BITTI)
        {
            y->sonuc.sira = i->sira;
            y->sonuc.yol_boyu = y->is.yol_boyu;
            y->sonuc.git_hedef = y->is.hedef;
            y->sonuc.bfs = y->is.bfs;
            (void)memset(&y->is, 0, sizeof(y->is));     /* asama YOK, bfs 0 */
            bitti = 1U;
        }
    }
    return bitti;
}
