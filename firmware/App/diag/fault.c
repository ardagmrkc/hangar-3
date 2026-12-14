/*
 * fault.c - Fault yakalama, assert, yigin tasmasi ve acilis karari (bkz. fault.h)
 *
 * Kayit DTCM'deki .noinit_dtcm bolumundedir (linker: do not initialize,
 * DTCM'in sonu). DTCM onbelleksizdir: NVIC_SystemReset oncesi DSB yeterli.
 *
 * Fault yolunda kutuphane cagrisi ve FreeRTOS API'si en aza indirildi:
 * yalnizca gorev adini ve tick'i okuyan iki fonksiyon (assert icermez).
 *
 * Kayit once normal RAM'deki taslakta hazirlanir, muhurlenir ve kalici
 * kayda yalnizca 32 bit yazmalarla kopyalanir. Kartta gorulen: gorev adinin
 * bayt bayt yazilan karakterlerinden bazilari NVIC_SystemReset'ten sonra
 * DTCM'de yoktu (DSB'ye ragmen), 32 bit yazilan alanlarin hepsi duruyordu;
 * CRC tutmadigi icin kayit gecersiz sayiliyordu. DTCM ECC'lidir: tam kelime
 * olmayan yazma oku-degistir-yaz ile tamponlanir ve resette kaybolabilir.
 */
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"
#include "fault.h"
#include "reset_nedeni.h"
#include "wdg.h"
#include "hangar_types.h"

#include <stddef.h>
#include <string.h>

__no_init static fault_record_t g_fault @ ".noinit_dtcm";
__no_init static acilis_kaydi_t g_acilis @ ".noinit_dtcm";

/* Kaydin hazirlandigi taslak (normal .bss; resetten sag cikmasi gerekmez). */
static fault_record_t taslak;

_Static_assert((sizeof(fault_record_t) % sizeof(uint32_t)) == 0U,
               "fault kaydi 32 bit kelimelerle kopyalanir");

/* Acilista alinan kaydin kopyasi (normal .bss). */
static fault_record_t son_kayit;
static uint32_t son_kayit_var;

/* Istisna cercevesi okunabilir RAM'de mi? Yigin tasmasinda (STKERR) cerceve
 * yazilamamis olabilir; oradan okumak ikinci bir fault'a (kilitlenme) yol
 * acar. */
static uint32_t cerceve_okunur(const uint32_t *sp, uint32_t cfsr)
{
    uint32_t const a = (uint32_t)(uintptr_t)sp;
    uint32_t const yigin_hatasi = SCB_CFSR_MSTKERR_Msk | SCB_CFSR_STKERR_Msk;
    uint32_t ok = 0U;

    if (((cfsr & yigin_hatasi) == 0U) && ((a & 3U) == 0U))
    {
        if (((a >= 0x20000000UL) && (a <= (0x20020000UL - 32U))) ||     /* DTCM  */
            ((a >= 0x24000000UL) && (a <= (0x24080000UL - 32U))) ||     /* AXI   */
            ((a >= 0x30000000UL) && (a <= (0x30048000UL - 32U))))       /* SRAM1-3 */
        {
            ok = 1U;
        }
    }
    return ok;
}

/* Calisan baglamin adi: kesme icindeyse "ISR", zamanlayici baslamadiysa
 * "main", aksi halde FreeRTOS gorev adi. thread_modu: istisna aninda thread
 * modunda miydik (fault isleyicisinde EXC_RETURN bit 3). */
static void baglam_adi_yaz(fault_record_t *f, uint32_t thread_modu, uint32_t psp_mi)
{
    const char *ad = "ISR";

    if (thread_modu != 0U)
    {
        if (psp_mi == 0U)
        {
            ad = "main";            /* zamanlayicidan once MSP ile thread */
        }
        else
        {
            TaskHandle_t const t = xTaskGetCurrentTaskHandle();

            ad = (t != NULL) ? pcTaskGetName(t) : "?";
        }
    }
    fault_gorev_adi_yaz(f, ad);
}

static void ortak_alanlar(fault_record_t *f, uint32_t tip)
{
    (void)memset(f, 0, sizeof(*f));
    f->type = tip;
    f->cfsr = SCB->CFSR;
    f->hfsr = SCB->HFSR;
    f->mmfar = SCB->MMFAR;
    f->bfar = SCB->BFAR;
    f->tick = (uint32_t)xTaskGetTickCount();
    f->boot_fail_count = g_acilis.ardisik;
}

/* Muhurlu taslagi kalici kayda yalnizca 32 bit yazmalarla kopyalar, sonra
 * geri okur: her kelime ECC'siyle birlikte RAM'e yazilmis olur. */
static void kalici_kayda_yaz(const fault_record_t *f)
{
    volatile uint32_t *const hedef = (volatile uint32_t *)(uintptr_t)&g_fault;
    const uint32_t *const kaynak = (const uint32_t *)(const void *)f;
    uint32_t i;
    uint32_t toplam = 0U;

    for (i = 0U; i < (sizeof(fault_record_t) / sizeof(uint32_t)); i++)
    {
        hedef[i] = kaynak[i];
    }
    __DSB();
    for (i = 0U; i < (sizeof(fault_record_t) / sizeof(uint32_t)); i++)
    {
        toplam += hedef[i];
    }
    (void)toplam;
    __DSB();
}

static void muhurle_ve_resetle(fault_record_t *f)
{
    fault_muhurle(f);
    kalici_kayda_yaz(f);
    NVIC_SystemReset();     /* __NO_RETURN */
}

