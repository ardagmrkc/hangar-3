/*
 * logger.c - Logger gorevi, LogQueue ve kara kutu (bkz. logger.h)
 *
 * HNG-R-01: Logger gorevi 100 ms periyotla uyanir, kuyruktan bloklamadan
 * alir. log_olay() hicbir zaman bloklamaz (timeout 0). HNG-R-02: kuyruk,
 * gorev ve havuz statik.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "gorev_tablosu.h"
#include "logger.h"
#include "zaman.h"
#include "wdg.h"
#include "net_tx.h"
#include "frame.h"
#include "hangar_types.h"
#include "wcet.h"

#include <string.h>

logger_durumu_t g_logger;

/* F8 adim 5: dusuk oncelikli servis verisi AXI SRAM'de (".axi_bss", acilista
 * sifirlanir, onbellekli); DTCM kontrol ve planlama verisine ayrildi. */
static StackType_t   logger_yigini[YIGIN_LOGGER] @ ".axi_bss";
static StaticTask_t  logger_tcb;

static StaticQueue_t log_kuyrugu_tcb;
static __no_init uint8_t log_kuyrugu_alani[LOG_KUYRUK_DERINLIGI * sizeof(log_rec_t)] @ ".axi_sram";
static QueueHandle_t log_kuyrugu;

/* Kara kutu: DTCM, silinmeyen bolum (linker: .noinit_dtcm). */
__no_init static kara_kutu_t g_kk @ ".noinit_dtcm";

/* Cerceve havuzu: Logger yazar, NetTx gonderip birakir. */
#define HAVUZ_CERCEVE   (HNG_BASLIK_BOYU + LOG_YUK_AZAMI + HNG_CRC_BOYU)
static __no_init uint8_t havuz[LOG_HAVUZ][HAVUZ_CERCEVE] @ ".axi_sram";
static uint16_t havuz_boy[LOG_HAVUZ];
static volatile uint8_t havuz_dolu[LOG_HAVUZ];

static volatile uint8_t log_seviyesi = HNG_LOG_INFO;
static volatile uint8_t akis_acik = 1U;
static volatile uint8_t dokum_istendi;
static uint16_t cerceve_sira;

/* Akis partisi ve dokum durumu (yalnizca Logger gorevi). */
static log_rec_t parti[LOG_CERCEVE_KAYIT] @ ".axi_bss";
static uint32_t parti_adet;
static TickType_t parti_basi;
static uint32_t dokum_halka = BB_HALKA;
static uint32_t dokum_ind;
static uint32_t dokum_adet;
static log_rec_t dokum_tampon[LOG_CERCEVE_KAYIT] @ ".axi_bss";
static uint8_t yuk[LOG_YUK_AZAMI] @ ".axi_bss";

void log_olay(uint8_t src, uint8_t level, uint16_t event, const void *arg, uint32_t arg_boy)
{
    if ((level <= log_seviyesi) && (log_kuyrugu != NULL))
    {
        log_rec_t k;
        uint16_t bu;

        if (xPortIsInsideInterrupt() != pdFALSE)
        {
            UBaseType_t const durum = taskENTER_CRITICAL_FROM_ISR();
            BaseType_t uyandir = pdFALSE;

            bu = g_logger.seq;
            g_logger.seq++;
            log_kayit_doldur(&k, zaman_us(), bu, src, level, event, arg, arg_boy);
            if (xQueueSendFromISR(log_kuyrugu, &k, &uyandir) != pdPASS)
            {
                g_logger.kayip++;
            }
            taskEXIT_CRITICAL_FROM_ISR(durum);
            (void)uyandir;      /* Logger periyodik: hemen uyandirmaya gerek yok */
        }
        else
        {
            /* seq ve kuyruk sirasi ayni kalsin: ikisi bir kritik bolumde.
             * Kuyruga yazma bekleme olmadan kritik bolumde yapilabilir. */
            taskENTER_CRITICAL();
            bu = g_logger.seq;
            g_logger.seq++;
            log_kayit_doldur(&k, zaman_us(), bu, src, level, event, arg, arg_boy);
            if (xQueueSend(log_kuyrugu, &k, 0U) != pdPASS)
            {
                g_logger.kayip++;
            }
            taskEXIT_CRITICAL();
        }
    }
}

