/*
 * test_devir.c - F6 kabul: ariza devri (tasarim dokumani HIL-03'un PC'deki
 * karsiligi)
 *
 * Butun filo PC'de calisir (dunya_host). Bir robot siparis urununu
 * tasirken ona ariza enjekte edilir ve beklenir:
 *  - COMM: heartbeat kesilir, Dispatcher 3 heartbeat (300 ms) sonra
 *    tespit eder; is ayni turda baska robota RESCUE olarak devredilir
 *    (devir <= 500 ms); urun kaybolmaz, siparis teslim edilir, is tam bir
 *    kez biter; onarilan (zombi) robotun eski mesaji STALE_EPOCH olarak
 *    loglanir ve robot bos kalir,
 *  - MOTOR: robot FAULT_REPORT gonderir (oz bildirim), tespit bir turda;
 *    devirden hemen sonra onarilan robot urunu hucresine indirir,
 *    kurtarici oradan alir,
 *  - TAKILI: heartbeat surer, kira (1 s) dolunca tespit,
 *  - BATARYA: batarya %0, FAULT; onarilinca %100,
 *  - kisa COMM kesintisi (tespitten once onarilan): devir yok, is surer,
 *  - urun alinmadan ariza: is ayni turle yeniden atanir (RESCUE degil).
 * Devir <= 500 ms kurali tespit aninda isin yetenegini tasiyan bos robot
 * varsa aranir; yoksa is dokumandaki gibi bekler (PENDING), sure yazilir.
 * F6 onarim: COMM 5 s, TAKILI 3 s sonra robot kendini toparlar (zombi
 * reddi); MOTOR / BATARYA'yi hatti dinleyen servis robotu onarir; kalici
 * COMM (12 s sessizlik) ve kalici TAKILI (2 deneme) servise duser; iki
 * ariza iki ayri servis robotuyla onarilir. Servis robotu hic is almaz.
 * Her adimda envanter tutarli olmali, carpisma olmamali.
 */
#include "unity.h"
#include "dunya_host.h"
#include "bus_host.h"
#include "log_host.h"
#include "dispatcher.h"
#include "envanter.h"
#include "is_tablosu.h"
#include "harita.h"
#include "rezervasyon.h"
#include "kilit.h"

#include <stdio.h>
#include <string.h>

#define BEKLEME_AZAMI_MS    (1800U * 1000U)     /* bir olayi en fazla 30 dk bekle */
/* Dispatcher (DSP_PERIYOT_MS'de bir) heartbeat yasini, raporu ve kirayi
 * kendi turunda gorur; robot adimi (KIN_ADIM_MS) ondan kisadir. */
#define TESPIT_HB_AZAMI_MS  (DSP_HB_OLU_MS + BUS_HB_PERIYOT_MS + DSP_PERIYOT_MS)
#define ADIM(ms)            ((ms) / KIN_ADIM_MS)
#define DEVIR_AZAMI_MS      500U                /* dokuman HNG-F-04 */

static dunya_t w;

/* Izlenen is ve robot; loglardan sayilanlar */
typedef struct
{
    uint16_t is;
    uint8_t  robot;             /* arizali robot id */
    uint32_t devir;             /* FAILOVER (izlenen is) */
    uint32_t devir_sure_ms;
    uint8_t  devir_yeni;
    uint32_t stale;             /* STALE_EPOCH (izlenen is, arizali robot) */
    uint32_t bitti;             /* JOB_DONE (izlenen is) */
    uint32_t tespit;            /* ROBOT_FAULT (arizali robot, tespit != 0) */
    uint8_t  tespit_turu;
    uint32_t t_tespit_ms;
    uint32_t ariza_raporu;      /* otobuste FAULT_REPORT (arizali robot) */
    uint32_t tutarsiz;
    uint32_t carpisma;
    uint32_t servis_isli;       /* servis robotunda is (olmamali) */
} izleme_t;

static izleme_t iz;

void setUp(void)
{
}

void tearDown(void)
{
}

static uint16_t arg16(const log_rec_t *l, uint32_t ofs)
{
    return (uint16_t)((uint16_t)l->args[ofs] | (uint16_t)((uint16_t)l->args[ofs + 1U] << 8U));
}

