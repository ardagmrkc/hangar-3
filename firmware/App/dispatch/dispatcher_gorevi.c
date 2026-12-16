/*
 * dispatcher_gorevi.c - Dispatcher gorevi (bkz. dispatcher_gorevi.h)
 *
 * HNG-R-01: sonsuz bekleme yok (CmdQueue en fazla bir sonraki 50 ms
 * sinirina kadar beklenir; BusQueue'ya yazma beklemez). HNG-R-02: gorev ve
 * kuyruk statik.
 *
 * F5: her turun basinda wdg_checkin(WDG_DISPATCHER); depo modlari
 * SysEvents'ten dispatcher_depo_modlari ile verilir; FAULT_INJECT (debug)
 * enjeksiyonlari kilit tutulmadan, turdan once uygulanir.
 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "gorev_tablosu.h"
#include "dispatcher_gorevi.h"
#include "dispatcher.h"
#include "filo.h"
#include "bus.h"
#include "kilit.h"
#include "safety.h"
#include "wdg.h"
#include "enjeksiyon.h"
#include "wcet.h"
#include "dsp_profil.h"

#include <string.h>

#define KOMUT_YUK_BOYU      4U      /* komut, sku, km (16 bit) */
#define YIGIN_OLCUM_TURU    20U     /* her 1 s'de bir yigin dip olcumu */

dsp_gorev_sayac_t g_dsp_gorev;

/* F8 adim 5: dusuk oncelikli servis verisi AXI SRAM'de (".axi_bss", acilista
 * sifirlanir, onbellekli); DTCM kontrol ve planlama verisine ayrildi. */
static StackType_t   dsp_yigini[YIGIN_DISPATCHER] @ ".axi_bss";
static StaticTask_t  dsp_tcb;

static StaticQueue_t komut_kuyrugu_tcb;
static __no_init uint8_t komut_kuyrugu_alani[DSP_KOMUT_KUYRUK_DERINLIGI * sizeof(bus_mesaj_t)] @ ".axi_sram";
static QueueHandle_t komut_kuyrugu;

#if defined(HNG_DSP_PROFIL)
/* F8 tani (dsp_profil.h). Alan sirasi tools/dsp_profil.py ile ayni; surum
 * degisince ikisi birlikte degisir. Sureler dongu (CPU saati). */
#define DSP_PROFIL_IMZA     0x50505344UL    /* "DSPP" */
#define DSP_PROFIL_SURUM    1U

typedef struct
{
    uint32_t imza;
    uint32_t surum;
    uint32_t mhz;
    uint32_t is_sayisi;
    uint32_t tur_sayisi;
    uint32_t asim_sayisi;           /* C > butce (wcet_siniflar) */
    uint32_t kesintisiz_is;         /* hic kesilmeyen is */
    uint32_t kesintisiz_c_max;
    uint32_t top_kesinti;           /* butun islerde */
    uint32_t asim_kesinti;          /* asan islerde */
    uint32_t enk_c;                 /* en uzun isin C'si */
    uint32_t enk_duvar;
    uint32_t enk_tur;               /* 1: tur, 0: komut */
    uint32_t enk_kesinti;
    uint32_t enk_bloke;
    uint32_t rezerv;
    uint32_t enk_ec[DSP_E_SAYISI];  /* en uzun is: evre C */
    uint32_t enk_ew[DSP_E_SAYISI];  /* en uzun is: evre duvar suresi */
    uint32_t enk_ek[DSP_E_SAYISI];  /* en uzun is: evrede kesinti */
    uint32_t max_ec[DSP_E_SAYISI];  /* her evrenin en uzunu (butun isler) */
    uint32_t asim_ec[DSP_E_SAYISI]; /* asan islerde evre C toplami */
    uint32_t tur_ec[DSP_E_SAYISI];  /* turlarda evre C toplami */
} dsp_profil_t;

dsp_profil_t g_dsp_profil;          /* DTCM (.bss): ST-LINK ile okunur */

static uint32_t     prf_ec[DSP_E_SAYISI];
static uint32_t     prf_ew[DSP_E_SAYISI];
static uint32_t     prf_ek[DSP_E_SAYISI];
static wcet_anlik_t prf_onceki;
static uint8_t      prf_aktif;
static uint8_t      prf_tur;

void dsp_profil_evre(uint32_t evre)
{
    wcet_anlik_t a;

    if ((prf_aktif != 0U) && (evre < DSP_E_SAYISI))
    {
        wcet_anlik(&a);
        prf_ec[evre] += a.c - prf_onceki.c;
        prf_ew[evre] += a.t - prf_onceki.t;
        prf_ek[evre] += a.kesinti - prf_onceki.kesinti;
        prf_onceki = a;
    }
}

