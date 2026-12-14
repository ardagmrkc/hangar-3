/*
 * enjeksiyon.c - FAULT_INJECT (bkz. enjeksiyon.h)
 *
 * Yalnizca HNG_FAULT_INJECT = 1 derlemesinde (IAR Debug yapilandirmasi)
 * gercek kod derlenir; aksi halde bos fonksiyonlar kalir ve regmap komutu
 * zaten reddeder. Hatalar bilerek uretilir: kod ozellikle "yanlis"tir.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "gorev_tablosu.h"
#include "enjeksiyon.h"
#include "log_kayit.h"
#include "kilit.h"
#include "hangar_types.h"

#include <string.h>

#if defined(HNG_FAULT_INJECT) && (HNG_FAULT_INJECT != 0)

#include "stm32h7xx.h"

/* Tasma denemesi: ozyineleme dibe YIGIN_DUR kala durur; [taban, sp - YIGIN_PAYI)
 * ezilir. Pay, gorev degisiminde yigina yazilan baglami (FPU ile ~200 B)
 * dizinin icinde tutar. */
#define YIGIN_DUR           512U
#define YIGIN_PAYI          256U
#define LOG_SELI_ADET       600U
#define DEADLOCK_ARA_MS     20U
/* Takilma ani isareti (F5 kabulu, reset <= 500 ms): PE13 (D3) 1 olur. Lojik
 * analizorde PE13'un yukselen kenari ile NRST'nin dusen kenari arasi olculur.
 * Pin safety.c'de cikis yapilir (E-STOP gecikme olcumuyle ortak; olcum
 * sirasinda butona basilmamali). */
#define ISARET_PIN          13U

static volatile uint8_t bekleyen[2];    /* hedef basina ENJ_* */

static StackType_t   mesgul_yigini[YIGIN_MESGUL];
static StaticTask_t  mesgul_tcb;
static TaskHandle_t  mesgul_h;
static volatile uint32_t mesgul_sayac;

/* Oncelik 10'da CPU yiyen gorev. Askida olusturulur. */
static void mesgul_gorevi(void *parametre)
{
    (void)parametre;
    for (;;)
    {
        mesgul_sayac++;         /* bilerek: hic bloklanmaz */
    }
}

/* Gercek ozyineleme: her cerceve yiginin bir parcasini kullanir; dibe
 * YIGIN_DUR kala durur; altta kalan kullanilmamis alan ve FreeRTOS'un
 * tasma deseni ezilir. Dizi disina yazilmaz. Ardindan gorev degisimi:
 * configCHECK_FOR_STACK_OVERFLOW = 2 deseni bozuk gorur ->
 * vApplicationStackOverflowHook -> STACK_OVF. */
static uint32_t yigin_ye(const uint8_t *taban, uint32_t derinlik)
{
    volatile uint8_t yer[64];
    uint32_t const sp = __get_PSP();
    uint32_t toplam = derinlik;

    (void)memset((void *)yer, (int)derinlik, sizeof(yer));
    if (sp > ((uint32_t)(uintptr_t)taban + YIGIN_DUR))
    {
        toplam = yigin_ye(taban, derinlik + 1U) + yer[derinlik % sizeof(yer)];
    }
    else
    {
        (void)memset((void *)taban, 0, (sp - (uint32_t)(uintptr_t)taban) - YIGIN_PAYI);
        taskYIELD();
    }
    return toplam;
}

static void takilma_isareti(void)
{
    GPIOE->BSRR = (1UL << ISARET_PIN);
}

static void log_seli(void)
{
    uint8_t a[LOG_ARG_BOYU];
    uint32_t i;

    (void)memset(a, 0, sizeof(a));
    for (i = 0U; i < LOG_SELI_ADET; i++)
    {
        log_arg32(a, 0U, i);
        log_olay(LOG_SRC_DISPATCHER, HNG_LOG_ERROR, EVT_QUEUE_FULL, a, 4U);
    }
}

