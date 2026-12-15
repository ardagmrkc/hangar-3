/*
 * robot_gorevi.c - Robot x16 gorevleri
 *
 * HNG-R-01: sonsuz bekleme yok (inbox en fazla bir sonraki 50 ms sinirina
 * kadar beklenir; BusQueue'ya yazma beklemez). HNG-R-02: gorevler ve
 * kuyruklar statik.
 *
 * F4: TASK_ASSIGN davranis_mesaj'a gider (kabul / ret, is tablosuna fencing
 * denetimli yazma). Dispatcher'in "isini birak" tetigi (preemption) task
 * notification'dir (dokuman: Dispatcher -> Robot, is iptali): robot bir
 * sonraki adiminda bloklamadan bakar ve davranis_askiya_iste'yi cagirir. Filo yeniden uretilirken (durak) gorev adim atmaz ve
 * gelen mesajlari atar; dunya sifirlaninca yeni nesille bastan kurulur.
 * Filoda olmayan slotun rezervasyonlari dunya sifirlanirken silinir.
 *
 * F5: her turda wdg_checkin(WDG_ROBOT0 + k). Hareket izni Safety'den
 * (motion_enable ve SysEvents ESTOP). Her 50 ms adiminda efektif yetenek
 * yeniden hesaplanir: caps & caps_override (Safety) & mode_mask[depo modu]
 * (SysEvents bitleri); davranis depo modlarini da alir (YANGIN tahliyesi).
 * MODE_SET ve CAPS_OVERRIDE mesajlari robotu yalnizca uyandirir: deger
 * paylasilan durumdan okunur, kayip mesaj durumu bozmaz.
 *
 * F6: robot_ariza_iste ile gelen ariza istegi turun basinda uygulanir
 * (davranis_ariza). COMM arizasinda heartbeat ve filo kaydi yazilmaz,
 * gelen mesajlar atilir (servis robotunun SERVIS mesaji haric: dogrudan
 * baglanir). Servis robotlari BusRouter'in dinleyici filtresiyle gelen
 * HEARTBEAT / FAULT_REPORT / SERVIS mesajlarini davranis_mesaj'a verir.
 * Davranisin F6 sayaclari (kendini toparlama, servis) her adimda
 * g_robot_sayac'a kopyalanir (ModbusSrv toplar).
 *
 * F8: yol planlayici gorevi de burada (planlayici.h): robotlar BFS yapmaz,
 * istegi yuvalarina birakir. Planlayici PLAN_T_MS'de bir uyanir (robotlarla
 * birlikte baslar, SAFE modda baslamaz), filo duragina katilir; gec kalirsa
 * yetismeye calismaz, yeniden hizalanir (Arda2: birikme yok).
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "gorev_tablosu.h"
#include "robot_gorevi.h"
#include "filo.h"
#include "davranis.h"
#include "dispatcher.h"
#include "bus_router.h"
#include "sys_olaylar.h"
#include "kilit.h"
#include "safety.h"
#include "modlar.h"
#include "wdg.h"
#include "enjeksiyon.h"
#include "log_kayit.h"
#include "wcet.h"
#include "planlayici.h"

#include <string.h>

#define HB_ADIM_SAYISI      (BUS_HB_PERIYOT_MS / KIN_ADIM_MS)  /* 100 ms'de bir */
/* Robot k ilk adimini (k mod 2) ms sonra atar: 16 gorevin yarisi tek,
 * yarisi cift tick'te uyanir (1 ms tick, 2 ms periyot). */
#define FAZ_KAYMASI_MS(k)   ((uint32_t)(k) % KIN_ADIM_MS)
#define YIGIN_OLCUM_ADIMI   (1000U / KIN_ADIM_MS)   /* her 1 s'de bir yigin dip olcumu */
/* F5: her robot saniyede bir POS kaydi yazar (16 robot: 16 kayit/s). Kara
 * kutu (256 kayit) boylece fault'tan onceki ~10 s'nin konumlarini tutar. */