static void ayna(const bus_mesaj_t *m)
{
    if ((m->tip == HNG_TIP_FAULT_REPORT) && (m->kaynak == iz.robot))
    {
        TEST_ASSERT_EQUAL_UINT16(BUS_ARIZA_YUK_BOYU, m->yuk_boyu);
        iz.ariza_raporu++;
    }
}

static void loglari_oku(void)
{
    log_rec_t l[32];
    uint32_t n;

    do
    {
        uint32_t i;

        n = log_host_al(l, 32U);
        for (i = 0U; i < n; i++)
        {
            switch (l[i].event)
            {
            case EVT_FAILOVER:
                if (arg16(&l[i], 0U) == iz.is)
                {
                    iz.devir++;
                    iz.devir_sure_ms = arg16(&l[i], 6U);
                    iz.devir_yeni = l[i].args[5];
                }
                break;
            case EVT_STALE_EPOCH:
                if ((arg16(&l[i], 0U) == iz.is) && (l[i].args[4] == iz.robot))
                {
                    iz.stale++;
                }
                break;
            case EVT_JOB_DONE:
                if (arg16(&l[i], 0U) == iz.is)
                {
                    iz.bitti++;
                }
                break;
            case EVT_ROBOT_FAULT:
                if ((l[i].args[0] == iz.robot) && (l[i].args[1] != DSP_TESPIT_YOK))
                {
                    iz.tespit++;
                    iz.tespit_turu = l[i].args[1];
                    iz.t_tespit_ms = w.simdi_ms;
                }
                break;
            default:
                break;
            }
        }
    } while (n > 0U);
}

/* test_senaryo.c ile ayni: iki hareketli robot ayni katmanda ayni hucrede. */
static uint32_t carpisma_var(void)
{
    uint32_t var = 0U;
    uint8_t a;
    uint8_t b;

    for (a = 0U; a < w.adet; a++)
    {
        for (b = (uint8_t)(a + 1U); b < w.adet; b++)
        {
            robot_t const *ra = &w.robotlar[a];
            robot_t const *rb = &w.robotlar[b];

            if ((davranis_sabit(ra->type) == 0U) && (davranis_sabit(rb->type) == 0U) &&
                (w.davranis[a].katman == w.davranis[b].katman) &&
                (harita_konumdan(ra->pos) == harita_konumdan(rb->pos)))
            {
                var = 1U;
            }
        }
    }
    return var;
}

static void adim(void)
{
    log_host_saat_us(w.simdi_ms * 1000U);
    dunya_adim(&w, 1U, ayna);
    loglari_oku();
    if ((w.simdi_ms % 1000U) == 0U)
    {
        iz.tutarsiz += (env_tutarli() == 0U) ? 1U : 0U;
    }
    iz.carpisma += carpisma_var();
    {
        uint8_t k;

        for (k = 0U; k < w.adet; k++)
        {
            if ((w.robotlar[k].type == HNG_ROBOT_SERVIS) && (w.robotlar[k].job_id != 0U))
            {
                iz.servis_isli++;
            }
        }
    }
}

static dsp_ozet_t ozet(void)
{
    dsp_ozet_t o;

    TEST_ASSERT_TRUE(dispatcher_ozet(&o));
    return o;
}

static siparis_t siparis_oku(uint16_t id)
{
    is_tablosu_t kopya;
    siparis_t s;
    uint32_t i;

    (void)memset(&s, 0, sizeof(s));
    TEST_ASSERT_TRUE(is_tablosu_kopyala(&kopya));
    for (i = 0U; i < SIP_AZAMI; i++)
    {
        if (kopya.siparisler[i].id == id)
        {
            s = kopya.siparisler[i];
        }
    }
    TEST_ASSERT_NOT_EQUAL(0U, s.id);
    return s;
}

/* Robot siparis urununu tasiyor, yolda (GIT): k. urunlu 0 ise urunu
 * almaya giden (henuz almamis) robot aranir. */
static uint32_t aday(uint8_t k, uint32_t urunlu)
{
    davranis_t const *d = &w.davranis[k];
    uint32_t uygun = 0U;

    if ((d->is_var != 0U) && (d->mod == DV_MOD_IS) && (d->bitis_bekliyor == 0U) &&
        (d->is.siparis != 0U) && (d->op_ind < d->op_sayisi) &&
        (d->program[d->op_ind].tur == DV_OP_GIT) &&
        ((d->is.tur == IS_TUR_PICK) || (d->is.tur == IS_TUR_TRANSFER)))
    {
        if (urunlu != 0U)
        {
            uygun = (d->urun_alindi != 0U) ? 1U : 0U;
        }
        else
        {
            uygun = ((d->urun_alindi == 0U) && (d->op_ind == 0U)) ? 1U : 0U;
        }
    }
    return uygun;
}