void enjeksiyon_kur(uint8_t tur)
{
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    a[0] = tur;
    log_olay(LOG_SRC_SISTEM, HNG_LOG_WARN, EVT_FAULT_INJECT, a, 1U);

    if (tur == ENJ_MESGUL_DONGU)
    {
        takilma_isareti();
        vTaskResume(mesgul_h);
    }
    else if (tur == ENJ_HANG_ROBOT)
    {
        bekleyen[ENJ_HEDEF_ROBOT0] = tur;
    }
    else if (tur == ENJ_DEADLOCK)
    {
        bekleyen[ENJ_HEDEF_ROBOT0] = tur;
        bekleyen[ENJ_HEDEF_DISPATCHER] = tur;
    }
    else if ((tur > ENJ_YOK) && (tur < ENJ_SAYISI))
    {
        bekleyen[ENJ_HEDEF_DISPATCHER] = tur;
    }
    else
    {
        /* gecersiz */
    }
}

void enjeksiyon_denetle(uint8_t hedef, const void *yigin_tabani)
{
    uint8_t const tur = (hedef < 2U) ? bekleyen[hedef] : ENJ_YOK;

    if (tur == ENJ_YOK)
    {
        return;
    }
    bekleyen[hedef] = ENJ_YOK;

    switch (tur)
    {
    case ENJ_NULL_YAZ:
    {
        /* MPU bolge 1: ITCM'in ilk 1 KB'i erisime kapali -> MemManage DACCVIOL */
        volatile uint32_t *const p = (volatile uint32_t *)0U;

        *p = 0xDEADBEEFUL;
        break;
    }
    case ENJ_SIFIRA_BOL:
    {
        /* CCR.DIV_0_TRP -> UsageFault DIVBYZERO */
        volatile uint32_t pay = 1U;
        volatile uint32_t payda = 0U;
        volatile uint32_t sonuc;

        sonuc = pay / payda;
        (void)sonuc;
        break;
    }
    case ENJ_NULL_FONK:
    {
        /* Thumb biti 0 olan adrese dallanma -> UsageFault INVSTATE (PC 0,
         * LR cagiran satirda). */
        void (*volatile f)(void) = NULL;

        f();
        break;
    }
    case ENJ_YIGIN:
        (void)yigin_ye((const uint8_t *)yigin_tabani, 0U);
        break;
    case ENJ_ASSERT:
        configASSERT(tur != ENJ_ASSERT);    /* bilerek: dosya ve satir kayitta */
        break;
    case ENJ_HANG_ROBOT:
        takilma_isareti();
        vTaskSuspend(NULL);                 /* Robot10 sonsuza bekler */
        break;
    case ENJ_SONSUZ_DONGU:
        takilma_isareti();
        for (;;)
        {
            __NOP();                        /* Dispatcher doner, check-in yok */
        }
    case ENJ_TERS_KILIT:
        /* Envanter (3) tutulurken JobTable (1): kilit_al sira denetimi assert eder. */
        (void)kilit_al(KILIT_ENVANTER);
        (void)kilit_al(KILIT_IS_TABLOSU);
        kilit_birak(KILIT_IS_TABLOSU);
        kilit_birak(KILIT_ENVANTER);
        break;
    case ENJ_DEADLOCK:
        /* Dispatcher: Rezervasyon -> Envanter, Robot10: Envanter -> Rezervasyon.
         * Sira denetimi atlanir; ikisi de sonsuza bekler. */
        if (hedef == ENJ_HEDEF_DISPATCHER)
        {
            takilma_isareti();
            kilit_ham_al(KILIT_REZERVASYON);
            vTaskDelay(pdMS_TO_TICKS(DEADLOCK_ARA_MS));
            kilit_ham_al(KILIT_ENVANTER);
        }
        else
        {
            kilit_ham_al(KILIT_ENVANTER);
            vTaskDelay(pdMS_TO_TICKS(DEADLOCK_ARA_MS));
            kilit_ham_al(KILIT_REZERVASYON);
        }
        break;
    case ENJ_LOG_SELI:
        log_seli();
        break;
    default:
        break;
    }
}

void enjeksiyon_init(void)
{
    mesgul_h = xTaskCreateStatic(mesgul_gorevi, "Mesgul10", YIGIN_MESGUL, NULL, ONCELIK_MESGUL,
                                 mesgul_yigini, &mesgul_tcb);
    configASSERT(mesgul_h != NULL);
    vTaskSuspend(mesgul_h);
}

#else   /* HNG_FAULT_INJECT */

void enjeksiyon_kur(uint8_t tur)
{
    (void)tur;
}

void enjeksiyon_denetle(uint8_t hedef, const void *yigin_tabani)
{
    (void)hedef;
    (void)yigin_tabani;
}

void enjeksiyon_init(void)
{
}

#endif  /* HNG_FAULT_INJECT */