void logger_ayar(uint8_t seviye, uint8_t akis)
{
    log_seviyesi = (seviye <= HNG_LOG_DEBUG) ? seviye : HNG_LOG_DEBUG;
    akis_acik = (akis != 0U) ? 1U : 0U;
}

void logger_dokum_iste(void)
{
    dokum_istendi = 1U;
}

const uint8_t *logger_cerceve(uint8_t indeks, size_t *boy)
{
    const uint8_t *c = NULL;

    if ((indeks < LOG_HAVUZ) && (havuz_dolu[indeks] != 0U) && (boy != NULL))
    {
        *boy = havuz_boy[indeks];
        c = havuz[indeks];
    }
    return c;
}

void logger_cerceve_birak(uint8_t indeks)
{
    if (indeks < LOG_HAVUZ)
    {
        havuz_dolu[indeks] = 0U;
    }
}

/* Kayitlari bir LOG_RECORD cercevesine kodlar ve NetTx'e verir.
 * 1: gonderildi (kuyruga kondu), 0: havuz ya da TxQueue dolu. */
static uint32_t cerceve_gonder(uint8_t bayrak, const log_rec_t *kayitlar, uint32_t adet)
{
    uint32_t tamam = 0U;
    uint8_t i;

    for (i = 0U; (i < LOG_HAVUZ) && (havuz_dolu[i] != 0U); i++)
    {
        /* bos havuz ara */
    }
    if (i < LOG_HAVUZ)
    {
        size_t const yb = log_yuk_kodla(bayrak, kayitlar, adet, yuk, sizeof(yuk));
        hng_cerceve_t c;
        size_t yazilan = 0U;

        c.tip = HNG_TIP_LOG_RECORD;
        c.kaynak = HNG_DUGUM_STM32;
        c.hedef = HNG_DUGUM_PC;
        c.bayraklar = 0U;
        c.sira = cerceve_sira;
        c.yuk_boyu = (uint16_t)yb;
        c.yuk = yuk;
        c.etiket = NULL;
        if ((yb > 0U) && (cerceve_kodla(&c, havuz[i], sizeof(havuz[i]), &yazilan) == CERCEVE_TAMAM))
        {
            net_tx_oge_t oge;

            (void)memset(&oge, 0, sizeof(oge));
            oge.hedef = NET_TX_HEDEF_LOG;
            oge.boy = 1U;
            oge.veri[0] = i;
            havuz_boy[i] = (uint16_t)yazilan;
            havuz_dolu[i] = 1U;
            if (net_tx_gonder(&oge) != 0U)
            {
                cerceve_sira++;
                g_logger.cerceve++;
                tamam = 1U;
            }
            else
            {
                havuz_dolu[i] = 0U;
            }
        }
    }
    return tamam;
}

static void parti_gonder(void)
{
    if (parti_adet > 0U)
    {
        if (cerceve_gonder(0U, parti, parti_adet) == 0U)
        {
            g_logger.cerceve_dusen++;   /* kayitlar kara kutuda duruyor */
        }
        parti_adet = 0U;
    }
}

static void kayit_isle(const log_rec_t *k)
{
    bb_ekle(&g_kk, k);
    g_logger.yazilan++;
    if (akis_acik != 0U)
    {
        if (parti_adet == 0U)
        {
            parti_basi = xTaskGetTickCount();
        }
        parti[parti_adet] = *k;
        parti_adet++;
        if (parti_adet >= LOG_CERCEVE_KAYIT)
        {
            parti_gonder();
        }
    }
}

/* BLACKBOX_DUMP: turda en fazla LOG_DOKUM_TUR_CERCEVE cerceve. Havuz
 * doluysa ayni parca sonraki turda tekrar denenir (dokum kayipsiz). */