#define POS_ADIM_SAYISI     (1000U / KIN_ADIM_MS)
#define ARIZA_ISTEK_BITI    0x80U   /* istek bekliyor; alt bitler HNG_ARIZA_* */

typedef struct
{
    davranis_t  d;
    robot_t     r;
    uint32_t    nesil;      /* 0: henuz baslamadi     */
    uint32_t    aktif;      /* robot filoda mi    */
    uint16_t    hb_sira;
    uint8_t     hb_sayac;
    uint16_t    pos_sayac;      /* POS_ADIM_SAYISI (500) uint8_t'ye sigmaz */
    uint8_t     k;
} robot_baglam_t;

robot_sayac_t g_robot_sayac[HNG_AZAMI_ROBOT];

static StackType_t   yiginlar[HNG_AZAMI_ROBOT][YIGIN_ROBOT];
static StaticTask_t  tcb[HNG_AZAMI_ROBOT];

/* Inbox alanlari ve robot baglamlari (davranis + yol, ~350 bayt) AXI
 * SRAM'de; DTCM yiginlara kalir. */
static StaticQueue_t inbox_tcb[HNG_AZAMI_ROBOT];
static __no_init uint8_t inbox_alani[HNG_AZAMI_ROBOT][ROBOT_INBOX_DERINLIGI * sizeof(bus_mesaj_t)] @ ".axi_sram";
static QueueHandle_t inbox[HNG_AZAMI_ROBOT];
static TaskHandle_t  gorev_h[HNG_AZAMI_ROBOT];
/* F8 adim 5: robot baglami DTCM'de (onbelleksiz, tek cevrim; soguk cache
 * olcumunde de ayni sure). robot_gorevleri_init siler. */
static __no_init robot_baglam_t baglam[HNG_AZAMI_ROBOT] @ ".dtcm_ram";
static volatile uint8_t ariza_istegi[HNG_AZAMI_ROBOT];  /* ModbusSrv yazar */

static StackType_t   planlayici_yigini[YIGIN_PLANLAYICI];
static StaticTask_t  planlayici_tcb;
uint32_t g_planlayici_gecikme;      /* F8: cerceve periyodu kacti (yeniden hizalandi) */

static const char gorev_adi[HNG_AZAMI_ROBOT][8] =
{
    "Robot10", "Robot11", "Robot12", "Robot13", "Robot14", "Robot15", "Robot16", "Robot17",
    "Robot18", "Robot19", "Robot1A", "Robot1B", "Robot1C", "Robot1D", "Robot1E", "Robot1F"
};

static uint32_t hareket_izni(void)
{
    return safety_hareket_izni();
}

/* caps_override Safety'den kayda alinir (Modbus ve Dispatcher kaydi okur),
 * depo modlari davranisa verilir; sonuc eff_caps. */
static uint16_t etkin_yetenek_tazele(robot_baglam_t *b)
{
    uint8_t modlar[HNG_DEPO_SAYISI];

    safety_depo_modlari(modlar);
    b->r.caps_override = safety_caps_override(b->k);
    davranis_depo_modlari(&b->d, modlar);
    return etkin_yetenek_hesapla(&b->r, modlar);
}

/* Filo yeniden uretildiyse yeni kaydi al, davranisi bastan kur. */
static void nesli_denetle(robot_baglam_t *b)
{
    if (filo_nesli() != b->nesil)
    {
        uint32_t tohum = 0U;

        b->aktif = filo_robot_al(b->k, &b->r, &b->nesil, &tohum);
        b->hb_sayac = 0U;
        if (b->aktif != 0U)
        {
            davranis_baslat(&b->d, &b->r, tohum);
        }
    }
}

static void heartbeat_gonder(robot_baglam_t *b)
{
    bus_mesaj_t m;

    bus_hb_hazirla(&m, &b->r, b->d.dugum, b->hb_sira);
    b->hb_sira++;
    if (bus_gonder(&m) == 0U)
    {
        g_robot_sayac[b->k].hb_dusen++;
    }
}

