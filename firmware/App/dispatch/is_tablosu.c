/*
 * is_tablosu.c - is ve siparis tablolari (JobTableMutex, kilit 1)
 */
#include "is_tablosu.h"
#include "kilit.h"
#include "hangar_types.h"
#include "log_kayit.h"

#include <stddef.h>
#include <string.h>

is_sayac_t g_is;

static is_tablosu_t tablo;

static uint32_t kilitle(void)
{
    uint32_t const alindi = kilit_al(KILIT_IS_TABLOSU);

    if (alindi == 0U)
    {
        g_is.kilit_hatasi++;
    }
    return alindi;
}

void is_tablosu_sifirla(void)
{
    if (kilitle() != 0U)
    {
        /* Son kimlikler korunur: eski filodan gec kalan bir robot yazmasi
         * yeni bir isle karismasin. */
        uint16_t const is_id = tablo.son_is_id;
        uint16_t const sip_id = tablo.son_siparis_id;

        (void)memset(&tablo, 0, sizeof(tablo));
        tablo.son_is_id = is_id;
        tablo.son_siparis_id = sip_id;
        kilit_birak(KILIT_IS_TABLOSU);
    }
}

is_tablosu_t *is_tablosu_kilitle(void)
{
    return (kilitle() != 0U) ? &tablo : NULL;
}

void is_tablosu_birak(void)
{
    kilit_birak(KILIT_IS_TABLOSU);
}

uint32_t is_tablosu_kopyala(is_tablosu_t *hedef)
{
    uint32_t tamam = 0U;

    if ((hedef != NULL) && (kilitle() != 0U))
    {
        *hedef = tablo;
        kilit_birak(KILIT_IS_TABLOSU);
        tamam = 1U;
    }
    return tamam;
}

/* Is olayi (F5 olay katalogu): is u16, epoch u16, robot u8, sonuc u8.
 * log_olay bloklamaz (kuyruk doluysa LOG_DROPS), kilit altinda cagrilabilir. */
static void is_logu(uint8_t seviye, uint16_t olay, uint16_t id, uint16_t epoch, uint8_t robot,
                    uint8_t sonuc)
{
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    log_arg16(a, 0U, id);
    log_arg16(a, 2U, epoch);
    a[4] = robot;
    a[5] = sonuc;
    log_olay(LOG_SRC_DISPATCHER, seviye, olay, a, 6U);
}

/* Kilit tutulurken: id'li is, robotun ve epoch'u ayniysa. Is yoksa (F6:
 * devredilen is bitip silindiyse) ya da epoch / sahip uyusmuyorsa yazma
 * eskidir: sayilir ve loglanir. */
static is_t *sahipli_is(uint16_t id, uint16_t epoch, uint8_t robot)
{
    uint32_t i;
    is_t *bulunan = NULL;
    uint32_t eski = (id != 0U) ? 1U : 0U;

    for (i = 0U; (i < IS_AZAMI) && (id != 0U); i++)
    {
        is_t *j = &tablo.isler[i];

        if (j->id == id)
        {
            if ((j->epoch == epoch) && (j->sahip == robot) &&
                ((j->durum == IS_ASSIGNED) || (j->durum == IS_IN_PROGRESS)))
            {
                bulunan = j;
                eski = 0U;
            }
            break;
        }
    }
    if (eski != 0U)
    {
        g_is.fencing_red++;
        is_logu(HNG_LOG_WARN, EVT_STALE_EPOCH, id, epoch, robot, 0U);
    }
    return bulunan;
}

uint32_t is_kabul(uint16_t id, uint16_t epoch, uint8_t robot)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        is_t *j = sahipli_is(id, epoch, robot);

        if (j != NULL)
        {
            j->durum = IS_IN_PROGRESS;
            j->kira_yeni = 1U;
            tamam = 1U;
        }
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return tamam;
}