static void dokum_adimi(void)
{
    uint32_t n;

    if ((dokum_halka == BB_HALKA) && (dokum_istendi != 0U))
    {
        dokum_istendi = 0U;
        dokum_halka = bb_bul(&g_kk, BB_KORUNAN);
        if (dokum_halka == BB_HALKA)
        {
            dokum_halka = bb_bul(&g_kk, BB_AKTIF);
        }
        dokum_ind = 0U;
        dokum_adet = (dokum_halka < BB_HALKA) ? g_kk.halka[dokum_halka].adet : 0U;
        if (dokum_adet == 0U)
        {
            dokum_halka = BB_HALKA;     /* gonderilecek kayit yok */
        }
    }

    for (n = 0U; (n < LOG_DOKUM_TUR_CERCEVE) && (dokum_halka < BB_HALKA); n++)
    {
        uint32_t adet = 0U;
        uint8_t bayrak = LOG_BAYRAK_REPLAY;

        while ((adet < LOG_CERCEVE_KAYIT) && ((dokum_ind + adet) < dokum_adet))
        {
            const log_rec_t *const k = bb_kayit(&g_kk, dokum_halka, dokum_ind + adet);

            if (k != NULL)
            {
                dokum_tampon[adet] = *k;
            }
            adet++;
        }
        if ((dokum_ind + adet) >= dokum_adet)
        {
            bayrak |= LOG_BAYRAK_SON;
        }
        if (cerceve_gonder(bayrak, dokum_tampon, adet) == 0U)
        {
            break;
        }
        dokum_ind += adet;
        if (dokum_ind >= dokum_adet)
        {
            uint8_t a[LOG_ARG_BOYU];

            (void)memset(a, 0, sizeof(a));
            log_arg16(a, 0U, (uint16_t)dokum_adet);
            if (g_kk.halka[dokum_halka].durum == BB_KORUNAN)
            {
                bb_korunani_birak(&g_kk);
            }
            dokum_halka = BB_HALKA;
            g_logger.dokum++;
            log_olay(LOG_SRC_LOGGER, HNG_LOG_INFO, EVT_BLACKBOX_DUMP, a, 2U);
        }
    }
}

static void logger_gorevi(void *parametre)
{
    TickType_t son = xTaskGetTickCount();
    uint32_t olcum = 0U;

    (void)parametre;

    for (;;)
    {
        uint32_t n;
        log_rec_t k;

        WCET_IS_BITIR(WCET_SLOT_LOGGER);
        vTaskDelayUntil(&son, pdMS_TO_TICKS(LOG_TUR_MS));
        WCET_IS_BASLA(WCET_SLOT_LOGGER);
        wdg_checkin(WDG_LOGGER);

        for (n = 0U; (n < LOG_TUR_KAYIT) && (xQueueReceive(log_kuyrugu, &k, 0U) == pdPASS); n++)
        {
            kayit_isle(&k);
        }
        if ((parti_adet > 0U) &&
            (((xTaskGetTickCount() - parti_basi) >= pdMS_TO_TICKS(LOG_PARTI_YASI_MS)) || (akis_acik == 0U)))
        {
            if (akis_acik != 0U)
            {
                parti_gonder();
            }
            else
            {
                parti_adet = 0U;    /* akis kapandi: kayitlar kara kutuda */
            }
        }
        dokum_adimi();

        olcum++;
        if (olcum >= 10U)
        {
            olcum = 0U;
            g_logger.en_az_yigin = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
        }
    }
}

void logger_init(uint32_t acilis_sayisi)
{
    TaskHandle_t h;

    log_kuyrugu = xQueueCreateStatic(LOG_KUYRUK_DERINLIGI, sizeof(log_rec_t),
                                     log_kuyrugu_alani, &log_kuyrugu_tcb);
    configASSERT(log_kuyrugu != NULL);
    vQueueAddToRegistry(log_kuyrugu, "LogQueue");

    g_logger.korunan = bb_acilis(&g_kk, acilis_sayisi);

    h = xTaskCreateStatic(logger_gorevi, "Logger", YIGIN_LOGGER, NULL, ONCELIK_LOGGER,
                          logger_yigini, &logger_tcb);
    configASSERT(h != NULL);
    wcet_kaydet(h, WCET_SLOT_LOGGER);
}

uint32_t logger_korunan(void)
{
    uint32_t const h = bb_bul(&g_kk, BB_KORUNAN);

    return (h < BB_HALKA) ? g_kk.halka[h].adet : 0U;
}
