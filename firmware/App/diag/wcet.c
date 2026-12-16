/*
 * wcet.c - F8 olcume dayali WCET, kart tarafi (bkz. wcet.h)
 */
#include "wcet.h"
#include "bfs_olcum.h"
#include "planlayici.h"

#include "stm32h7xx.h"
#include "timers.h"
#include "hangar_types.h"
#include "log_kayit.h"

#include <string.h>

#define DWT_KILIT_ANAHTARI  0xC5ACCE55U
#define DOYAN16             0xFFFFU

static TaskHandle_t gorevler[WCET_SLOT_SAYISI];
static uint16_t     en_az_yigin[WCET_SLOT_SAYISI];
static TickType_t   sifirlama_tik;
static uint16_t     sifirlama_sayaci;
static uint16_t     cpu_max;

static uint32_t simdi(void)
{
    return DWT->CYCCNT;
}

/* Iz numarasi: slot + 1 (0 = olculmeyen gorev). */
static uint8_t slot_no(uint32_t no)
{
    return ((no != 0U) && (no <= WCET_SLOT_SAYISI)) ? (uint8_t)(no - 1U) : (uint8_t)WCET_SLOT_SAYISI;
}

void wcet_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = DWT_KILIT_ANAHTARI;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    wcet_c_baslat(SystemCoreClock / 1000000U);
    (void)memset(gorevler, 0, sizeof(gorevler));
    (void)memset(en_az_yigin, 0xFF, sizeof(en_az_yigin));
    sifirlama_tik = 0U;
    sifirlama_sayaci = 0U;
    cpu_max = 0U;
}

void wcet_kaydet(TaskHandle_t h, uint8_t slot)
{
    if ((h != NULL) && (slot < WCET_SLOT_SAYISI))
    {
        taskENTER_CRITICAL();
        gorevler[slot] = h;
        wcet_c_kaydet(slot);
        vTaskSetTaskNumber(h, (UBaseType_t)slot + 1U);
        taskEXIT_CRITICAL();
    }
}

/* ---- FreeRTOS iz makrolari (FreeRTOSConfig.h); kesmeler maskeli ---------- */

void wcet_iz_iceri(uint32_t no)
{
    wcet_c_iceri(slot_no(no), simdi());
}

void wcet_iz_disari(uint32_t no, uint32_t bloke)
{
    wcet_c_disari(slot_no(no), simdi(), bloke);
}

void wcet_iz_hazir(uint32_t no)
{
    wcet_c_hazir(slot_no(no), simdi());
}

/* ---- Is sinirlari --------------------------------------------------------- */

void wcet_is_basla(uint8_t slot)
{
    taskENTER_CRITICAL();
    wcet_c_basla(slot, simdi());
    taskEXIT_CRITICAL();
#if defined(HNG_WCET_SOGUK)
    /* Bosaltma C'ye sayilir: disarida kalsaydi hicbir gorevin C'sinde
     * gorunmeyen bir yuk olur, alt oncelikli gorevlerin R'si RTA'yi asardi. */
    SCB_InvalidateICache();
    SCB_CleanInvalidateDCache();
#endif
}

static uint32_t ikinin_kuvveti(uint16_t n)
{
    return ((n != 0U) && ((n & (n - 1U)) == 0U)) ? 1U : 0U;
}

void wcet_is_bitir(uint8_t slot)
{
    wcet_is_t is = { 0U, 0U };
    uint32_t olay;
    uint16_t asim = 0U;
    uint16_t kacirma = 0U;

    taskENTER_CRITICAL();
    olay = wcet_c_bitir(slot, simdi(), &is);
    if (olay != 0U)
    {
        wcet_slot_t const *const s = wcet_c_slot(slot);

        asim = s->asim;
        kacirma = s->kacirma;
    }
    taskEXIT_CRITICAL();

    /* BUDGET_OVERRUN: slot u8, sinif u8, olay u8 (WCET_OLAY_*), rsv u8,
     * C us u32, R us u32. Gorev oldurulmez (dokuman). */
    if ((((olay & WCET_OLAY_ASIM) != 0U) && (ikinin_kuvveti(asim) != 0U)) ||
        (((olay & WCET_OLAY_KACIRMA) != 0U) && (ikinin_kuvveti(kacirma) != 0U)))
    {
        uint8_t a[12];

        a[0] = slot;
        a[1] = wcet_slot_sinifi(slot);
        a[2] = (uint8_t)olay;
        a[3] = 0U;
        log_arg32(a, 4U, is.c_us);
        log_arg32(a, 8U, is.r_us);
        log_olay(LOG_SRC_MONITOR, HNG_LOG_WARN, EVT_BUDGET_OVERRUN, a, sizeof(a));
    }
}

/* ---- Yol planlama olcumu (bfs_olcum.h) ------------------------------------ */

static uint8_t calisan_slot(void)
{
    return slot_no((uint32_t)uxTaskGetTaskNumber(xTaskGetCurrentTaskHandle()));
}