/* Filo kurulur, siparis_sayisi siparis 2 s arayla verilir; aday robot
 * bulununca durur. Az siparis: devirde bos robot bulunur (dokumandaki
 * <= 500 ms olcumu); cok siparis: filo dolu, devredilen is bekler. */
static uint8_t aday_bekle(uint32_t tohum, uint32_t urunlu, uint32_t siparis_sayisi)
{
    uint32_t son_siparis = 0U;
    uint32_t verilen = 0U;
    uint8_t bulunan = 0xFFU;

    (void)memset(&iz, 0, sizeof(iz));
    log_host_sifirla();
    dunya_kur(&w, tohum);
    dispatcher_otomatik_stok(1U);
    while (bulunan == 0xFFU)
    {
        uint8_t k;

        TEST_ASSERT_TRUE(w.simdi_ms < BEKLEME_AZAMI_MS);
        if ((verilen < siparis_sayisi) && ((w.simdi_ms - son_siparis) >= 2000U))
        {
            TEST_ASSERT_EQUAL_UINT8(DSP_SONUC_TAMAM,
                                    dispatcher_komut(DSP_KOMUT_SIPARIS, (uint8_t)(verilen % 3U),
                                                     10U, w.simdi_ms));
            verilen++;
            son_siparis = w.simdi_ms;
        }
        adim();
        for (k = 0U; (k < w.adet) && (bulunan == 0xFFU); k++)
        {
            if (aday(k, urunlu) != 0U)
            {
                bulunan = k;
            }
        }
    }
    iz.is = w.davranis[bulunan].is.is_id;
    iz.robot = w.robotlar[bulunan].id;
    return bulunan;
}

static is_t is_oku(uint16_t id)
{
    is_tablosu_t kopya;
    is_t j;
    uint32_t i;

    (void)memset(&j, 0, sizeof(j));
    TEST_ASSERT_TRUE(is_tablosu_kopyala(&kopya));
    for (i = 0U; i < IS_AZAMI; i++)
    {
        if (kopya.isler[i].id == id)
        {
            j = kopya.isler[i];
        }
    }
    return j;
}

static void tespit_bekle(uint32_t t0, uint32_t azami_ms)
{
    while (iz.tespit == 0U)
    {
        TEST_ASSERT_TRUE_MESSAGE((w.simdi_ms - t0) <= azami_ms, "ariza zamaninda tespit edilmedi");
        adim();
    }
}

/* Tespit aninda isin yetenegini tasiyan bos robot var mi (isi yok,
 * sarjda degil, bataryasi yetiyor; servis ve sabit robotlar haric). */
static uint32_t bos_uygun_var(uint16_t is_id)
{
    is_t const j = is_oku(is_id);
    uint32_t var = 0U;
    uint8_t k;

    for (k = 0U; k < w.adet; k++)
    {
        robot_t const *r = &w.robotlar[k];

        if ((r->id != iz.robot) && (r->type != HNG_ROBOT_SERVIS) &&
            (davranis_sabit(r->type) == 0U) && (w.davranis[k].is_var == 0U) &&
            (r->state != HNG_RDURUM_CHARGING) && (r->state != HNG_RDURUM_FAULT) &&
            ((r->caps & j.req_caps) == j.req_caps) && (r->battery_pct >= DV_SARJ_ESIGI))
        {
            var = 1U;
        }
    }
    return var;
}

/* Devir: bos uygun robot varsa <= 500 ms; yoksa is bekler (dokuman). */
static void devir_bekle(void)
{
    uint32_t const bos = bos_uygun_var(iz.is);

    while (iz.devir == 0U)
    {
        TEST_ASSERT_TRUE_MESSAGE((w.simdi_ms - iz.t_tespit_ms) <=
                                 ((bos != 0U) ? DEVIR_AZAMI_MS : BEKLEME_AZAMI_MS),
                                 "devir > 500 ms (bos uygun robot vardi)");
        adim();
    }
    if (bos != 0U)
    {
        TEST_ASSERT_TRUE(iz.devir_sure_ms <= DEVIR_AZAMI_MS);
    }
    else
    {
        printf("  uygun bos robot yoktu: is %lu ms bekledi\n", (unsigned long)iz.devir_sure_ms);
    }
    TEST_ASSERT_NOT_EQUAL(iz.robot, iz.devir_yeni);
}

