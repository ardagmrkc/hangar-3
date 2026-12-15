/*
 * safety.c - Safety gorevi (bkz. safety.h)
 *
 * HNG-R-01: sonsuz bekleme yok (queue set 50 ms; otobuse yazma beklemez).
 * HNG-R-02: kuyruk, semafor, queue set, zamanlayici ve gorev statik.
 * Butun durum (E-STOP, modlar, caps_override) modlar.c'deki saf
 * safety_isle ile degisir; bu dosya yan etkileri uygular.
 */
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"
#include "gorev_tablosu.h"
#include "safety.h"
#include "sys_olaylar.h"
#include "bus_router.h"
#include "bus.h"
#include "regmap.h"
#include "log_kayit.h"
#include "wdg.h"
#include "wcet.h"

#include <string.h>

#define BTN_PIN             13U     /* PC13: B1 (kartta asagi cekili, basinca 1) */
#define OLCUM_ISR_PIN       13U     /* PE13: D3 */
#define OLCUM_MOTION_PIN    14U     /* PE14: D4 */
#define EXTICR_PORT_C       2U

volatile uint8_t g_motion_enable = 1U;

static StackType_t   safety_yigini[YIGIN_SAFETY];
static StaticTask_t  safety_tcb;

static StaticQueue_t safety_kuyrugu_tcb;
static uint8_t       safety_kuyrugu_alani[SAFETY_KUYRUK_DERINLIGI * sizeof(safety_msg_t)];
static QueueHandle_t safety_kuyrugu;

static StaticSemaphore_t btn_sem_tcb;
static SemaphoreHandle_t g_btn_sem;

#define KUME_BOYU   (1U + SAFETY_KUYRUK_DERINLIGI)
static StaticQueue_t      kume_tcb;
static uint8_t            kume_alani[KUME_BOYU * sizeof(QueueSetMemberHandle_t)];
static QueueSetHandle_t   kume;

static StaticTimer_t btn_rearm_tcb;
static TimerHandle_t g_btn_rearm;

/* Safety'nin durumu: tek yazar Safety; Modbus ve robotlar kopyasini okur. */
static safety_durum_t durum;
static uint8_t  guvenli;
static uint8_t  son_sonuc;
static uint32_t komut_sayisi;
static uint32_t kuyruk_dolu;
static uint16_t bus_sira;

/* ---- Olcum pinleri ------------------------------------------------------ */

static void pin_cevir(uint32_t pin)
{
    if ((GPIOE->ODR & (1UL << pin)) != 0U)
    {
        GPIOE->BSRR = (1UL << (pin + 16U));
    }
    else
    {
        GPIOE->BSRR = (1UL << pin);
    }
}