uint32_t is_ilerleme(uint16_t id, uint16_t epoch, uint8_t robot, uint16_t adim)
{
    uint32_t sonuc = IS_YAZ_KILIT;

    if (kilitle() != 0U)
    {
        is_t *j = sahipli_is(id, epoch, robot);

        if (j != NULL)
        {
            j->adim = adim;
            j->kira_yeni = 1U;
            sonuc = IS_YAZ_TAMAM;
        }
        else
        {
            sonuc = IS_YAZ_RED;
        }
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return sonuc;
}

uint32_t is_bitir(uint16_t id, uint16_t epoch, uint8_t robot, uint8_t sonuc)
{
    uint32_t tamam = IS_YAZ_KILIT;

    if (kilitle() != 0U)
    {
        is_t *j = sahipli_is(id, epoch, robot);

        tamam = IS_YAZ_RED;
        if (j != NULL)
        {
            j->sonuc = sonuc;
            j->durum = ((sonuc == IS_SONUC_TAMAM) || (sonuc == IS_SONUC_HASARLI)) ? IS_DONE : IS_FAILED;
            tamam = IS_YAZ_TAMAM;
            if (j->durum == IS_DONE)
            {
                is_logu(HNG_LOG_INFO, EVT_JOB_DONE, id, epoch, robot, sonuc);
            }
            else
            {
                is_logu(HNG_LOG_WARN, EVT_JOB_FAIL, id, epoch, robot, sonuc);
            }
        }
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return tamam;
}

uint32_t is_reddet(uint16_t id, uint16_t epoch, uint8_t robot, uint8_t sonuc)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        is_t *j = sahipli_is(id, epoch, robot);

        if (j != NULL)
        {
            /* Is beklemeye doner; Dispatcher baska robota (ya da sonra
             * ayni robota) yeniden atar. Epoch artar: eski atama gecersiz. */
            if ((robot >= HNG_DUGUM_ROBOT_ILK) && (robot <= HNG_DUGUM_ROBOT_SON))
            {
                j->red_maskesi |= (uint16_t)(1UL << ((uint32_t)robot - HNG_DUGUM_ROBOT_ILK));
            }
            j->sonuc = sonuc;
            j->durum = IS_PENDING;
            j->sahip = IS_YOK_ROBOT;
            j->epoch++;
            tamam = 1U;
        }
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return tamam;
}

uint32_t is_askiya_al(uint16_t id, uint16_t epoch, uint8_t robot, uint16_t adim)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        is_t *j = sahipli_is(id, epoch, robot);

        /* Yalnizca istek hala duruyorsa: Dispatcher istegi geri aldiysa
         * (bekleyen is baska robot buldu) robot isine devam eder. */
        if ((j != NULL) && (j->askiya_lehine != 0U))
        {
            j->adim = adim;
            j->durum = IS_SUSPENDED;
            j->sahip = IS_YOK_ROBOT;
            j->epoch++;
            j->askiya_lehine = 0U;
            j->gonderim = 0U;
            if (j->askiya_sayisi < 0xFFU)
            {
                j->askiya_sayisi++;
            }
            g_is.askiya++;
            tamam = 1U;
        }
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return tamam;
}

uint32_t is_askiya_reddet(uint16_t id, uint16_t epoch, uint8_t robot)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        is_t *j = sahipli_is(id, epoch, robot);

        if ((j != NULL) && (j->askiya_lehine != 0U))
        {
            j->askiya_lehine = 0U;
            g_is.askiya_red++;
            tamam = 1U;
        }
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return tamam;
}

uint32_t is_gecerli(uint16_t id, uint16_t epoch, uint8_t robot)
{
    uint32_t gecerli = 0U;

    if (kilitle() != 0U)
    {
        gecerli = (sahipli_is(id, epoch, robot) != NULL) ? 1U : 0U;
        kilit_birak(KILIT_IS_TABLOSU);
    }
    return gecerli;
}