static void profil_basla(void)
{
    (void)memset(prf_ec, 0, sizeof(prf_ec));
    (void)memset(prf_ew, 0, sizeof(prf_ew));
    (void)memset(prf_ek, 0, sizeof(prf_ek));
    wcet_anlik(&prf_onceki);
    prf_ec[DSP_E_BAS] = prf_onceki.c;   /* basla'daki cache bosaltma */
    prf_tur = 0U;
    prf_aktif = 1U;
}

static void profil_bitir(void)
{
    dsp_profil_t *const p = &g_dsp_profil;
    uint32_t duvar = 0U;
    uint32_t e;

    if (prf_aktif == 0U)
    {
        return;
    }
    dsp_profil_evre(DSP_E_SON);
    prf_aktif = 0U;
    if (p->imza != DSP_PROFIL_IMZA)
    {
        (void)memset(p, 0, sizeof(*p));
        p->imza = DSP_PROFIL_IMZA;
        p->surum = DSP_PROFIL_SURUM;
        p->mhz = configCPU_CLOCK_HZ / 1000000U;
    }
    for (e = 0U; e < DSP_E_SAYISI; e++)
    {
        duvar += prf_ew[e];
        if (prf_ec[e] > p->max_ec[e])
        {
            p->max_ec[e] = prf_ec[e];
        }
        if (prf_tur != 0U)
        {
            p->tur_ec[e] += prf_ec[e];
        }
    }
    p->is_sayisi++;
    p->tur_sayisi += prf_tur;
    p->top_kesinti += prf_onceki.kesinti;
    if (prf_onceki.kesinti == 0U)
    {
        p->kesintisiz_is++;
        if (prf_onceki.c > p->kesintisiz_c_max)
        {
            p->kesintisiz_c_max = prf_onceki.c;
        }
    }
    if (prf_onceki.c > (wcet_siniflar[WCET_DISPATCHER].butce_us * p->mhz))
    {
        p->asim_sayisi++;
        p->asim_kesinti += prf_onceki.kesinti;
        for (e = 0U; e < DSP_E_SAYISI; e++)
        {
            p->asim_ec[e] += prf_ec[e];
        }
    }
    if (prf_onceki.c > p->enk_c)
    {
        p->enk_c = prf_onceki.c;
        p->enk_duvar = duvar;
        p->enk_tur = prf_tur;
        p->enk_kesinti = prf_onceki.kesinti;
        p->enk_bloke = prf_onceki.bloke;
        (void)memcpy(p->enk_ec, prf_ec, sizeof(prf_ec));
        (void)memcpy(p->enk_ew, prf_ew, sizeof(prf_ew));
        (void)memcpy(p->enk_ek, prf_ek, sizeof(prf_ek));
    }
}

/* Sayaclar sifirlaninca (rta.py --sifirla) profil de bastan: imza bozulur. */
void dsp_profil_sifirla(void)
{
    g_dsp_profil.imza = 0U;
}
#define PROFIL_BASLA()      profil_basla()
#define PROFIL_BITIR()      profil_bitir()
#define PROFIL_TUR()        (prf_tur = 1U)
#else
#define PROFIL_BASLA()      ((void)0)
#define PROFIL_BITIR()      ((void)0)
#define PROFIL_TUR()        ((void)0)
#endif

/* Filonun anlik kopyasi (16 x 44 bayt): yiginda degil. */
static robot_t robotlar[HNG_AZAMI_ROBOT];

static uint32_t simdi_ms(void)
{
    return (uint32_t)pdTICKS_TO_MS(xTaskGetTickCount());
}

static void komut_isle(const bus_mesaj_t *m)
{
    if ((m->tip == HNG_TIP_ORDER_NEW) && (m->yuk_boyu >= KOMUT_YUK_BOYU))
    {
        (void)dispatcher_komut(bus_oku8(m, 0U), bus_oku8(m, 1U), bus_oku16(m, 2U), simdi_ms());
        DSP_EVRE(DSP_E_KOMUT);
        g_dsp_gorev.komut++;
    }
}