/* Robot k onarilana kadar (kendini toparlar ya da servis); t0'dan sure. */
static uint32_t onarim_bekle(uint8_t k, uint32_t t0, uint32_t azami_ms)
{
    while ((w.davranis[k].ariza != HNG_ARIZA_YOK) || (w.robotlar[k].state == HNG_RDURUM_FAULT))
    {
        TEST_ASSERT_TRUE_MESSAGE((w.simdi_ms - t0) <= azami_ms, "robot zamaninda onarilmadi");
        adim();
    }
    return w.simdi_ms - t0;
}

/* Servis robotlarinin sayaclari: 0 ustlenme, 1 onarim, 2 birakma. */
static uint32_t servis_toplam(uint32_t tur)
{
    uint32_t t = 0U;
    uint8_t k;

    for (k = 0U; k < w.adet; k++)
    {
        dv_sayac_t const *c = &w.davranis[k].sayac;

        t += (tur == 0U) ? c->servis_ustlenme : ((tur == 1U) ? c->servis_onarim : c->servis_birakma);
    }
    return t;
}

/* Servis robotlari kendi park yerlerine doner. */
static void servisler_evde_bekle(void)
{
    uint32_t const t0 = w.simdi_ms;
    uint32_t evde = 0U;

    while (evde == 0U)
    {
        uint8_t k;

        evde = 1U;
        for (k = 0U; k < w.adet; k++)
        {
            if ((w.robotlar[k].type == HNG_ROBOT_SERVIS) &&
                ((w.davranis[k].mod == DV_MOD_SERVIS) || (w.davranis[k].dugum != w.davranis[k].sv.ev)))
            {
                evde = 0U;
            }
        }
        if (evde == 0U)
        {
            TEST_ASSERT_TRUE_MESSAGE((w.simdi_ms - t0) < 300000U, "servis robotu eve donmedi");
            adim();
        }
    }
}