void wcet_anlik(wcet_anlik_t *a)
{
    taskENTER_CRITICAL();
    {
        uint8_t const slot = calisan_slot();

        a->t = simdi();
        a->c = wcet_c_is_c(slot, a->t);
        wcet_c_is_sayac(slot, &a->kesinti, &a->bloke);
    }
    taskEXIT_CRITICAL();
}

uint32_t bfs_olcum_basla(void)
{
    uint32_t c;

    taskENTER_CRITICAL();
    c = wcet_c_is_c(calisan_slot(), simdi());
    taskEXIT_CRITICAL();
    return c;
}

void bfs_olcum_bitir(uint32_t baslangic)
{
    taskENTER_CRITICAL();
    {
        uint32_t const c = wcet_c_is_c(calisan_slot(), simdi());

        /* Olculmeyen gorevde (slot yok) ikisi de 0: kayit yok. */
        if (c > baslangic)
        {
            wcet_c_bfs(c - baslangic);
        }
    }
    taskEXIT_CRITICAL();
}

void bfs_olcum_is(uint32_t n)
{
    taskENTER_CRITICAL();
    wcet_c_is_bfs(n);
    taskEXIT_CRITICAL();
}

uint32_t bfs_olcum_an(void)
{
    return simdi();
}

uint32_t bfs_olcum_us(uint32_t fark)
{
    uint32_t const mhz = SystemCoreClock / 1000000U;

    return (mhz != 0U) ? (fark / mhz) : 0U;
}

/* ---- Ozet ------------------------------------------------------------------- */

void wcet_sifirla(void)
{
    uint32_t i;

    taskENTER_CRITICAL();
    wcet_c_sifirla();
    planlayici_ozet_sifirla();
    for (i = 0U; i < WCET_SLOT_SAYISI; i++)
    {
        en_az_yigin[i] = DOYAN16;
    }
    cpu_max = 0U;
    sifirlama_tik = xTaskGetTickCount();
    if (sifirlama_sayaci < DOYAN16)
    {
        sifirlama_sayaci++;
    }
    taskEXIT_CRITICAL();
}

void wcet_ozet_al(wcet_ozet_t *o)
{
    uint8_t i;

    if (o == NULL)
    {
        return;
    }
    taskENTER_CRITICAL();
    wcet_c_ozet(o);
    planlayici_ozet(&o->plan);
    for (i = 0U; i < WCET_SINIF_SAYISI; i++)
    {
        o->sinif[i].en_az_yigin = DOYAN16;
    }
    for (i = 0U; i < WCET_SLOT_SAYISI; i++)
    {
        wcet_sinif_ozet_t *const z = &o->sinif[wcet_slot_sinifi(i)];

        if ((gorevler[i] != NULL) && (en_az_yigin[i] < z->en_az_yigin))
        {
            z->en_az_yigin = en_az_yigin[i];
        }
    }
    o->sure_s = (uint32_t)pdTICKS_TO_MS(xTaskGetTickCount() - sifirlama_tik) / 1000U;
    o->cpu_max_binde = cpu_max;
    o->sifirlama = sifirlama_sayaci;
#if defined(HNG_WCET_SOGUK)
    o->soguk = 1U;
#else
    o->soguk = 0U;
#endif
    taskEXIT_CRITICAL();
}

/* Monitor gorevinden (1 s). Yigin taramasi kritik bolum disinda. */
/* Her cagrida YIGIN_TUR_BASINA gorev taranir (27 gorev 7 turda): yigin
 * taramasi bos alanla orantili surdugu icin hepsi birden Monitor'un 300 us
 * butcesini asiyordu. HWM gorevin omru boyunca en kotusudur, donusumlu
 * okumak sonucu degistirmez. */
#define YIGIN_TUR_BASINA    4U

void wcet_yigin_olc(void)
{
    static uint32_t sira = 0U;
    uint32_t n;

    for (n = 0U; n < YIGIN_TUR_BASINA; n++)
    {
        uint32_t const i = sira;
        TaskHandle_t const h = gorevler[i];

        sira = (sira + 1U) % WCET_SLOT_SAYISI;

        if (h != NULL)
        {
            UBaseType_t const bos = uxTaskGetStackHighWaterMark(h);
            uint16_t const b = (bos > DOYAN16) ? (uint16_t)DOYAN16 : (uint16_t)bos;

            if (b < en_az_yigin[i])
            {
                en_az_yigin[i] = b;
            }
        }
    }
}

void wcet_kutuphane_kaydet(void)
{
    if (gorevler[WCET_TMRSVC] == NULL)
    {
        wcet_kaydet(xTimerGetTimerDaemonTaskHandle(), WCET_TMRSVC);
    }
}

void wcet_cpu_bildir(uint16_t binde)
{
    if (binde > cpu_max)
    {
        cpu_max = binde;
    }
}