/* EVT_POS: x i32, y i32, z i32, durum u8, batarya u8, is u16 */
static void pos_logu(const robot_t *r)
{
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    log_arg32(a, 0U, (uint32_t)r->pos.x_mm);
    log_arg32(a, 4U, (uint32_t)r->pos.y_mm);
    log_arg32(a, 8U, (uint32_t)r->pos.z_mm);
    a[12] = r->state;
    a[13] = r->battery_pct;
    log_arg16(a, 14U, r->job_id);
    log_olay(r->id, HNG_LOG_INFO, EVT_POS, a, 16U);
}

/* F6: bekleyen ariza istegi (tek bayt; ModbusSrv yazar, robot siler). */
static void ariza_denetle(robot_baglam_t *b)
{
    uint8_t istek;

    taskENTER_CRITICAL();
    istek = ariza_istegi[b->k];
    ariza_istegi[b->k] = 0U;
    taskEXIT_CRITICAL();
    if ((istek & ARIZA_ISTEK_BITI) != 0U)
    {
        davranis_ariza(&b->d, &b->r, (uint8_t)(istek & (uint8_t)~ARIZA_ISTEK_BITI));
        if (davranis_sessiz(&b->d) == 0U)
        {
            filo_robot_yaz(b->k, &b->r, b->nesil);
        }
    }
}

static void adim_at(robot_baglam_t *b)
{
    uint16_t eff;
    uint32_t sessiz;

    if (ulTaskNotifyTake(pdTRUE, 0U) != 0U)
    {
        davranis_askiya_iste(&b->d);    /* Dispatcher: isini birak */
    }
    ariza_denetle(b);
    eff = etkin_yetenek_tazele(b);
    davranis_adim(&b->d, &b->r, eff, hareket_izni(), KIN_ADIM_MS);
    sessiz = davranis_sessiz(&b->d);
    g_robot_sayac[b->k].toparlama = b->d.sayac.toparlama;
    g_robot_sayac[b->k].servis_ustlenme = b->d.sayac.servis_ustlenme;
    g_robot_sayac[b->k].servis_onarim = b->d.sayac.servis_onarim;
    g_robot_sayac[b->k].en_uzun_servis_ms = b->d.sayac.en_uzun_servis_ms;
    if (sessiz == 0U)
    {
        filo_robot_yaz(b->k, &b->r, b->nesil);
    }

    b->hb_sayac++;
    if (b->hb_sayac >= HB_ADIM_SAYISI)
    {
        b->hb_sayac = 0U;
        if (sessiz == 0U)
        {
            heartbeat_gonder(b);
        }
    }

    b->pos_sayac++;
    if (b->pos_sayac >= POS_ADIM_SAYISI)
    {
        b->pos_sayac = 0U;
        pos_logu(&b->r);
    }
}