static void siparis_bitene_kadar(uint16_t sip)
{
    siparis_t s = siparis_oku(sip);
    uint32_t const t0 = w.simdi_ms;

    while ((s.durum != SIP_TESLIM_EDILDI) && (s.durum != SIP_BASARISIZ))
    {
        TEST_ASSERT_TRUE_MESSAGE((w.simdi_ms - t0) < BEKLEME_AZAMI_MS, "siparis bitmedi");
        adim();
        s = siparis_oku(sip);
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(SIP_TESLIM_EDILDI, s.durum, "siparis teslim edilmedi");
}

/* Onarimdan sonra zombi robot: eski isine donmez (yazmasi STALE_EPOCH,
 * robot isi birakir), Dispatcher onu yeniden aday sayar (hemen yeni is
 * verebilir). donen0: onarimdan onceki robot_donen. */
static void zombi_denetle(uint8_t k, uint32_t donen0)
{
    uint32_t n;

    loglari_oku();
    TEST_ASSERT_TRUE(iz.stale >= 1U);
    TEST_ASSERT_NOT_EQUAL(iz.is, w.robotlar[k].job_id);
    TEST_ASSERT_TRUE((w.davranis[k].is_var == 0U) || (w.davranis[k].is.is_id != iz.is));
    TEST_ASSERT_EQUAL_UINT8(HNG_ARIZA_YOK, w.robotlar[k].fault_code);
    TEST_ASSERT_TRUE(w.davranis[k].sayac.zombi >= 1U);
    for (n = 0U; (n < ADIM(1000U)) && (ozet().robot_donen == donen0); n++)
    {
        adim();
    }
    TEST_ASSERT_EQUAL_UINT32(donen0 + 1U, ozet().robot_donen);
    TEST_ASSERT_EQUAL_UINT16(0U, ozet().arizali_maske);
}

/* HIL-03: urun tasiyan robotta COMM arizasi; 5 s sonra robot kendini
 * toparlar (iletisim birimi yeniden baslar), eski epoch'la yazar (STALE). */
static void test_comm_urun_tasirken(void)
{
    uint8_t const k = aday_bekle(12345U, 1U, 2U);
    uint16_t const urun = w.davranis[k].is.urun;
    uint16_t const sip = w.davranis[k].is.siparis;
    uint16_t const e0 = w.davranis[k].is.epoch;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    uint32_t sure;
    urun_t u;
    is_t j;

    dunya_ariza(&w, k, HNG_ARIZA_COMM);
    tespit_bekle(t0, TESPIT_HB_AZAMI_MS);
    TEST_ASSERT_EQUAL_UINT8(DSP_TESPIT_HB, iz.tespit_turu);
    TEST_ASSERT_TRUE((iz.t_tespit_ms - t0) > DSP_HB_OLU_MS - BUS_HB_PERIYOT_MS);
    devir_bekle();
    printf("COMM: tespit %lu ms, devir %lu ms, robot %02X -> %02X\n",
           (unsigned long)(iz.t_tespit_ms - t0), (unsigned long)iz.devir_sure_ms,
           iz.robot, iz.devir_yeni);

    j = is_oku(iz.is);
    TEST_ASSERT_EQUAL_UINT8(IS_TUR_RESCUE, j.tur);
    TEST_ASSERT_EQUAL_UINT8(IS_ONC_TAHLIYE, j.oncelik);     /* F6: kurtarma onde */
    TEST_ASSERT_TRUE(j.epoch > e0);
    TEST_ASSERT_TRUE(env_urun(urun, &u));
    TEST_ASSERT_TRUE((u.durum == URUN_ARIZADA) || (u.durum == URUN_TASINIYOR));
    TEST_ASSERT_EQUAL_UINT16(rez_konum(iz.robot), j.kaynak);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.ariza_raporu);      /* COMM: robot susar */

    donen0 = ozet().robot_donen;
    sure = onarim_bekle(k, t0, DV_COMM_TOPARLA_MS + (2U * KIN_ADIM_MS));
    printf("COMM: robot %lu ms sonra kendini toparladi\n", (unsigned long)sure);
    TEST_ASSERT_TRUE(sure >= DV_COMM_TOPARLA_MS);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_KENDI, w.davranis[k].onaran);
    TEST_ASSERT_EQUAL_UINT32(1U, w.davranis[k].sayac.toparlama);
    zombi_denetle(k, donen0);
    TEST_ASSERT_EQUAL_UINT32(0U, servis_toplam(0U));    /* 5 s < 12 s: servis gerekmedi */

    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);             /* tam bir kez */
    TEST_ASSERT_EQUAL_UINT32(1U, iz.devir);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.servis_isli);
    TEST_ASSERT_TRUE(env_tutarli());
}

/* MOTOR: oz bildirim; devirden hemen sonra elle onarim: urun hucreye
 * indirilir, kurtarici oradan alir. Yola cikmis servis robotu geri doner. */