static void tur_at(void)
{
    TickType_t const bas = xTaskGetTickCount();
    uint8_t const adet = filo_kopyala(robotlar);
    uint8_t modlar[HNG_DEPO_SAYISI];
    uint16_t hb[HNG_AZAMI_ROBOT];
    uint32_t sure;
    uint8_t k;

    enjeksiyon_denetle(ENJ_HEDEF_DISPATCHER, dsp_yigini);
    safety_depo_modlari(modlar);
    dispatcher_depo_modlari(modlar);
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        hb[k] = filo_hb_yasi(k);    /* F6: 300 ms'yi asan robot olu sayilir */
    }
    dispatcher_hb_yaslari(hb);
    PROFIL_TUR();
    DSP_EVRE(DSP_E_ONCESI);
    dispatcher_adim(robotlar, adet, simdi_ms());
    sure = (uint32_t)pdTICKS_TO_MS(xTaskGetTickCount() - bas);
    if (sure > g_dsp_gorev.en_uzun_tur_ms)
    {
        g_dsp_gorev.en_uzun_tur_ms = sure;
    }
    g_dsp_gorev.tur++;
}

static void dispatcher_gorevi(void *parametre)
{
    TickType_t const periyot = pdMS_TO_TICKS(DSP_PERIYOT_MS);
    TickType_t sonraki = xTaskGetTickCount() + periyot;
    uint32_t nesil = filo_nesli();
    uint32_t olcum = 0U;

    (void)parametre;

    for (;;)
    {
        bus_mesaj_t m;
        int32_t const kalan = (int32_t)(sonraki - xTaskGetTickCount());
        TickType_t const bekleme = (kalan > 0) ? (TickType_t)kalan : 0U;
        uint32_t alindi;

        wdg_checkin(WDG_DISPATCHER);
        kilit_bekleme_denetimi();
        PROFIL_BITIR();
        WCET_IS_BITIR(WCET_DISPATCHER);
        alindi = (xQueueReceive(komut_kuyrugu, &m, bekleme) == pdPASS) ? 1U : 0U;
        WCET_IS_BASLA(WCET_DISPATCHER);
        PROFIL_BASLA();

        if (filo_durakta_mi(FILO_DURAK_DISPATCHER) != 0U)
        {
            /* Filo yenileniyor: tablolara dokunma. Bu arada gelen komut
             * eski dunyaya aittir, atilir. */
            if (alindi == 0U)
            {
                g_dsp_gorev.durak++;
                sonraki += periyot;
                if ((int32_t)(xTaskGetTickCount() - sonraki) >= 0)
                {
                    sonraki = xTaskGetTickCount() + periyot;
                }
            }
        }
        else
        {
            if (filo_nesli() != nesil)
            {
                /* Dunya yeni tohumla kuruldu: sayaclar ve uretec bastan. */
                nesil = filo_nesli();
                dispatcher_baslat(filo_tohumu());
            }

            if (alindi != 0U)
            {
                komut_isle(&m);
            }
            else
            {
                tur_at();
                sonraki += periyot;
                if ((int32_t)(xTaskGetTickCount() - sonraki) >= 0)
                {
                    /* Bir periyottan fazla geride: kaymayi kabul et, yeniden hizala. */
                    g_dsp_gorev.gecikme++;
                    sonraki = xTaskGetTickCount() + periyot;
                }

                olcum++;
                if (olcum >= YIGIN_OLCUM_TURU)
                {
                    olcum = 0U;
                    g_dsp_gorev.en_az_yigin = (uint32_t)uxTaskGetStackHighWaterMark(NULL);
                }
            }
        }
    }
}

void dispatcher_gorevi_init(void)
{
    TaskHandle_t h;

    dispatcher_baslat(filo_tohumu());

    komut_kuyrugu = xQueueCreateStatic(DSP_KOMUT_KUYRUK_DERINLIGI, sizeof(bus_mesaj_t),
                                       komut_kuyrugu_alani, &komut_kuyrugu_tcb);
    configASSERT(komut_kuyrugu != NULL);
    vQueueAddToRegistry(komut_kuyrugu, "CmdQueue");

    h = xTaskCreateStatic(dispatcher_gorevi, "Dispatcher", YIGIN_DISPATCHER, NULL,
                          ONCELIK_DISPATCHER, dsp_yigini, &dsp_tcb);
    configASSERT(h != NULL);
    wcet_kaydet(h, WCET_DISPATCHER);
}

uint32_t dispatcher_komut_gonder(uint8_t komut, uint8_t sku, uint16_t km)
{
    uint32_t kondu = 0U;
    bus_mesaj_t m;

    bus_mesaj_baslat(&m, HNG_TIP_ORDER_NEW, HNG_DUGUM_STM32, HNG_DUGUM_STM32, 0U);
    bus_ekle8(&m, komut);
    bus_ekle8(&m, sku);
    bus_ekle16(&m, km);

    if ((komut_kuyrugu != NULL) && (xQueueSend(komut_kuyrugu, &m, 0U) == pdPASS))
    {
        kondu = 1U;
    }
    return kondu;
}
