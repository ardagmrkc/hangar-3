/*
 * kilit_host.c - kilit.h'nin PC uygulamasi (host testleri ve simulator)
 *
 * PC'de her sey tek is parcaciginda calisir: mutex'ler gercekten beklemez,
 * yalnizca kilit sirasi ve "kilit tutarken bloklama" kurallari denetlenir.
 * Ihlaller g_kilit.sira_ihlali'nde sayilir; testler sonunda 0 oldugunu
 * dogrular. Ayni kilidi iki kez almak (ozyineleme) de ihlaldir: firmware'de
 * mutex ozyinelemeli degildir, ikinci alma 10 ms sonra zaman asimina duser.
 */
#include "kilit.h"

kilit_sayac_t g_kilit;

static uint32_t tutulan;
static uint32_t bos[KAYNAK_SAYISI];

static const uint32_t baslangic[KAYNAK_SAYISI] =
{
    KAYNAK_SARJ_BASLANGIC, KAYNAK_SARJ_BASLANGIC, KAYNAK_SARJ_BASLANGIC,
    KAYNAK_RAMPA_BASLANGIC
};

void kilit_baslat(void)
{
    uint32_t i;

    tutulan = 0U;
    for (i = 0U; i < KILIT_SAYISI; i++)
    {
        g_kilit.alinan[i] = 0U;
    }
    g_kilit.zaman_asimi = 0U;
    g_kilit.sira_ihlali = 0U;
    g_kilit.kaynak_red = 0U;
    kaynaklari_sifirla();
}

uint32_t kilit_al(kilit_id_t id)
{
    uint32_t alindi = 0U;
    uint32_t const k = (uint32_t)id;

    if ((k >= 1U) && (k < KILIT_SAYISI))
    {
        if ((tutulan >> k) != 0U)
        {
            g_kilit.sira_ihlali++;
        }
        else
        {
            tutulan |= (1UL << k);
            g_kilit.alinan[k]++;
            alindi = 1U;
        }
    }
    return alindi;
}

void kilit_birak(kilit_id_t id)
{
    uint32_t const k = (uint32_t)id;

    if ((k >= 1U) && (k < KILIT_SAYISI))
    {
        tutulan &= ~(1UL << k);
    }
}

uint32_t kilit_tutulan(void)
{
    return tutulan;
}

void kilit_bekleme_denetimi(void)
{
    if (tutulan != 0U)
    {
        g_kilit.sira_ihlali++;
    }
}

uint32_t kaynak_al(kaynak_id_t id)
{
    uint32_t alindi = 0U;

    if ((uint32_t)id < KAYNAK_SAYISI)
    {
        if (bos[id] > 0U)
        {
            bos[id]--;
            alindi = 1U;
        }
        else
        {
            g_kilit.kaynak_red++;
        }
    }
    return alindi;
}

void kaynak_ver(kaynak_id_t id)
{
    if (((uint32_t)id < KAYNAK_SAYISI) && (bos[id] < baslangic[id]))
    {
        bos[id]++;
    }
}

uint32_t kaynak_bos(kaynak_id_t id)
{
    return ((uint32_t)id < KAYNAK_SAYISI) ? bos[id] : 0U;
}

void kaynaklari_sifirla(void)
{
    uint32_t i;

    for (i = 0U; i < KAYNAK_SAYISI; i++)
    {
        bos[i] = baslangic[i];
    }
}