static void test_motor_hemen_onarim(void)
{
    uint8_t const k = aday_bekle(73U, 1U, 2U);
    uint16_t const urun = w.davranis[k].is.urun;
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    urun_t u;

    dunya_ariza(&w, k, HNG_ARIZA_MOTOR);
    TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_FAULT, w.robotlar[k].state);
    tespit_bekle(t0, DSP_PERIYOT_MS + KIN_ADIM_MS);
    TEST_ASSERT_EQUAL_UINT8(DSP_TESPIT_RAPOR, iz.tespit_turu);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.ariza_raporu);
    devir_bekle();
    TEST_ASSERT_TRUE(env_urun(urun, &u));
    TEST_ASSERT_EQUAL_UINT8(URUN_ARIZADA, u.durum);

    donen0 = ozet().robot_donen;
    dunya_ariza(&w, k, HNG_ARIZA_YOK);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_ELLE, w.davranis[k].onaran);
    TEST_ASSERT_TRUE(env_urun(urun, &u));
    TEST_ASSERT_EQUAL_UINT8(URUN_YERDE, u.durum);       /* hucresine indirdi */
    zombi_denetle(k, donen0);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.stale);
    TEST_ASSERT_EQUAL_UINT32(2U, iz.ariza_raporu);      /* onarildi bildirimi */

    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);
    servisler_evde_bekle();
    TEST_ASSERT_EQUAL_UINT32(0U, servis_toplam(1U));    /* onarmadi */
    TEST_ASSERT_EQUAL_UINT32(servis_toplam(0U), servis_toplam(2U));     /* ustlendiyse birakti */
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* MOTOR: hatti dinleyen servis robotu gelir ve onarir (20 s). */
static void test_motor_servis(void)
{
    uint8_t const k = aday_bekle(73U, 1U, 2U);
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    uint32_t sure;

    dunya_ariza(&w, k, HNG_ARIZA_MOTOR);
    tespit_bekle(t0, DSP_PERIYOT_MS + KIN_ADIM_MS);
    devir_bekle();
    donen0 = ozet().robot_donen;
    sure = onarim_bekle(k, t0, 180000U);
    printf("MOTOR: servis robotu %lu ms sonra onardi\n", (unsigned long)sure);
    TEST_ASSERT_TRUE(sure >= DV_SERVIS_MOTOR_MS);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_SERVIS, w.davranis[k].onaran);
    TEST_ASSERT_EQUAL_UINT32(1U, servis_toplam(0U));    /* tek servis robotu ustlendi */
    TEST_ASSERT_EQUAL_UINT32(1U, servis_toplam(1U));
    TEST_ASSERT_TRUE(iz.ariza_raporu >= 3U);            /* ilk + tekrar + onarildi */
    zombi_denetle(k, donen0);

    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);
    servisler_evde_bekle();
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.servis_isli);
}

/* TAKILI: heartbeat surer, rapor yok; kira dolunca (<= 1 s) tespit; robotun
 * watchdog'u 3 s sonra programi sifirlar (kendini toparlar). */
static void test_takili_kira(void)
{
    uint8_t const k = aday_bekle(1U, 1U, 2U);
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    uint32_t sure;

    dunya_ariza(&w, k, HNG_ARIZA_TAKILI);
    tespit_bekle(t0, DSP_KIRA_MS + DSP_PERIYOT_MS);
    TEST_ASSERT_EQUAL_UINT8(DSP_TESPIT_KIRA, iz.tespit_turu);
    TEST_ASSERT_TRUE((iz.t_tespit_ms - t0) >= (DSP_KIRA_MS - DV_KIRA_YENILEME_MS));
    TEST_ASSERT_EQUAL_UINT32(0U, iz.ariza_raporu);
    TEST_ASSERT_TRUE(ozet().kira_doldu >= 1U);
    devir_bekle();
    printf("TAKILI: tespit %lu ms, devir %lu ms\n", (unsigned long)(iz.t_tespit_ms - t0),
           (unsigned long)iz.devir_sure_ms);
    donen0 = ozet().robot_donen;
    sure = onarim_bekle(k, t0, DV_TAKILI_TOPARLA_MS + (2U * KIN_ADIM_MS));
    TEST_ASSERT_TRUE(sure >= DV_TAKILI_TOPARLA_MS);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_KENDI, w.davranis[k].onaran);
    zombi_denetle(k, donen0);

    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);
    TEST_ASSERT_EQUAL_UINT32(0U, servis_toplam(0U));
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* BATARYA: %0 ve FAULT; servis robotu bataryayi degistirir (%100). */
static void test_batarya(void)
{
    uint8_t const k = aday_bekle(999U, 1U, 2U);
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    uint32_t sure;

    dunya_ariza(&w, k, HNG_ARIZA_BATARYA);
    TEST_ASSERT_EQUAL_UINT8(0U, w.robotlar[k].battery_pct);
    TEST_ASSERT_EQUAL_UINT8(HNG_ARIZA_BATARYA, w.robotlar[k].fault_code);
    tespit_bekle(t0, DSP_PERIYOT_MS + KIN_ADIM_MS);
    TEST_ASSERT_EQUAL_UINT8(DSP_TESPIT_RAPOR, iz.tespit_turu);
    devir_bekle();
    donen0 = ozet().robot_donen;
    sure = onarim_bekle(k, t0, 180000U);
    printf("BATARYA: servis robotu %lu ms sonra degistirdi\n", (unsigned long)sure);
    TEST_ASSERT_TRUE(sure >= DV_SERVIS_BATARYA_MS);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_SERVIS, w.davranis[k].onaran);
    TEST_ASSERT_EQUAL_UINT8(100U, w.robotlar[k].battery_pct);
    zombi_denetle(k, donen0);
    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* Tespitten kisa COMM kesintisi: devir yok, robot isine devam eder. */
