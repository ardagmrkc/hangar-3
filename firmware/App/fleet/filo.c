/*
 * filo.c - robot tablosunun sahibi (firmware)
 */
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_IP.h"        /* xApplicationGetRandomNumber */
#include "filo.h"
#include "fleet_gen.h"
#include "dispatcher.h"         /* dispatcher_dunya_kur: paylasilan tablolar */
#include "kilit.h"

#include <string.h>

#define RNG_DENEME_AZAMI    16U
#define HB_YASI_AZAMI       0xFFFFU
#define TUR_AZAMI           4U      /* filo_kopyala: nesil degisirse tekrar */
#define DURAK_YOKLAMA_MS    2U
#define DURAK_HEPSI         ((1UL << FILO_KATILIMCI_SAYISI) - 1UL)

_Static_assert(FILO_KATILIMCI_SAYISI <= 32U, "durak maskesi 32 bit");

/* Robot tablosu kucuk (16 x 40 bayt); DTCM'de. */
static robot_t      robotlar[HNG_AZAMI_ROBOT];
static uint8_t      robot_sayisi;
static uint32_t     kullanilan_tohum;
static uint32_t     nesil;
static TickType_t   son_hb[HNG_AZAMI_ROBOT];

/* Durak (filo yenileme bariyeri): ModbusSrv istegi kurar, katilimcilar
 * adimlarinin arasinda kendi bitlerini isaretler. */
static volatile uint32_t durak_istegi;
static volatile uint32_t durakta;

/* Yeni filo burada uretilir, sonra tek kritik bolumde tabloya kopyalanir
 * (uretim kritik bolumun disinda kalsin). Yalnizca ModbusSrv kullanir. */
static robot_t      uretim[HNG_AZAMI_ROBOT];

static uint32_t tohum_coz(uint32_t tohum)
{
    uint32_t t = tohum;
    uint32_t deneme;

    for (deneme = 0U; (t == 0U) && (deneme < RNG_DENEME_AZAMI); deneme++)
    {
        if (xApplicationGetRandomNumber(&t) == pdFALSE)
        {
            t = 0U;
        }
    }
    configASSERT(t != 0U);
    return t;
}

void filo_baslat(uint32_t tohum)
{
    uint32_t const t = tohum_coz(tohum);
    uint8_t k;

    /* Zamanlayicidan once: baska gorev yok, kritik bolum gerekmez.
     * Paylasilan tablolar (harita, rezervasyon, semaforlar, envanter, is
     * tablosu) robot kayitlarindan once kurulur; kilit_baslat'tan sonra. */
    kullanilan_tohum = t;
    dispatcher_dunya_kur(t);
    robot_sayisi = filo_uret(t, robotlar);
    nesil = 1U;
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        son_hb[k] = 0U;
    }
}

uint32_t filo_yeniden_uret(uint32_t tohum)
{
    uint32_t const t = tohum_coz(tohum);
    uint8_t const adet = filo_uret(t, uretim);
    TickType_t const bas = xTaskGetTickCount();
    uint32_t hepsi = 0U;
    uint8_t k;

    taskENTER_CRITICAL();
    durakta = 0U;
    durak_istegi = 1U;
    taskEXIT_CRITICAL();

    /* Katilimcilar en gec bir sonraki periyot sinirinda (robotlar 2 ms,
     * Dispatcher 50 ms) durur. Cagiran
     * (ModbusSrv, oncelik 6) beklerken Dispatcher gibi dusuk oncelikliler
     * de calisir (vTaskDelay). */
    while ((hepsi == 0U) && ((xTaskGetTickCount() - bas) < pdMS_TO_TICKS(FILO_DURAK_BEKLEME_MS)))
    {
        kilit_bekleme_denetimi();
        vTaskDelay(pdMS_TO_TICKS(DURAK_YOKLAMA_MS));
        hepsi = (durakta == DURAK_HEPSI) ? 1U : 0U;
    }

    if (hepsi != 0U)
    {
        /* Butun robot gorevleri ve Dispatcher adimlarinin arasinda bekliyor:
         * paylasilan tablolara kimse dokunmuyor, kilit tutan yok. */
        dispatcher_dunya_kur(t);
    }

    taskENTER_CRITICAL();
    if (hepsi != 0U)
    {
        TickType_t const simdi = xTaskGetTickCount();

        (void)memcpy(robotlar, uretim, sizeof(robotlar));
        robot_sayisi = adet;
        kullanilan_tohum = t;
        nesil++;
        if (nesil == 0U)
        {
            nesil = 1U;         /* 0: robot gorevinin "baslamadi" degeri */
        }
        for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
        {
            son_hb[k] = simdi;
        }
    }
    durak_istegi = 0U;
    taskEXIT_CRITICAL();

    return hepsi;
}