static void donanim_kur(void)
{
    RCC->AHB4ENR |= RCC_AHB4ENR_GPIOCEN | RCC_AHB4ENR_GPIOEEN;
    RCC->APB4ENR |= RCC_APB4ENR_SYSCFGEN;
    (void)RCC->APB4ENR;

    /* PE13, PE14: cikis, push-pull, hizli */
    GPIOE->MODER = (GPIOE->MODER & ~((3UL << (OLCUM_ISR_PIN * 2U)) | (3UL << (OLCUM_MOTION_PIN * 2U)))) |
                   (1UL << (OLCUM_ISR_PIN * 2U)) | (1UL << (OLCUM_MOTION_PIN * 2U));
    GPIOE->OSPEEDR |= (3UL << (OLCUM_ISR_PIN * 2U)) | (3UL << (OLCUM_MOTION_PIN * 2U));
    GPIOE->BSRR = (1UL << (OLCUM_ISR_PIN + 16U)) | (1UL << (OLCUM_MOTION_PIN + 16U));

    /* PC13: giris (kartta harici asagi cekme direnci var) */
    GPIOC->MODER &= ~(3UL << (BTN_PIN * 2U));
    GPIOC->PUPDR &= ~(3UL << (BTN_PIN * 2U));

    /* EXTI13 <- PC13, yukselen kenar */
    SYSCFG->EXTICR[3] = (SYSCFG->EXTICR[3] & ~SYSCFG_EXTICR4_EXTI13_Msk) |
                        (EXTICR_PORT_C << SYSCFG_EXTICR4_EXTI13_Pos);
    EXTI->RTSR1 |= EXTI_RTSR1_TR13;
    EXTI->FTSR1 &= ~EXTI_FTSR1_TR13;
    EXTI_D1->PR1 = EXTI_PR1_PR13;
    EXTI_D1->IMR1 |= EXTI_IMR1_IM13;

    NVIC_SetPriority(EXTI15_10_IRQn, SAFETY_EXTI_ONCELIK);
    NVIC_ClearPendingIRQ(EXTI15_10_IRQn);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* ---- Kesme --------------------------------------------------------------- */

void EXTI15_10_IRQHandler(void);

void EXTI15_10_IRQHandler(void)
{
    if ((EXTI_D1->PR1 & EXTI_PR1_PR13) != 0U)
    {
        BaseType_t uyandir = pdFALSE;

        pin_cevir(OLCUM_ISR_PIN);
        EXTI_D1->PR1 = EXTI_PR1_PR13;
        NVIC_DisableIRQ(EXTI15_10_IRQn);        /* 50 ms sekme bastirma */
        (void)xSemaphoreGiveFromISR(g_btn_sem, &uyandir);
        portYIELD_FROM_ISR(uyandir);
    }
}

/* Tmr Svc baglaminda: buton kesmesini geri acar. */
static void btn_rearm_cb(TimerHandle_t t)
{
    (void)t;
    EXTI_D1->PR1 = EXTI_PR1_PR13;
    NVIC_ClearPendingIRQ(EXTI15_10_IRQn);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* ---- Yan etkiler --------------------------------------------------------- */

static void log_yaz(uint8_t level, uint16_t event, const uint8_t *a, uint32_t boy)
{
    log_olay(LOG_SRC_SAFETY, level, event, a, boy);
}

/* Dokumandaki sira: once hareket kesilir (tek bayt), sonra yayin. */
static void estop_engage(uint8_t kaynak)
{
    safety_msg_t const m = { SAFETY_ESTOP, kaynak, 0U };
    bus_mesaj_t b;
    uint8_t a[LOG_ARG_BOYU];

    g_motion_enable = 0U;
    pin_cevir(OLCUM_MOTION_PIN);
    sys_olay_kur(SYS_OLAY_ESTOP);

    if (safety_isle(&durum, &m) == SAFETY_TAMAM)
    {
        bus_estop_hazirla(&b, bus_sira);
        bus_sira++;
        (void)bus_gonder(&b);          /* BusQueue doluysa robotlar bayragi 50 ms'de gorur */
        (void)memset(a, 0, sizeof(a));
        a[0] = kaynak;
        log_yaz(HNG_LOG_WARN, EVT_ESTOP, a, 1U);
        son_sonuc = SYS_SONUC_TAMAM;
    }
    else
    {
        son_sonuc = SYS_SONUC_DEGISMEDI;
    }
}

static void mod_uygula(uint8_t depo, uint8_t eski)
{
    uint32_t const bitler = mod_bitleri(durum.depo_modu);
    bus_mesaj_t b;
    uint8_t a[LOG_ARG_BOYU];

    sys_olay_temizle((EventBits_t)(MOD_BIT_MASKE & ~bitler));
    if (bitler != 0U)
    {
        sys_olay_kur((EventBits_t)bitler);
    }

    bus_mesaj_baslat(&b, HNG_TIP_MODE_SET, HNG_DUGUM_STM32, (uint8_t)(HNG_HEDEF_DEPO_A + depo), bus_sira);
    bus_sira++;
    bus_ekle8(&b, depo);
    bus_ekle8(&b, durum.depo_modu[depo]);
    (void)bus_gonder(&b);

    (void)memset(a, 0, sizeof(a));
    a[0] = depo;
    a[1] = eski;
    a[2] = durum.depo_modu[depo];
    log_yaz(HNG_LOG_WARN, EVT_MODE_CHANGE, a, 3U);
}

static void caps_uygula(uint8_t k, uint16_t maske, uint8_t sonuc)
{
    bus_mesaj_t b;
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    a[0] = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
    log_arg16(a, 2U, maske);
    if (sonuc == SAFETY_TAMAM)
    {
        bus_mesaj_baslat(&b, HNG_TIP_CAPS_OVERRIDE, HNG_DUGUM_STM32,
                         (uint8_t)(HNG_DUGUM_ROBOT_ILK + k), bus_sira);
        bus_ekle16(&b, maske);
        log_yaz(HNG_LOG_INFO, EVT_CAPS_OVERRIDE, a, 4U);
    }
    else
    {
        /* NACK: istek tipi, robot, maske, neden (1: yetenek bagimliligi) */
        bus_mesaj_baslat(&b, HNG_TIP_ACK, HNG_DUGUM_STM32, HNG_DUGUM_PC, bus_sira);
        bus_ekle8(&b, HNG_TIP_CAPS_OVERRIDE);
        bus_ekle8(&b, 0U);                      /* 0: NACK */
        bus_ekle8(&b, (uint8_t)(HNG_DUGUM_ROBOT_ILK + k));
        bus_ekle8(&b, 1U);
        bus_ekle16(&b, maske);
        log_yaz(HNG_LOG_WARN, EVT_CAPS_NACK, a, 4U);
    }
    bus_sira++;
    (void)bus_gonder(&b);
}

static void safety_handle(const safety_msg_t *m)
{
    komut_sayisi++;
    if (m->tur == SAFETY_ESTOP)
    {
        estop_engage(m->a);
    }
    else
    {
        uint8_t const eski = (m->a < HNG_DEPO_SAYISI) ? durum.depo_modu[m->a] : 0U;
        uint8_t const sonuc = safety_isle(&durum, m);

        son_sonuc = (sonuc == SAFETY_TAMAM) ? SYS_SONUC_TAMAM :
                    ((sonuc == SAFETY_DEGISMEDI) ? SYS_SONUC_DEGISMEDI : SYS_SONUC_RED);

        if (m->tur == SAFETY_ESTOP_KALDIR)
        {
            if (sonuc == SAFETY_TAMAM)
            {
                /* TODO(F7): kaldirma kimlik dogrulamali komutla gelmeli. */
                sys_olay_temizle(SYS_OLAY_ESTOP);
                g_motion_enable = 1U;
                log_yaz(HNG_LOG_WARN, EVT_ESTOP_RELEASE, NULL, 0U);
            }
        }
        else if (m->tur == SAFETY_MOD)
        {
            if (sonuc == SAFETY_TAMAM)
            {
                mod_uygula(m->a, eski);
            }
        }
        else if (m->tur == SAFETY_CAPS)
        {
            if (sonuc != SAFETY_DEGISMEDI)
            {
                caps_uygula(m->a, m->b, sonuc);
            }
        }
        else
        {
            /* bilinmeyen: RED */
        }
    }
}

/* ---- Gorev --------------------------------------------------------------- */

static void safety_gorevi(void *parametre)
{
    (void)parametre;

    for (;;)
    {
        QueueSetMemberHandle_t uye;

        WCET_IS_BITIR(WCET_SAFETY);
        uye = xQueueSelectFromSet(kume, pdMS_TO_TICKS(SAFETY_BEKLEME_MS));
        WCET_IS_BASLA(WCET_SAFETY);

        wdg_checkin(WDG_SAFETY);
        if (uye == (QueueSetMemberHandle_t)g_btn_sem)
        {
            (void)xSemaphoreTake(g_btn_sem, 0U);
            estop_engage(ESTOP_SRC_BUTON);
            (void)xTimerStart(g_btn_rearm, 0U);
        }
        else if (uye == (QueueSetMemberHandle_t)safety_kuyrugu)
        {
            safety_msg_t m;

            if (xQueueReceive(safety_kuyrugu, &m, 0U) == pdPASS)
            {
                safety_handle(&m);
            }
        }
        else
        {
            /* zaman asimi: yalnizca check-in */
        }
    }
}

void safety_init(uint8_t guvenli_mod)
{
    TaskHandle_t h;

    safety_durum_baslat(&durum);
    guvenli = guvenli_mod;

    safety_kuyrugu = xQueueCreateStatic(SAFETY_KUYRUK_DERINLIGI, sizeof(safety_msg_t),
                                        safety_kuyrugu_alani, &safety_kuyrugu_tcb);
    configASSERT(safety_kuyrugu != NULL);
    vQueueAddToRegistry(safety_kuyrugu, "SafetyQueue");

    g_btn_sem = xSemaphoreCreateBinaryStatic(&btn_sem_tcb);
    configASSERT(g_btn_sem != NULL);

    /* Kume boyu = uyelerin toplam kapasitesi (semafor 1 + kuyruk). */
    kume = xQueueCreateSetStatic(KUME_BOYU, kume_alani, &kume_tcb);
    configASSERT(kume != NULL);
    configASSERT(xQueueAddToSet(g_btn_sem, kume) == pdPASS);
    configASSERT(xQueueAddToSet(safety_kuyrugu, kume) == pdPASS);

    g_btn_rearm = xTimerCreateStatic("BtnRearm", pdMS_TO_TICKS(SAFETY_BUTON_SEKME_MS), pdFALSE,
                                     NULL, btn_rearm_cb, &btn_rearm_tcb);
    configASSERT(g_btn_rearm != NULL);

    h = xTaskCreateStatic(safety_gorevi, "Safety", YIGIN_SAFETY, NULL, ONCELIK_SAFETY,
                          safety_yigini, &safety_tcb);
    configASSERT(h != NULL);
    wcet_kaydet(h, WCET_SAFETY);

    donanim_kur();
}

uint32_t safety_gonder(const safety_msg_t *m)
{
    uint32_t kondu = 0U;

    if ((m != NULL) && (safety_kuyrugu != NULL) && (xQueueSend(safety_kuyrugu, m, 0U) == pdPASS))
    {
        kondu = 1U;
    }
    else
    {
        kuyruk_dolu++;
    }
    return kondu;
}

void safety_ozet(safety_ozet_t *o)
{
    if (o != NULL)
    {
        taskENTER_CRITICAL();
        o->estop = durum.estop;
        o->estop_kaynak = durum.estop_kaynak;
        o->guvenli_mod = guvenli;
        o->son_sonuc = son_sonuc;
        (void)memcpy(o->depo_modu, durum.depo_modu, sizeof(o->depo_modu));
        (void)memcpy(o->caps_override, durum.caps_override, sizeof(o->caps_override));
        o->estop_sayisi = durum.estop_sayisi;
        o->caps_red = durum.caps_red;
        o->komut = komut_sayisi;
        o->kuyruk_dolu = kuyruk_dolu;
        taskEXIT_CRITICAL();
    }
}

uint16_t safety_caps_override(uint8_t k)
{
    return (k < HNG_AZAMI_ROBOT) ? durum.caps_override[k] : 0U;
}

void safety_depo_modlari(uint8_t modlar[HNG_DEPO_SAYISI])
{
    mod_bitlerinden((uint32_t)sys_olaylar_oku(), modlar);
}

uint32_t safety_hareket_izni(void)
{
    return ((g_motion_enable != 0U) && ((sys_olaylar_oku() & SYS_OLAY_ESTOP) == 0U)) ? 1U : 0U;
}