static void mesaj_isle(robot_baglam_t *b, const bus_mesaj_t *m)
{
    g_robot_sayac[b->k].mesaj++;

    if ((davranis_sessiz(&b->d) != 0U) && (m->tip != HNG_TIP_SERVIS))
    {
        g_robot_sayac[b->k].sessiz_atilan++;    /* F6: COMM: robota ulasmaz */
    }
    else if (((m->tip == HNG_TIP_SERVIS) || (m->tip == HNG_TIP_HEARTBEAT) ||
              (m->tip == HNG_TIP_FAULT_REPORT)) && (b->aktif != 0U))
    {
        /* F6: servis robotu hatti dinler (saniyede ~150 heartbeat: kisa
         * yol, yetenek gerekmez); arizali robota SERVIS (onarim kaydi
         * hemen yazilir). */
        davranis_mesaj(&b->d, &b->r, 0U, m);
        if ((m->tip == HNG_TIP_SERVIS) && (davranis_sessiz(&b->d) == 0U))
        {
            filo_robot_yaz(b->k, &b->r, b->nesil);
        }
        g_robot_sayac[b->k].dinlenen++;
    }
    else if ((m->tip == HNG_TIP_ESTOP) && (b->aktif != 0U))
    {
        /* SysEvents biti zaten kurulu; mesaj robotu sinir beklemeden
         * uyandirdi: ilerleme olmadan (dt 0) hiz 0, durum STOPPED. */
        davranis_adim(&b->d, &b->r, etkin_yetenek_tazele(b), 0U, 0U);
        filo_robot_yaz(b->k, &b->r, b->nesil);
        g_robot_sayac[b->k].estop++;
    }
    else if ((m->tip == HNG_TIP_TASK_ASSIGN) && (b->aktif != 0U))
    {
        /* Kabul / ret aninda: ACK otobuse yazilir, is tablosu guncellenir. */
        davranis_mesaj(&b->d, &b->r, etkin_yetenek_tazele(b), m);
        filo_robot_yaz(b->k, &b->r, b->nesil);
        g_robot_sayac[b->k].gorev++;
    }
    else if ((m->tip == HNG_TIP_MODE_SET) || (m->tip == HNG_TIP_CAPS_OVERRIDE))
    {
        /* Deger Safety'nin durumundan okunur; mesaj robotu sinir
         * beklemeden uyandirir ve kayit hemen tazelenir. */
        if (b->aktif != 0U)
        {
            (void)etkin_yetenek_tazele(b);
            filo_robot_yaz(b->k, &b->r, b->nesil);
        }
        g_robot_sayac[b->k].mod++;
    }
    else
    {
        /* diger mesajlar: yok sayilir */
    }
}

static void robot_gorevi(void *parametre)
{
    robot_baglam_t *const b = (robot_baglam_t *)parametre;
    TickType_t const periyot = pdMS_TO_TICKS(KIN_ADIM_MS);
    TickType_t sonraki = xTaskGetTickCount() +
                         pdMS_TO_TICKS(FAZ_KAYMASI_MS(b->k)) + periyot;
    uint32_t olcum = 0U;

    for (;;)
    {
        bus_mesaj_t m;
        int32_t const kalan = (int32_t)(sonraki - xTaskGetTickCount());
        TickType_t const bekleme = (kalan > 0) ? (TickType_t)kalan : 0U;
        uint32_t alindi;

        wdg_checkin((wdg_id_t)((uint32_t)WDG_ROBOT0 + b->k));
        if (b->k == 0U)
        {
            enjeksiyon_denetle(ENJ_HEDEF_ROBOT0, yiginlar[0]);
        }
        kilit_bekleme_denetimi();
        WCET_IS_BITIR((uint8_t)(WCET_SLOT_ROBOT0 + b->k));
        alindi = (xQueueReceive(inbox[b->k], &m, bekleme) == pdPASS) ? 1U : 0U;
        WCET_IS_BASLA((uint8_t)(WCET_SLOT_ROBOT0 + b->k));

        if (filo_durakta_mi(b->k) != 0U)
        {
            /* Filo yenileniyor: paylasilan tablolara dokunma, mesaji at. */
            if (alindi == 0U)
            {
                g_robot_sayac[b->k].durak++;
                sonraki += periyot;
                if ((int32_t)(xTaskGetTickCount() - sonraki) >= 0)
                {
                    sonraki = xTaskGetTickCount() + periyot;
                }
            }
        }
        else if (alindi != 0U)
        {
            nesli_denetle(b);
            mesaj_isle(b, &m);
        }
        else
        {
            nesli_denetle(b);
            if (b->aktif != 0U)
            {
                adim_at(b);
            }
            g_robot_sayac[b->k].adim++;

            sonraki += periyot;
            if ((int32_t)(xTaskGetTickCount() - sonraki) >= 0)
            {
                /* Bir periyottan fazla geride: kaymayi kabul et, yeniden hizala. */
                g_robot_sayac[b->k].gecikme++;
                sonraki = xTaskGetTickCount() + periyot;
            }

            olcum++;
            if (olcum >= YIGIN_OLCUM_ADIMI)
            {
                olcum = 0U;
                g_robot_sayac[b->k].en_az_yigin = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
            }
        }
    }
}

