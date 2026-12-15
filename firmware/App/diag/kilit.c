/*
 * kilit.c - kilit sirasi denetimli mutex'ler ve sayan semaforlar (firmware)
 *
 * Her gorevin tuttugu kilitler thread-local storage'daki bir maskede durur
 * (TLS indeksi 0; configNUM_THREAD_LOCAL_STORAGE_POINTERS = 1). Maske yalnizca
 * sahibi gorev tarafindan okunup yazilir: kritik bolum gerekmez.
 *
 * Dokumandaki denetim: configASSERT((held >> id) == 0). Burada once sayilir
 * (Live Watch'ta g_kilit.sira_ihlali), sonra assert edilir; boylece debug'da
 * ihlal aninda durur, release'de (configASSERT bos) islem basarisiz sayilir.
 *
 * Zamanlayici baslamadan once (main: paylasilan tablolarin ilk kurulumu)
 * tek akis vardir: kilit gerekmez, gorev olmadigi icin TLS ve mutex sahipligi
 * de kullanilamaz. Bu durumda kilit_al hicbir sey yapmadan 1 doner.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "kilit.h"

#include <stdint.h>

#define TLS_KILIT   0

#if (configNUM_THREAD_LOCAL_STORAGE_POINTERS < 1)
#error "kilit.c tutulan kilit maskesi icin bir TLS isaretcisi ister"
#endif

kilit_sayac_t g_kilit;

static StaticSemaphore_t mutex_tcb[KILIT_SAYISI];
static SemaphoreHandle_t mutexler[KILIT_SAYISI];
static StaticSemaphore_t kaynak_tcb[KAYNAK_SAYISI];
static SemaphoreHandle_t kaynaklar[KAYNAK_SAYISI];

static const UBaseType_t kaynak_baslangic[KAYNAK_SAYISI] =
{
    KAYNAK_SARJ_BASLANGIC, KAYNAK_SARJ_BASLANGIC, KAYNAK_SARJ_BASLANGIC,
    KAYNAK_RAMPA_BASLANGIC
};

static const char *const mutex_adi[KILIT_SAYISI] =
{
    "", "JobTableMtx", "ReservMtx", "InventoryMtx", "CryptoMtx"
};

static const char *const kaynak_adi[KAYNAK_SAYISI] =
{
    "ChargeSemA", "ChargeSemB", "ChargeSemC", "DockSem"
};

static uint32_t zamanlayici_calisiyor(void)
{
    return (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) ? 1U : 0U;
}

static uint32_t tutulan_oku(void)
{
    uint32_t maske = 0U;

    if (zamanlayici_calisiyor() != 0U)
    {
        maske = (uint32_t)(uintptr_t)pvTaskGetThreadLocalStoragePointer(NULL, TLS_KILIT);
    }
    return maske;
}

static void tutulan_yaz(uint32_t maske)
{
    vTaskSetThreadLocalStoragePointer(NULL, TLS_KILIT, (void *)(uintptr_t)maske);
}

void kilit_baslat(void)
{
    uint32_t i;

    for (i = 1U; i < KILIT_SAYISI; i++)
    {
        mutexler[i] = xSemaphoreCreateMutexStatic(&mutex_tcb[i]);
        configASSERT(mutexler[i] != NULL);
        vQueueAddToRegistry(mutexler[i], mutex_adi[i]);
    }
    for (i = 0U; i < KAYNAK_SAYISI; i++)
    {
        kaynaklar[i] = xSemaphoreCreateCountingStatic(kaynak_baslangic[i], kaynak_baslangic[i],
                                                      &kaynak_tcb[i]);
        configASSERT(kaynaklar[i] != NULL);
    }
    (void)kaynak_adi;
}

uint32_t kilit_al(kilit_id_t id)
{
    uint32_t alindi = 0U;
    uint32_t const k = (uint32_t)id;

    if ((k >= 1U) && (k < KILIT_SAYISI) && (zamanlayici_calisiyor() == 0U))
    {
        alindi = 1U;            /* main: tek akis */
    }
    else if ((k >= 1U) && (k < KILIT_SAYISI))
    {
        uint32_t const tutulan = tutulan_oku();

        if ((tutulan >> k) != 0U)
        {
            /* Ayni ya da daha buyuk numarali kilit tutulurken alinmaz. */
            g_kilit.sira_ihlali++;
            configASSERT((tutulan >> k) == 0U);
        }
        else if (xSemaphoreTake(mutexler[k], pdMS_TO_TICKS(KILIT_BEKLEME_MS)) == pdPASS)
        {
            tutulan_yaz(tutulan | (1UL << k));
            g_kilit.alinan[k]++;
            alindi = 1U;
        }
        else
        {
            g_kilit.zaman_asimi++;
        }
    }
    return alindi;
}

#if defined(HNG_FAULT_INJECT) && (HNG_FAULT_INJECT != 0)
void kilit_ham_al(kilit_id_t id)
{
    uint32_t const k = (uint32_t)id;

    if ((k >= 1U) && (k < KILIT_SAYISI))
    {
        (void)xSemaphoreTake(mutexler[k], portMAX_DELAY);   /* bilerek sonsuz */
    }
}
#endif

void kilit_birak(kilit_id_t id)
{
    uint32_t const k = (uint32_t)id;

    if ((k >= 1U) && (k < KILIT_SAYISI) && (zamanlayici_calisiyor() != 0U))
    {
        uint32_t const tutulan = tutulan_oku();

        if ((tutulan & (1UL << k)) != 0U)
        {
            tutulan_yaz(tutulan & ~(1UL << k));
            (void)xSemaphoreGive(mutexler[k]);
        }
    }
}

uint32_t kilit_tutulan(void)
{
    return tutulan_oku();
}

void kilit_bekleme_denetimi(void)
{
    uint32_t const tutulan = tutulan_oku();

    if (tutulan != 0U)
    {
        g_kilit.sira_ihlali++;
        configASSERT(tutulan == 0U);
    }
}

uint32_t kaynak_al(kaynak_id_t id)
{
    uint32_t alindi = 0U;

    if ((uint32_t)id < KAYNAK_SAYISI)
    {
        if (xSemaphoreTake(kaynaklar[id], 0U) == pdPASS)
        {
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
    if ((uint32_t)id < KAYNAK_SAYISI)
    {
        /* Sayac en fazla baslangic degerine cikar; fazla verme yok sayilir. */
        (void)xSemaphoreGive(kaynaklar[id]);
    }
}

uint32_t kaynak_bos(kaynak_id_t id)
{
    uint32_t bos = 0U;

    if ((uint32_t)id < KAYNAK_SAYISI)
    {
        bos = (uint32_t)uxSemaphoreGetCount(kaynaklar[id]);
    }
    return bos;
}

void kaynaklari_sifirla(void)
{
    uint32_t i;

    for (i = 0U; i < KAYNAK_SAYISI; i++)
    {
        uint32_t tur;

        /* Sayac en fazla baslangic kadar verilebilir: dongu sinirli. */
        for (tur = 0U; tur < (uint32_t)kaynak_baslangic[i]; tur++)
        {
            (void)xSemaphoreGive(kaynaklar[i]);
        }
    }
}