static void test_kisa_kesinti_devir_yok(void)
{
    uint8_t const k = aday_bekle(12345U, 1U, 2U);
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const fencing0 = g_is.fencing_red;
    uint32_t n;

    dunya_ariza(&w, k, HNG_ARIZA_COMM);
    for (n = 0U; n < ADIM(200U); n++)
    {
        adim();
    }
    dunya_ariza(&w, k, HNG_ARIZA_YOK);
    TEST_ASSERT_EQUAL_UINT8(1U, w.davranis[k].is_var);
    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(0U, ozet().robot_ariza);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.devir);
    TEST_ASSERT_EQUAL_UINT32(fencing0, g_is.fencing_red);
    TEST_ASSERT_EQUAL_UINT32(0U, w.davranis[k].sayac.zombi);
    TEST_ASSERT_EQUAL_UINT32(0U, servis_toplam(0U));
    TEST_ASSERT_EQUAL_UINT32(0U, iz.servis_isli);
}

/* Urun alinmadan COMM: is ayni turle (RESCUE degil) baska robota. */
static void test_urun_alinmadan_ariza(void)
{
    uint8_t const k = aday_bekle(73U, 0U, 2U);
    uint8_t const tur = w.davranis[k].is.tur;
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    is_t j;

    dunya_ariza(&w, k, HNG_ARIZA_COMM);
    tespit_bekle(t0, TESPIT_HB_AZAMI_MS);
    devir_bekle();
    j = is_oku(iz.is);
    TEST_ASSERT_EQUAL_UINT8(tur, j.tur);
    TEST_ASSERT_EQUAL_UINT32(0U, ozet().kurtarma);
    donen0 = ozet().robot_donen;
    (void)onarim_bekle(k, t0, DV_COMM_TOPARLA_MS + (2U * KIN_ADIM_MS));
    zombi_denetle(k, donen0);
    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* Filo dolu: devredilen RESCUE isi bos robot cikana kadar bekler (dokuman:
 * robot yoksa PENDING), sonra atanir; urun kaybolmaz, is tam bir kez biter. */
static void test_dolu_filoda_bekler(void)
{
    uint8_t const k = aday_bekle(12345U, 1U, 6U);
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;

    dunya_ariza(&w, k, HNG_ARIZA_COMM);
    tespit_bekle(t0, TESPIT_HB_AZAMI_MS);
    while (iz.devir == 0U)
    {
        TEST_ASSERT_TRUE((w.simdi_ms - t0) < BEKLEME_AZAMI_MS);
        adim();
    }
    printf("dolu filo: devir %lu ms sonra (robot bekleniyordu)\n", (unsigned long)iz.devir_sure_ms);
    TEST_ASSERT_EQUAL_UINT32(iz.devir_sure_ms, ozet().son_devir_ms);
    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);
    (void)onarim_bekle(k, t0, BEKLEME_AZAMI_MS);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_KENDI, w.davranis[k].onaran);
    TEST_ASSERT_TRUE(ozet().robot_donen >= 1U);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* Kalici COMM: iki toparlama denemesi basarisiz, robot sessiz kalir;
 * servis robotlari 12 s sessizligi duyar, biri gelip onarir. */
static void test_kalici_comm_servis(void)
{
    uint8_t const k = aday_bekle(12345U, 1U, 2U);
    uint16_t const sip = w.davranis[k].is.siparis;
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    uint32_t sure;

    dunya_ariza(&w, k, (uint8_t)(HNG_ARIZA_COMM | HNG_ARIZA_KALICI));
    tespit_bekle(t0, TESPIT_HB_AZAMI_MS);
    devir_bekle();
    donen0 = ozet().robot_donen;
    sure = onarim_bekle(k, t0, 180000U);
    printf("kalici COMM: servis robotu %lu ms sonra onardi\n", (unsigned long)sure);
    TEST_ASSERT_TRUE(sure >= (DV_SV_SESSIZ_MS + DV_SERVIS_DIGER_MS));
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_SERVIS, w.davranis[k].onaran);
    TEST_ASSERT_EQUAL_UINT32(0U, w.davranis[k].sayac.toparlama);
    TEST_ASSERT_EQUAL_UINT32(1U, servis_toplam(0U));
    TEST_ASSERT_EQUAL_UINT32(1U, servis_toplam(1U));
    zombi_denetle(k, donen0);
    siparis_bitene_kadar(sip);
    TEST_ASSERT_EQUAL_UINT32(1U, iz.bitti);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* Kalici TAKILI: watchdog iki kez kurtaramaz, robot FAULT'a gecip rapor
 * eder; servis robotu onarir. */