uint32_t filo_durakta_mi(uint8_t katilimci)
{
    uint32_t dur = 0U;

    if ((durak_istegi != 0U) && (katilimci < FILO_KATILIMCI_SAYISI))
    {
        taskENTER_CRITICAL();
        if (durak_istegi != 0U)
        {
            durakta |= (1UL << katilimci);
            dur = 1U;
        }
        taskEXIT_CRITICAL();
    }
    return dur;
}

uint8_t filo_kopyala(robot_t hedef[HNG_AZAMI_ROBOT])
{
    uint8_t adet = 0U;
    uint32_t tur;

    /* Her robot ayri kisa kritik bolumde kopyalanir; arada filo yeniden
     * uretildiyse kopya iki nesli karistirmasin diye tekrarlanir. */
    for (tur = 0U; tur < TUR_AZAMI; tur++)
    {
        uint32_t bas_nesli;
        uint8_t k;

        taskENTER_CRITICAL();
        bas_nesli = nesil;
        adet = robot_sayisi;
        taskEXIT_CRITICAL();

        for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
        {
            taskENTER_CRITICAL();
            hedef[k] = robotlar[k];
            taskEXIT_CRITICAL();
        }

        if (bas_nesli == nesil)
        {
            break;
        }
    }
    return adet;
}

uint32_t filo_tohumu(void)
{
    return kullanilan_tohum;
}

uint32_t filo_nesli(void)
{
    return nesil;
}

uint32_t filo_robot_al(uint8_t k, robot_t *r, uint32_t *n, uint32_t *tohum)
{
    uint32_t aktif = 0U;

    if ((k < HNG_AZAMI_ROBOT) && (r != NULL) && (n != NULL) && (tohum != NULL))
    {
        taskENTER_CRITICAL();
        *r = robotlar[k];
        *n = nesil;
        *tohum = kullanilan_tohum;
        aktif = (k < robot_sayisi) ? 1U : 0U;
        taskEXIT_CRITICAL();
    }
    return aktif;
}

void filo_robot_yaz(uint8_t k, const robot_t *r, uint32_t n)
{
    if ((k < HNG_AZAMI_ROBOT) && (r != NULL))
    {
        taskENTER_CRITICAL();
        if ((n == nesil) && (k < robot_sayisi))
        {
            robotlar[k] = *r;
        }
        taskEXIT_CRITICAL();
    }
}

uint8_t filo_depolari(uint8_t depolar[HNG_AZAMI_ROBOT])
{
    uint8_t adet;
    uint8_t k;

    taskENTER_CRITICAL();
    adet = robot_sayisi;
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        depolar[k] = robotlar[k].depot;
    }
    taskEXIT_CRITICAL();
    return adet;
}

uint8_t filo_tipleri(uint8_t tipler[HNG_AZAMI_ROBOT])
{
    uint8_t adet;
    uint8_t k;

    taskENTER_CRITICAL();
    adet = robot_sayisi;
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        tipler[k] = robotlar[k].type;
    }
    taskEXIT_CRITICAL();
    return adet;
}

void filo_hb_kaydet(uint8_t k)
{
    if (k < HNG_AZAMI_ROBOT)
    {
        son_hb[k] = xTaskGetTickCount();    /* 32 bit yazma: tek komut */
    }
}

uint16_t filo_hb_yasi(uint8_t k)
{
    uint16_t yas = 0U;

    if (k < robot_sayisi)
    {
        TickType_t const gecen = xTaskGetTickCount() - son_hb[k];
        uint32_t const ms = (uint32_t)(((uint64_t)gecen * 1000U) / configTICK_RATE_HZ);

        yas = (ms > HB_YASI_AZAMI) ? (uint16_t)HB_YASI_AZAMI : (uint16_t)ms;
    }
    return yas;
}