void fault_capture(const uint32_t *sp, uint32_t exc_return, uint32_t tip)
{
    fault_record_t *const f = &taslak;

    __disable_irq();
    ortak_alanlar(f, tip);
    f->exc_return = exc_return;
    if (cerceve_okunur(sp, f->cfsr) != 0U)
    {
        f->r0 = sp[0];
        f->r1 = sp[1];
        f->r2 = sp[2];
        f->r3 = sp[3];
        f->r12 = sp[4];
        f->lr = sp[5];
        f->pc = sp[6];
        f->xpsr = sp[7];
    }
    baglam_adi_yaz(f, (exc_return >> 3) & 1U, (exc_return >> 2) & 1U);
    muhurle_ve_resetle(f);
}

/* fault_isleyiciler.s: fault_assert(file, line) -> r2 = donus adresi. */
void fault_assert_kaydet(const char *file, int line, uint32_t donus);

void fault_assert_kaydet(const char *file, int line, uint32_t donus)
{
    fault_record_t *const f = &taslak;
    uint32_t const ipsr = __get_IPSR();

    __disable_irq();
    ortak_alanlar(f, FAULT_ASSERT);
    f->file = file;
    f->line = (uint32_t)line;
    f->pc = donus & ~1UL;
    f->lr = donus;
    f->xpsr = __get_xPSR();
    baglam_adi_yaz(f, (ipsr == 0U) ? 1U : 0U,
                   (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) ? 1U : 0U);
    muhurle_ve_resetle(f);
}

void fault_yigin_tasmasi(const char *gorev_adi)
{
    fault_record_t *const f = &taslak;

    __disable_irq();
    ortak_alanlar(f, FAULT_STACK_OVF);
    fault_gorev_adi_yaz(f, gorev_adi);
    muhurle_ve_resetle(f);
}

void fault_iwdg_kaydet(uint32_t wdg_maske, const char *ad)
{
    fault_record_t *const f = &taslak;
    uint32_t const primask = __get_PRIMASK();

    __disable_irq();
    if (fault_gecerli(&g_fault) == 0U)
    {
        ortak_alanlar(f, FAULT_IWDG);
        f->wdg_maske = wdg_maske;
        fault_gorev_adi_yaz(f, (ad != NULL) ? ad : wdg_ilk_ad(wdg_maske));
        fault_muhurle(f);
        kalici_kayda_yaz(f);
    }
    __set_PRIMASK(primask);
}

void fault_iwdg_maske_ekle(uint32_t ek_maske)
{
    fault_record_t *const f = &taslak;
    uint32_t const primask = __get_PRIMASK();

    __disable_irq();
    if ((fault_gecerli(&g_fault) != 0U) && (g_fault.type == FAULT_IWDG) &&
        ((g_fault.wdg_maske | ek_maske) != g_fault.wdg_maske))
    {
        *f = g_fault;
        f->wdg_maske |= ek_maske;
        fault_muhurle(f);
        kalici_kayda_yaz(f);
    }
    __set_PRIMASK(primask);
}

void fault_iwdg_iptal(void)
{
    uint32_t const primask = __get_PRIMASK();

    __disable_irq();
    if ((fault_gecerli(&g_fault) != 0U) && (g_fault.type == FAULT_IWDG))
    {
        g_fault.magic = 0U;
    }
    __set_PRIMASK(primask);
}

void fault_acilis(uint32_t rsr, acilis_bilgisi_t *b)
{
    uint16_t neden = reset_nedeni_coz(rsr);
    uint32_t tip = FAULT_YOK;

    /* Kayit yalnizca yazilim ve IWDG resetinden sonra anlamlidir: guc
     * acilisinda RAM rastgeledir, RESET dugmesi kullanicinin kararidir. */
    if ((fault_gecerli(&g_fault) != 0U) &&
        ((neden == HNG_RESET_SW) || (neden == HNG_RESET_IWDG)))
    {
        tip = g_fault.type;
        if ((tip == FAULT_IWDG) && (neden != HNG_RESET_IWDG))
        {
            tip = FAULT_YOK;    /* kayit yazildi ama IWDG gelmeden resetlendi (debugger) */
        }
    }
    if ((neden == HNG_RESET_IWDG) && (tip == FAULT_YOK))
    {
        /* IWDG reseti ama kayit yok (orn. HNG_IWDG_ENABLE disinda bir yol). */
        (void)memset(&g_fault, 0, sizeof(g_fault));
        g_fault.type = FAULT_IWDG;
        fault_gorev_adi_yaz(&g_fault, "?");
        tip = FAULT_IWDG;
    }

    neden = reset_nedeni_kesinlestir(neden, tip);
    b->guvenli_mod = (uint8_t)acilis_karar(&g_acilis, neden);
    b->reset_nedeni = neden;
    b->ardisik = g_acilis.ardisik;
    b->acilis_sayisi = g_acilis.acilis_sayisi;
    b->fault_tipi = tip;
    b->fault_vardi = (tip != FAULT_YOK) ? 1U : 0U;

    if (tip != FAULT_YOK)
    {
        son_kayit = g_fault;
        son_kayit.boot_fail_count = g_acilis.ardisik;
        son_kayit_var = 1U;
    }
    g_fault.magic = 0U;     /* ayni kayit bir sonraki resette tekrar sayilmasin */
}

const fault_record_t *fault_son_kayit(void)
{
    return (son_kayit_var != 0U) ? &son_kayit : NULL;
}

void fault_acilis_basarili(void)
{
    acilis_basarili(&g_acilis);
}