static void test_kalici_takili_servis(void)
{
    uint8_t const k = aday_bekle(1U, 1U, 2U);
    uint32_t const t0 = w.simdi_ms;
    uint32_t donen0;
    uint32_t sure;

    dunya_ariza(&w, k, (uint8_t)(HNG_ARIZA_TAKILI | HNG_ARIZA_KALICI));
    tespit_bekle(t0, DSP_KIRA_MS + DSP_PERIYOT_MS);
    TEST_ASSERT_EQUAL_UINT8(DSP_TESPIT_KIRA, iz.tespit_turu);
    while ((w.simdi_ms - t0) < ((DV_TOPARLA_DENEME * DV_TAKILI_TOPARLA_MS) + KIN_ADIM_MS))
    {
        adim();
    }
    TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_FAULT, w.robotlar[k].state);
    TEST_ASSERT_EQUAL_UINT8(HNG_ARIZA_TAKILI, w.robotlar[k].fault_code);
    TEST_ASSERT_TRUE(iz.ariza_raporu >= 1U);
    donen0 = ozet().robot_donen;
    sure = onarim_bekle(k, t0, 180000U);
    printf("kalici TAKILI: servis robotu %lu ms sonra onardi\n", (unsigned long)sure);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_SERVIS, w.davranis[k].onaran);
    TEST_ASSERT_EQUAL_UINT32(1U, servis_toplam(1U));
    zombi_denetle(k, donen0);
    servisler_evde_bekle();
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
}

/* Iki robot ayni anda bozulur: iki ayri servis robotu ustlenir (ayni
 * talebe iki robot gitmez), ikisi de onarilir. */
static void test_iki_ariza_iki_servis(void)
{
    uint8_t const k = aday_bekle(4242U, 1U, 2U);
    uint8_t k2 = 0xFFU;
    uint32_t const t0 = w.simdi_ms;
    uint8_t s;

    for (s = 0U; (s < w.adet) && (k2 == 0xFFU); s++)
    {
        if ((s != k) && (w.robotlar[s].type != HNG_ROBOT_SERVIS) &&
            (davranis_sabit(w.robotlar[s].type) == 0U))
        {
            k2 = s;
        }
    }
    TEST_ASSERT_NOT_EQUAL(0xFFU, k2);
    dunya_ariza(&w, k, HNG_ARIZA_MOTOR);
    dunya_ariza(&w, k2, HNG_ARIZA_BATARYA);
    (void)onarim_bekle(k, t0, 240000U);
    (void)onarim_bekle(k2, t0, 240000U);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_SERVIS, w.davranis[k].onaran);
    TEST_ASSERT_EQUAL_UINT8(HNG_ONARIM_SERVIS, w.davranis[k2].onaran);
    TEST_ASSERT_EQUAL_UINT32(2U, servis_toplam(1U));
    for (s = 0U; s < w.adet; s++)
    {
        TEST_ASSERT_TRUE(w.davranis[s].sayac.servis_onarim <= 1U);   /* iki ayri robot */
    }
    servisler_evde_bekle();
    TEST_ASSERT_EQUAL_UINT32(0U, iz.tutarsiz);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.carpisma);
    TEST_ASSERT_EQUAL_UINT32(0U, iz.servis_isli);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_comm_urun_tasirken);
    RUN_TEST(test_motor_hemen_onarim);
    RUN_TEST(test_motor_servis);
    RUN_TEST(test_takili_kira);
    RUN_TEST(test_batarya);
    RUN_TEST(test_kisa_kesinti_devir_yok);
    RUN_TEST(test_urun_alinmadan_ariza);
    RUN_TEST(test_dolu_filoda_bekler);
    RUN_TEST(test_kalici_comm_servis);
    RUN_TEST(test_kalici_takili_servis);
    RUN_TEST(test_iki_ariza_iki_servis);
    return UNITY_END();
}