/* F8: yol planlayici. Cerceve <= PLAN_PARTI arama; filo yenilenirken
 * (durak) paylasilan tablolara dokunmaz. */
static void planlayici_gorevi(void *parametre)
{
    TickType_t son = xTaskGetTickCount();

    (void)parametre;
    for (;;)
    {
        BaseType_t bekledi;

        wdg_checkin(WDG_PLANLAYICI);
        kilit_bekleme_denetimi();
        WCET_IS_BITIR(WCET_SLOT_PLANLAYICI);
        bekledi = xTaskDelayUntil(&son, pdMS_TO_TICKS(PLAN_T_MS));
        WCET_IS_BASLA(WCET_SLOT_PLANLAYICI);
        if (bekledi == pdFALSE)
        {
            /* Periyot kacti: yetismek icin art arda cerceve yok. */
            g_planlayici_gecikme++;
            son = xTaskGetTickCount();
        }
        if (filo_durakta_mi(FILO_DURAK_PLANLAYICI) == 0U)
        {
            planlayici_cerceve();
        }
    }
}

void robot_gorevleri_init(void)
{
    uint8_t k;
    TaskHandle_t p;

    planlayici_baslat();        /* yuvalar bos (robotlar baslamadan) */

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        TaskHandle_t h;

        (void)memset(&baglam[k], 0, sizeof(baglam[k]));
        baglam[k].k = k;

        inbox[k] = xQueueCreateStatic(ROBOT_INBOX_DERINLIGI, sizeof(bus_mesaj_t),
                                      inbox_alani[k], &inbox_tcb[k]);
        configASSERT(inbox[k] != NULL);

        h = xTaskCreateStatic(robot_gorevi, gorev_adi[k], YIGIN_ROBOT, &baglam[k],
                              ONCELIK_ROBOT, yiginlar[k], &tcb[k]);
        configASSERT(h != NULL);
        gorev_h[k] = h;
        wcet_kaydet(h, (uint8_t)(WCET_SLOT_ROBOT0 + k));
    }

    p = xTaskCreateStatic(planlayici_gorevi, "Planlayici", YIGIN_PLANLAYICI, NULL,
                          ONCELIK_PLANLAYICI, planlayici_yigini, &planlayici_tcb);
    configASSERT(p != NULL);
    wcet_kaydet(p, WCET_SLOT_PLANLAYICI);
}

void dsp_robot_uyar(uint8_t robot_id)
{
    if ((robot_id >= HNG_DUGUM_ROBOT_ILK) && (robot_id <= HNG_DUGUM_ROBOT_SON))
    {
        TaskHandle_t const h = gorev_h[robot_id - HNG_DUGUM_ROBOT_ILK];

        if (h != NULL)
        {
            (void)xTaskNotifyGive(h);
        }
    }
}

uint32_t robot_ariza_iste(uint8_t k, uint8_t kod)
{
    uint32_t yazildi = 0U;

    if ((k < HNG_AZAMI_ROBOT) && ((uint8_t)(kod & (uint8_t)~HNG_ARIZA_KALICI) < HNG_ARIZA_SAYISI))
    {
        ariza_istegi[k] = (uint8_t)(ARIZA_ISTEK_BITI | kod);    /* tek bayt yazma */
        yazildi = 1U;
    }
    return yazildi;
}

uint32_t robot_inbox_gonder(uint8_t k, const bus_mesaj_t *m)
{
    uint32_t kondu = 0U;

    if ((k < HNG_AZAMI_ROBOT) && (m != NULL) && (inbox[k] != NULL) &&
        (xQueueSend(inbox[k], m, 0U) == pdPASS))
    {
        kondu = 1U;
    }
    return kondu;
}
