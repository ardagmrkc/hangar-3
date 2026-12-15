/*
 * regmap.c - Modbus register haritasi (ICD)
 *
 * Tek kaynak regmap.h'dir; bu dosya adresleri degerlere cevirir. Butun
 * donguler adet ile sinirlidir (FC03/04 en fazla 125).
 */
#include "regmap.h"

#include <stddef.h>
#include <string.h>

typedef struct
{
    uint16_t taban;
    uint16_t boy;
} blok_t;

/* Input register bloklari. Sonraki fazlarin bloklari (fault kaydi, zamanlama
 * tablosu, guvenli yanit) simdiden okunabilir ve 0 doner: GUI'nin yoklama
 * plani ilk gunden son haliyle calisir. */
static const blok_t input_bloklari[] =
{
    { REG_IN_FW_VERSION,    REG_IN_SISTEM_BOYU },
    { REG_IN_ROBOT_TABAN,   REG_IN_ROBOT_BOYU },
    { REG_IN_FAULT_RECORD,  REG_IN_FAULT_RECORD_BOYU },
    { REG_IN_GUVENLIK_TABAN, REG_IN_GUVENLIK_BOYU },
    { REG_IN_TIMING_TABLE,  REG_IN_TIMING_TABLE_BOYU },
    { REG_IN_DSP_TABAN,     REG_IN_DSP_BOYU },
    { REG_IN_SIPARIS_TABAN, REG_IN_SIPARIS_BOYU },
    { REG_IN_URUN_TABAN,    REG_IN_URUN_BOYU },
    { REG_IN_IS_TABAN,      REG_IN_IS_BOYU },
    { REG_IN_DEVIR_TABAN,   REG_IN_DEVIR_BOYU },
    { REG_IN_SECURE_RESP,   REG_IN_SECURE_RESP_BOYU },
    { REG_IN_SECURE_STAT,   REG_IN_SECURE_STAT_BOYU },
    { REG_IN_KRIPTO_OLCUM,  REG_IN_KRIPTO_OLCUM_BOYU }
};

#define INPUT_BLOK_SAYISI   (sizeof(input_bloklari) / sizeof(input_bloklari[0]))

/* Holding bloklari: ayarlar 0-3, siparis komutu 10-12 (F4), sistem komutu
 * 20-22 (F5), guvenli posta kutusu 1000-1070 (F7). */
static const blok_t holding_bloklari[] =
{
    { REG_HR_TELEM_PERIOD_MS, REG_HR_SAYISI },
    { REG_HR_ORDER_SKU,       REG_HR_SIPARIS_SAYISI },
    { REG_HR_SYS_KOMUT,       REG_HR_SYS_SAYISI },
    { REG_HR_SECURE_REQ,      REG_HR_SECURE_REQ_BOYU }
};

#define HOLDING_BLOK_SAYISI (sizeof(holding_bloklari) / sizeof(holding_bloklari[0]))

#define DOYMA16             0xFFFFU
#define MS_SANIYE           1000U

/* [adres, adres+adet) blogun icinde mi? 32 bitte hesaplanir, tasma olmaz. */
static int aralik_icinde(uint16_t adres, uint16_t adet, uint16_t taban, uint16_t boy)
{
    uint32_t const bas = adres;
    uint32_t const son = (uint32_t)adres + (uint32_t)adet;

    return ((adet > 0U) && (bas >= taban) && (son <= ((uint32_t)taban + (uint32_t)boy))) ? 1 : 0;
}

static uint16_t ust16(uint32_t deger)
{
    return (uint16_t)(deger >> 16U);
}

static uint16_t alt16(uint32_t deger)
{
    return (uint16_t)(deger & 0xFFFFU);
}

static uint16_t bayt_cifti(uint8_t ust, uint8_t alt)
{
    return (uint16_t)(((uint16_t)ust << 8U) | (uint16_t)alt);
}

/* 32 bit sayac -> 16 bit register, 0xFFFF'te doyar. */
static uint16_t doymali16(uint32_t deger)
{
    return (deger > DOYMA16) ? (uint16_t)DOYMA16 : (uint16_t)deger;
}

static int holding_araliginda(uint16_t adres, uint16_t adet)
{
    int icinde = 0;
    size_t b;

    for (b = 0U; (b < HOLDING_BLOK_SAYISI) && (icinde == 0); b++)
    {
        icinde = aralik_icinde(adres, adet, holding_bloklari[b].taban, holding_bloklari[b].boy);
    }
    return icinde;
}

void regmap_ayarlar_varsayilan(regmap_ayarlar_t *a)
{
    if (a != NULL)
    {
        a->telem_periyot_ms = REG_TELEM_PERIYOT_VARSAYILAN;
        a->log_seviyesi = HNG_LOG_INFO;
        a->rng_tohumu = 0U;
        a->estop_istendi = 0U;
        a->telemetri_acik = 1U;     /* F3: acilista yayin (dokuman deney 5) */
        a->log_akisi_acik = 1U;     /* F5: acilista log akisi (UDP 5003) */
        a->otomatik_stok = 1U;      /* F4: stok bitince kapiya urun gelir */
        a->siparis_sku = 0U;
        a->siparis_km = REG_KM_VARSAYILAN;
        a->komut = 0U;
        a->sys_komut = SYS_KOMUT_YOK;
        a->sys_arg1 = 0U;
        a->sys_arg2 = 0U;
        a->enjeksiyon_izinli = 0U;
        a->robot_ariza_izinli = 0U;
    }
}

void regmap_robot_kodla(const robot_t *r, uint16_t etkin_yetenek, uint16_t hb_yasi_ms,
                        uint16_t blok[REG_ROBOT_BLOK_BOYU])
{
    uint32_t const x = (uint32_t)r->pos.x_mm;
    uint32_t const y = (uint32_t)r->pos.y_mm;
    uint32_t const z = (uint32_t)r->pos.z_mm;

    blok[REG_ROBOT_ID_TIP] = bayt_cifti(r->id, r->type);
    blok[REG_ROBOT_DEPO_DURUM] = bayt_cifti(r->depot, r->state);
    blok[REG_ROBOT_CAPS] = r->caps;
    blok[REG_ROBOT_EFF_CAPS] = etkin_yetenek;
    blok[REG_ROBOT_X] = ust16(x);
    blok[REG_ROBOT_X + 1U] = alt16(x);
    blok[REG_ROBOT_Y] = ust16(y);
    blok[REG_ROBOT_Y + 1U] = alt16(y);
    blok[REG_ROBOT_Z] = ust16(z);
    blok[REG_ROBOT_Z + 1U] = alt16(z);
    blok[REG_ROBOT_BATARYA_ARIZA] = bayt_cifti(r->battery_pct, r->fault_code);
    blok[REG_ROBOT_JOB_ID] = r->job_id;
    blok[REG_ROBOT_JOB_EPOCH] = r->job_epoch;
    blok[REG_ROBOT_HB_YASI] = hb_yasi_ms;
    blok[REG_ROBOT_URUN] = r->pkg_id;
    blok[REG_ROBOT_HEDEF] = r->hedef_dugum;
}

static void dsp_kodla(uint16_t d[REG_IN_DSP_BOYU], const dsp_ozet_t *o, const env_ozet_t *e,
                      const regmap_f4_ek_t *ek)
{
    uint32_t i;

    (void)memset(d, 0, REG_IN_DSP_BOYU * sizeof(uint16_t));
    if (o != NULL)
    {
        d[REG_DSP_SIP_ALINAN] = doymali16(o->siparis_alinan);
        d[REG_DSP_SIP_TESLIM] = doymali16(o->siparis_teslim);
        d[REG_DSP_SIP_BASARISIZ] = doymali16(o->siparis_basarisiz);
        d[REG_DSP_SIP_RED] = doymali16(o->siparis_reddedilen);
        d[REG_DSP_TESLIM_ARDA] = doymali16(o->teslim_arda);
        d[REG_DSP_TESLIM_BASKA] = doymali16(o->teslim_baska);
        d[REG_DSP_AKTIF_SIPARIS] = o->aktif_siparis;
        d[REG_DSP_ATAMA] = doymali16(o->atama);
        d[REG_DSP_TEKRAR] = doymali16(o->yeniden_gonderim);
        d[REG_DSP_GONDERIM_DUSEN] = doymali16(o->gonderim_dusen);
        d[REG_DSP_ALARM] = doymali16(o->alarm);
        d[REG_DSP_GIRIS_KOMUT] = doymali16(o->urun_girisi);
        d[REG_DSP_GIRIS_OTO] = doymali16(o->oto_giris);
        d[REG_DSP_EN_UZUN_BEKLEME_S] = doymali16(o->en_uzun_bekleme_ms / MS_SANIYE);
        d[REG_DSP_YASLANMA] = doymali16(o->yaslanma);
        d[REG_DSP_EN_UZUN_HAZMAT_S] = doymali16(o->en_uzun_hazmat_bekleme_ms / MS_SANIYE);
        d[REG_DSP_KOMUT_SAYACI] = o->komut_sayaci;
        d[REG_DSP_SON_SIPARIS] = o->son_siparis_id;
        d[REG_DSP_SON_SONUC] = o->son_komut_sonucu;
        d[REG_DSP_OTOMATIK_STOK] = o->otomatik_stok;
    }
    if (e != NULL)
    {
        d[REG_DSP_URUN_AKTIF] = e->aktif;
        d[REG_DSP_URUN_RAFTA] = e->rafta;
        d[REG_DSP_URUN_TASINAN] = e->tasinan;
        d[REG_DSP_URUN_KONTROLDE] = e->kontrolde;
        d[REG_DSP_URUN_RAMPADA] = e->rampada;
        d[REG_DSP_URUN_GIRISTE] = e->giriste;
        d[REG_DSP_K_DOLU] = e->k_dolu;
        d[REG_DSP_ENV_TUTARLI] = e->tutarli;
        d[REG_DSP_URUN_GELEN] = doymali16(e->sayac.gelen);
        d[REG_DSP_URUN_IADE] = doymali16(e->sayac.iade);
        d[REG_DSP_BOZUK_BILDIRIM] = doymali16(e->sayac.bozuk_bildirim);
        for (i = 0U; i < ENV_SKU_SAYISI; i++)
        {
            d[REG_DSP_STOK + i] = e->mevcut[i];
        }
    }
    if (ek != NULL)
    {
        d[REG_DSP_KOMUT_DUSEN] = doymali16(ek->komut_dusen);
        d[REG_DSP_RAMPA_BOS] = doymali16(ek->rampa_bos);
        for (i = 0U; i < HNG_DEPO_SAYISI; i++)
        {
            d[REG_DSP_SARJ_BOS_A + i] = doymali16(ek->sarj_bos[i]);
        }
        d[REG_DSP_KILIT_ZAMAN_ASIMI] = doymali16(ek->kilit_zaman_asimi);
        d[REG_DSP_KILIT_SIRA_IHLALI] = doymali16(ek->kilit_sira_ihlali);
        d[REG_DSP_KAYNAK_RED] = doymali16(ek->kaynak_red);
        d[REG_DSP_FENCING_RED] = doymali16(ek->fencing_red);
        d[REG_DSP_REZ_ENGELLENEN] = doymali16(ek->rez_engellenen);
        d[REG_DSP_ASKIYA] = doymali16(ek->askiya);
    }
}

static void siparis_kodla(uint16_t d[REG_IN_SIPARIS_BOYU], const is_tablosu_t *t, uint32_t simdi_ms)
{
    uint32_t i;

    (void)memset(d, 0, REG_IN_SIPARIS_BOYU * sizeof(uint16_t));
    for (i = 0U; (t != NULL) && (i < SIP_AZAMI); i++)
    {
        siparis_t const *s = &t->siparisler[i];
        uint16_t *b = &d[i * REG_SIPARIS_BLOK_BOYU];

        if (s->id != 0U)
        {
            uint32_t const bitti = ((s->durum == SIP_TESLIM_EDILDI) || (s->durum == SIP_BASARISIZ)) ? 1U : 0U;
            uint32_t const son = (bitti != 0U) ? s->t_bitti_ms : simdi_ms;

            b[REG_SIPARIS_ID] = s->id;
            b[REG_SIPARIS_SKU_DURUM] = bayt_cifti(s->sku, s->durum);
            b[REG_SIPARIS_ADIM_NEDEN] = bayt_cifti(s->adim, s->neden);
            b[REG_SIPARIS_KM] = s->km;
            b[REG_SIPARIS_URUN] = s->urun_id;
            b[REG_SIPARIS_KARGO_HASAR] = bayt_cifti(s->kargo, s->hasar_sayisi);
            b[REG_SIPARIS_SURE_S] = doymali16((son - s->t_alindi_ms) / MS_SANIYE);
        }
    }
}

static void urun_kodla(uint16_t d[REG_IN_URUN_BOYU], const urun_t urunler[ENV_URUN_AZAMI])
{
    uint32_t i;

    (void)memset(d, 0, REG_IN_URUN_BOYU * sizeof(uint16_t));
    for (i = 0U; (urunler != NULL) && (i < ENV_URUN_AZAMI); i++)
    {
        urun_t const *u = &urunler[i];
        uint16_t *b = &d[i * REG_URUN_BLOK_BOYU];

        if (u->id != 0U)
        {
            b[REG_URUN_ID] = u->id;
            b[REG_URUN_SKU_DURUM] = bayt_cifti(u->sku, u->durum);
            b[REG_URUN_DUGUM] = u->dugum;
            b[REG_URUN_BAYRAK_TUTAN] = bayt_cifti((uint8_t)(u->bayrak & REG_URUN_GORUNUR_BAYRAK), u->tutan);
        }
    }
}

static void is_kodla(uint16_t d[REG_IN_IS_BOYU], const is_tablosu_t *t, uint32_t simdi_ms)
{
    uint32_t i;
    uint16_t n = 0U;

    (void)memset(d, 0, REG_IN_IS_BOYU * sizeof(uint16_t));
    for (i = 0U; (t != NULL) && (i < IS_AZAMI); i++)
    {
        is_t const *j = &t->isler[i];

        if ((j->id != 0U) && (j->durum != IS_BOS))
        {
            uint16_t *b = &d[1U + ((uint32_t)n * REG_IS_BLOK_BOYU)];

            b[REG_IS_ID] = j->id;
            b[REG_IS_TUR_DURUM] = bayt_cifti(j->tur, j->durum);
            b[REG_IS_SAHIP_ONCELIK] = bayt_cifti(j->sahip,
                (uint8_t)((((uint32_t)j->oncelik & REG_IS_ONCELIK_MASKE) << REG_IS_ONCELIK_KAYMA) |
                          ((uint32_t)j->etkin_oncelik & REG_IS_ONCELIK_MASKE)));
            b[REG_IS_SIPARIS] = j->siparis_id;
            b[REG_IS_URUN] = j->urun_id;
            b[REG_IS_YAS_S] = doymali16((simdi_ms - j->t_olusma_ms) / MS_SANIYE);
            n++;
        }
    }
    d[0] = n;
}

/* F6 devir blogu (1600-1631). */
static void devir_kodla(uint16_t d[REG_IN_DEVIR_BOYU], const dsp_ozet_t *o,
                        const regmap_f4_ek_t *ek)
{
    uint32_t k;

    (void)memset(d, 0, REG_IN_DEVIR_BOYU * sizeof(uint16_t));
    if (o != NULL)
    {
        d[REG_DV_ROBOT_ARIZA] = doymali16(o->robot_ariza);
        d[REG_DV_KIRA_DOLDU] = doymali16(o->kira_doldu);
        d[REG_DV_DEVIR] = doymali16(o->devir);
        d[REG_DV_KURTARMA] = doymali16(o->kurtarma);
        d[REG_DV_DEVIR_TAMAM] = doymali16(o->devir_tamam);
        d[REG_DV_DEVIR_BASARISIZ] = doymali16(o->devir_basarisiz);
        d[REG_DV_ROBOT_DONEN] = doymali16(o->robot_donen);
        d[REG_DV_SON_DEVIR_MS] = doymali16(o->son_devir_ms);
        d[REG_DV_EN_UZUN_DEVIR_MS] = doymali16(o->en_uzun_devir_ms);
        d[REG_DV_ARIZALI_MASKE] = o->arizali_maske;
        for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
        {
            d[REG_DV_ROBOT + k] = (uint16_t)(((uint16_t)o->ariza_tespit[k] << 8U) | o->ariza_kod[k]);
        }
    }
    if (ek != NULL)
    {
        d[REG_DV_STALE] = doymali16(ek->fencing_red);
        d[REG_DV_ARIZA_IZINLI] = ek->robot_ariza_izinli;
        d[REG_DV_KENDI_TOPARLAMA] = doymali16(ek->kendi_toparlama);
        d[REG_DV_SERVIS_USTLENME] = doymali16(ek->servis_ustlenme);
        d[REG_DV_SERVIS_ONARIM] = doymali16(ek->servis_onarim);
        d[REG_DV_EN_UZUN_SERVIS_DS] = doymali16(ek->en_uzun_servis_ms / 100U);
    }
}

void regmap_f4_kodla(regmap_goruntu_t *g, const dsp_ozet_t *o, const is_tablosu_t *t,
                     const urun_t urunler[ENV_URUN_AZAMI], const env_ozet_t *e,
                     const regmap_f4_ek_t *ek, uint32_t simdi_ms)
{
    if (g != NULL)
    {
        if (o != NULL)
        {
            g->aktif_is = o->aktif_is;
            g->bekleyen_is = o->bekleyen_is;
        }
        dsp_kodla(g->dsp, o, e, ek);
        siparis_kodla(g->siparis, t, simdi_ms);
        urun_kodla(g->urun, urunler);
        is_kodla(g->isler, t, simdi_ms);
        devir_kodla(g->devir, o, ek);
    }
}

/* Zamanlama tablosu duzeni sinif sayisiyla tutarli (ofsetler ICD'de sabit). */
_Static_assert(REG_ZT_IS_SAYISI == (WCET_SINIF_SAYISI * REG_ZT_SATIR_BOYU), "satirlar is sayisina bitisik");
_Static_assert(REG_ZT_YIGIN == (REG_ZT_IS_SAYISI + (2U * WCET_SINIF_SAYISI)), "is sayisi 32 bit");
_Static_assert(REG_ZT_SURE_S == (REG_ZT_YIGIN + WCET_SINIF_SAYISI), "yigin sinif basina");
_Static_assert(REG_ZT_PLAN_PARAM < REG_IN_TIMING_TABLE_BOYU, "tablo tek blok");
_Static_assert(REG_IN_TIMING_TABLE_BOYU <= 125U, "tek FC04 okumasi");

void regmap_zamanlama_kodla(uint16_t d[REG_IN_TIMING_TABLE_BOYU], const wcet_ozet_t *o)
{
    uint32_t s;

    (void)memset(d, 0, REG_IN_TIMING_TABLE_BOYU * sizeof(uint16_t));
    for (s = 0U; (o != NULL) && (s < WCET_SINIF_SAYISI); s++)
    {
        wcet_sinif_ozet_t const *const z = &o->sinif[s];
        uint16_t *const b = &d[s * REG_ZT_SATIR_BOYU];

        b[REG_ZT_C_MAX] = doymali16(z->c_max_us);
        b[REG_ZT_R_MAX] = ust16(z->r_max_us);
        b[REG_ZT_R_MAX + 1U] = alt16(z->r_max_us);
        b[REG_ZT_KACIRMA] = z->kacirma;
        b[REG_ZT_ASIM] = z->asim;
        d[REG_ZT_IS_SAYISI + (2U * s)] = ust16(z->is_sayisi);
        d[REG_ZT_IS_SAYISI + (2U * s) + 1U] = alt16(z->is_sayisi);
        d[REG_ZT_YIGIN + s] = z->en_az_yigin;
    }
    if (o != NULL)
    {
        d[REG_ZT_SURE_S] = doymali16(o->sure_s);
        d[REG_ZT_CPU_MAX] = o->cpu_max_binde;
        d[REG_ZT_SIFIRLAMA] = o->sifirlama;
        d[REG_ZT_SOGUK] = o->soguk;
        d[REG_ZT_BFS_MAX] = doymali16(o->plan.bfs_max_us);
        d[REG_ZT_IS_BFS_MAX] = o->plan.is_bfs_max;
        d[REG_ZT_BFS_CAGRI] = ust16(o->plan.bfs_cagri);
        d[REG_ZT_BFS_CAGRI + 1U] = alt16(o->plan.bfs_cagri);
        d[REG_ZT_PLAN_SUNULAN] = ust16(o->plan.sunulan);
        d[REG_ZT_PLAN_SUNULAN + 1U] = alt16(o->plan.sunulan);
        d[REG_ZT_PLAN_BEKLEME_MAX] = doymali16(o->plan.bekleme_max_us);
        d[REG_ZT_PLAN_BIRIKME_MAX] = o->plan.birikme_max;
        d[REG_ZT_PLAN_BAYAT] = o->plan.bayat;
        d[REG_ZT_PLAN_YOLSUZ] = o->plan.yolsuz;
        d[REG_ZT_PLAN_GEC] = o->plan.gec;
        d[REG_ZT_PLAN_PARAM] = (uint16_t)(((uint32_t)o->plan.t_ms << 8U) | o->plan.parti);
    }
}

/* F4 / F5 dizi bloklarindan tek register; blokta degilse 0. */
static uint16_t f4_registeri(const regmap_goruntu_t *g, uint16_t a)
{
    uint16_t d = 0U;

    if ((a >= REG_IN_DSP_TABAN) && (a < (REG_IN_DSP_TABAN + REG_IN_DSP_BOYU)))
    {
        d = g->dsp[a - REG_IN_DSP_TABAN];
    }
    else if ((a >= REG_IN_SIPARIS_TABAN) && (a < (REG_IN_SIPARIS_TABAN + REG_IN_SIPARIS_BOYU)))
    {
        d = g->siparis[a - REG_IN_SIPARIS_TABAN];
    }
    else if ((a >= REG_IN_URUN_TABAN) && (a < (REG_IN_URUN_TABAN + REG_IN_URUN_BOYU)))
    {
        d = g->urun[a - REG_IN_URUN_TABAN];
    }
    else if ((a >= REG_IN_IS_TABAN) && (a < (REG_IN_IS_TABAN + REG_IN_IS_BOYU)))
    {
        d = g->isler[a - REG_IN_IS_TABAN];
    }
    else if ((a >= REG_IN_FAULT_RECORD) && (a < (REG_IN_FAULT_RECORD + REG_IN_FAULT_RECORD_BOYU)))
    {
        d = g->fault[a - REG_IN_FAULT_RECORD];
    }
    else if ((a >= REG_IN_GUVENLIK_TABAN) && (a < (REG_IN_GUVENLIK_TABAN + REG_IN_GUVENLIK_BOYU)))
    {
        d = g->guvenlik[a - REG_IN_GUVENLIK_TABAN];
    }
    else if ((a >= REG_IN_DEVIR_TABAN) && (a < (REG_IN_DEVIR_TABAN + REG_IN_DEVIR_BOYU)))
    {
        d = g->devir[a - REG_IN_DEVIR_TABAN];
    }
    else if ((a >= REG_IN_SECURE_RESP) && (a < (REG_IN_SECURE_RESP + REG_IN_SECURE_RESP_BOYU)))
    {
        d = g->guvenli_yanit[a - REG_IN_SECURE_RESP];
    }
    else if ((a >= REG_IN_SECURE_STAT) && (a < (REG_IN_SECURE_STAT + REG_IN_SECURE_STAT_BOYU)))
    {
        d = g->guvenli_sayac[a - REG_IN_SECURE_STAT];
    }
    else if ((a >= REG_IN_KRIPTO_OLCUM) && (a < (REG_IN_KRIPTO_OLCUM + REG_IN_KRIPTO_OLCUM_BOYU)))
    {
        d = g->kripto_olcum[a - REG_IN_KRIPTO_OLCUM];
    }
    else if ((a >= REG_IN_TIMING_TABLE) && (a < (REG_IN_TIMING_TABLE + REG_IN_TIMING_TABLE_BOYU)))
    {
        d = g->zamanlama[a - REG_IN_TIMING_TABLE];
    }
    else
    {
        /* blok disi: cagiran blok tablosunu denetledi */
    }
    return d;
}

/* Sistem blogundaki (0-21) tek bir register. */
static uint16_t sistem_registeri(const regmap_goruntu_t *g, uint16_t adres)
{
    uint16_t d;

    switch (adres)
    {
    case REG_IN_FW_VERSION:             d = REG_FW_SURUMU; break;
    case REG_IN_SYSTEM_STATE:           d = g->sistem_durumu; break;
    case REG_IN_UPTIME_S:               d = ust16(g->calisma_s); break;
    case REG_IN_UPTIME_S + 1U:          d = alt16(g->calisma_s); break;
    case REG_IN_ROBOT_COUNT:            d = g->robot_sayisi; break;
    case REG_IN_DEPOT_MODE_A:           d = g->depo_modu[0]; break;
    case REG_IN_DEPOT_MODE_A + 1U:      d = g->depo_modu[1]; break;
    case REG_IN_DEPOT_MODE_A + 2U:      d = g->depo_modu[2]; break;
    case REG_IN_CPU_LOAD_PERMILLE:      d = g->cpu_yuku_binde; break;
    case REG_IN_ACTIVE_JOBS:            d = g->aktif_is; break;
    case REG_IN_PENDING_JOBS:           d = g->bekleyen_is; break;
    case REG_IN_LOG_DROPS:              d = g->log_kaybi; break;
    case REG_IN_NET_POLICED_DROPS:      d = g->polis_kaybi; break;
    case REG_IN_MIN_FREE_NET_BUFFERS:   d = g->min_bos_tampon; break;
    case REG_IN_SESSION_ID:             d = g->oturum[0]; break;
    case REG_IN_SESSION_ID + 1U:        d = g->oturum[1]; break;
    case REG_IN_SESSION_ID + 2U:        d = g->oturum[2]; break;
    case REG_IN_SESSION_ID + 3U:        d = g->oturum[3]; break;
    case REG_IN_LAST_RESET_CAUSE:       d = g->son_reset; break;
    case REG_IN_BUILD_HASH:             d = ust16(g->surum_ozeti); break;
    case REG_IN_BUILD_HASH + 1U:        d = alt16(g->surum_ozeti); break;
    default:                            d = 0U; break;     /* 19: yedek */
    }
    return d;
}

reg_sonuc_t regmap_input_oku(const regmap_goruntu_t *g, uint16_t adres, uint16_t adet,
                             uint16_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;
    size_t b;

    for (b = 0U; b < INPUT_BLOK_SAYISI; b++)
    {
        if (aralik_icinde(adres, adet, input_bloklari[b].taban, input_bloklari[b].boy) != 0)
        {
            sonuc = REG_TAMAM;
            break;
        }
    }

    if ((sonuc == REG_TAMAM) && (g != NULL) && (cikis != NULL))
    {
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            uint16_t const a = (uint16_t)(adres + i);
            uint16_t d = 0U;

            if (a < REG_IN_SISTEM_BOYU)
            {
                d = sistem_registeri(g, a);
            }
            else if ((a >= REG_IN_ROBOT_TABAN) && (a < (REG_IN_ROBOT_TABAN + REG_IN_ROBOT_BOYU)))
            {
                uint16_t const k = (uint16_t)((a - REG_IN_ROBOT_TABAN) / REG_ROBOT_BLOK_BOYU);
                uint16_t const ofs = (uint16_t)((a - REG_IN_ROBOT_TABAN) % REG_ROBOT_BLOK_BOYU);

                /* Filoda olmayan robotun blogu sifirdir (id 0 = bos). */
                if (k < g->robot_sayisi)
                {
                    uint16_t blok[REG_ROBOT_BLOK_BOYU];

                    regmap_robot_kodla(&g->robotlar[k], g->etkin_yetenek[k], g->hb_yasi_ms[k], blok);
                    d = blok[ofs];
                }
            }
            else
            {
                d = f4_registeri(g, a);
            }
            cikis[i] = d;
        }
    }
    else if (sonuc == REG_TAMAM)
    {
        sonuc = REG_HATA_ADRES;     /* NULL parametre: guvenli tarafta kal */
    }
    else
    {
        /* adres hatasi: cikisa dokunulmaz */
    }

    return sonuc;
}

reg_sonuc_t regmap_holding_oku(const regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               uint16_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (cikis != NULL) && (holding_araliginda(adres, adet) != 0))
    {
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            uint16_t d;

            switch ((uint16_t)(adres + i))
            {
            case REG_HR_TELEM_PERIOD_MS:    d = a->telem_periyot_ms; break;
            case REG_HR_LOG_LEVEL:          d = a->log_seviyesi; break;
            case REG_HR_RNG_SEED:           d = ust16(a->rng_tohumu); break;
            case REG_HR_RNG_SEED + 1U:      d = alt16(a->rng_tohumu); break;
            case REG_HR_ORDER_SKU:          d = a->siparis_sku; break;
            case REG_HR_ORDER_KM:           d = a->siparis_km; break;
            case REG_HR_SYS_ARG1:           d = a->sys_arg1; break;
            case REG_HR_SYS_ARG2:           d = a->sys_arg2; break;
            default:                        d = 0U; break;     /* COMMAND, SYS_KOMUT: tek seferlik; posta kutusu */
            }
            cikis[i] = d;
        }
        sonuc = REG_TAMAM;
    }

    return sonuc;
}

static reg_sonuc_t holding_degeri_gecerli(uint16_t adres, uint16_t deger)
{
    reg_sonuc_t sonuc = REG_TAMAM;

    if (adres == REG_HR_TELEM_PERIOD_MS)
    {
        if ((deger < REG_TELEM_PERIYOT_ASGARI) || (deger > REG_TELEM_PERIYOT_AZAMI))
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (adres == REG_HR_LOG_LEVEL)
    {
        if (deger > HNG_LOG_DEBUG)
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (adres == REG_HR_ORDER_SKU)
    {
        if (deger >= ENV_SKU_SAYISI)
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (adres == REG_HR_ORDER_KM)
    {
        if ((deger == 0U) || (deger > DSP_KM_AZAMI))
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (adres == REG_HR_COMMAND)
    {
        if (deger > DSP_KOMUT_URUN_GETIR)
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (adres == REG_HR_SYS_KOMUT)
    {
        if (deger >= SYS_KOMUT_SAYISI)
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else
    {
        /* RNG_SEED: her deger gecerli */
    }
    return sonuc;
}

/* Sistem komutunun argumanlari birlikte denetlenir. Maskenin kendisi
 * (caps_valid) burada degil Safety'de denetlenir: gecersiz maske NACK ve
 * log uretmelidir. */
static reg_sonuc_t sys_komut_gecerli(const regmap_ayarlar_t *a, uint16_t komut,
                                     uint16_t arg1, uint16_t arg2)
{
    reg_sonuc_t sonuc = REG_TAMAM;

    if (komut == SYS_KOMUT_MOD)
    {
        if ((arg1 >= HNG_DEPO_SAYISI) || (arg2 > HNG_MOD_BAKIM))
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (komut == SYS_KOMUT_CAPS)
    {
        if (arg1 >= HNG_AZAMI_ROBOT)
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (komut == SYS_KOMUT_ENJEKSIYON)
    {
        if ((a->enjeksiyon_izinli == 0U) || (arg1 == ENJ_YOK) || (arg1 >= ENJ_SAYISI))
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else if (komut == SYS_KOMUT_ROBOT_ARIZA)
    {
        /* kalici bayragi yalnizca ariza ile (onarim 0 yalin) */
        uint16_t const kod = (uint16_t)(arg2 & (uint16_t)~(uint16_t)HNG_ARIZA_KALICI);

        if ((a->robot_ariza_izinli == 0U) || (arg1 >= HNG_AZAMI_ROBOT) || (kod >= HNG_ARIZA_SAYISI) ||
            ((kod == HNG_ARIZA_YOK) && (arg2 != HNG_ARIZA_YOK)))
        {
            sonuc = REG_HATA_DEGER;
        }
    }
    else
    {
        /* YOK, KARA_KUTU, ESTOP_KALDIR: arguman yok */
    }
    (void)arg2;
    return sonuc;
}

/* F7: duz Modbus'tan yazilamayan register'lar (posta kutusu dahil). */
static int korumali(uint16_t r)
{
    return ((r == REG_HR_RNG_SEED) || (r == (REG_HR_RNG_SEED + 1U)) ||
            ((r >= REG_HR_ORDER_SKU) && (r < (REG_HR_ORDER_SKU + REG_HR_SIPARIS_SAYISI))) ||
            ((r >= REG_HR_SYS_KOMUT) && (r < (REG_HR_SYS_KOMUT + REG_HR_SYS_SAYISI))) ||
            (r >= REG_HR_SECURE_REQ)) ? 1 : 0;
}

static reg_sonuc_t holding_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris, int guvenli)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (giris != NULL) && (holding_araliginda(adres, adet) != 0))
    {
        uint16_t i;

        uint16_t komut = SYS_KOMUT_YOK;
        uint16_t arg1 = a->sys_arg1;
        uint16_t arg2 = a->sys_arg2;

        sonuc = REG_TAMAM;
        for (i = 0U; i < adet; i++)
        {
            uint16_t const r = (uint16_t)(adres + i);

            if ((korumali(r) != 0) && ((guvenli == 0) || (r >= REG_HR_SECURE_REQ)))
            {
                sonuc = REG_HATA_ADRES;
                break;
            }
            if ((guvenli != 0) && (a->filo_uretimi_izinli == 0U) &&
                ((r == REG_HR_RNG_SEED) || (r == (REG_HR_RNG_SEED + 1U))))
            {
                sonuc = REG_HATA_DEGER;     /* filo yeniden uretimi: debug */
                break;
            }
            if (holding_degeri_gecerli(r, giris[i]) != REG_TAMAM)
            {
                sonuc = REG_HATA_DEGER;
                break;
            }
            if (r == REG_HR_SYS_KOMUT)
            {
                komut = giris[i];
            }
            else if (r == REG_HR_SYS_ARG1)
            {
                arg1 = giris[i];
            }
            else if (r == REG_HR_SYS_ARG2)
            {
                arg2 = giris[i];
            }
            else
            {
                /* diger ayar */
            }
        }
        if ((sonuc == REG_TAMAM) && (sys_komut_gecerli(a, komut, arg1, arg2) != REG_TAMAM))
        {
            sonuc = REG_HATA_DEGER;
        }

        if (sonuc == REG_TAMAM)
        {
            for (i = 0U; i < adet; i++)
            {
                uint16_t const d = giris[i];

                switch ((uint16_t)(adres + i))
                {
                case REG_HR_TELEM_PERIOD_MS:
                    a->telem_periyot_ms = d;
                    break;
                case REG_HR_LOG_LEVEL:
                    a->log_seviyesi = d;
                    break;
                case REG_HR_RNG_SEED:
                    a->rng_tohumu = ((uint32_t)d << 16U) | (a->rng_tohumu & 0xFFFFU);
                    break;
                case REG_HR_RNG_SEED + 1U:
                    a->rng_tohumu = (a->rng_tohumu & 0xFFFF0000U) | (uint32_t)d;
                    break;
                case REG_HR_ORDER_SKU:
                    a->siparis_sku = (uint8_t)d;
                    break;
                case REG_HR_ORDER_KM:
                    a->siparis_km = d;
                    break;
                case REG_HR_SYS_KOMUT:
                    a->sys_komut = (uint8_t)d;
                    break;
                case REG_HR_SYS_ARG1:
                    a->sys_arg1 = d;
                    break;
                case REG_HR_SYS_ARG2:
                    a->sys_arg2 = d;
                    break;
                default:    /* COMMAND */
                    a->komut = (uint8_t)d;
                    break;
                }
            }
        }
    }

    return sonuc;
}

reg_sonuc_t regmap_holding_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris)
{
    return holding_yaz(a, adres, adet, giris, 0);
}

reg_sonuc_t regmap_guvenli_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris)
{
    return holding_yaz(a, adres, adet, giris, 1);
}

reg_sonuc_t regmap_coil_oku(const regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                            uint8_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (cikis != NULL) &&
        (aralik_icinde(adres, adet, REG_COIL_ESTOP_ENGAGE, REG_COIL_SAYISI) != 0))
    {
        uint8_t const bitler[REG_COIL_SAYISI] =
        {
            a->estop_istendi, a->telemetri_acik, a->log_akisi_acik, a->otomatik_stok
        };
        uint16_t i;

        for (i = 0U; i < adet; i++)
        {
            cikis[i] = bitler[adres + i];
        }
        sonuc = REG_TAMAM;
    }

    return sonuc;
}

reg_sonuc_t regmap_discrete_oku(const regmap_goruntu_t *g, uint16_t adres, uint16_t adet,
                                uint8_t *cikis)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((g != NULL) && (cikis != NULL) &&
        (aralik_icinde(adres, adet, REG_DI_ESTOP_ACTIVE, REG_DI_SAYISI) != 0))
    {
        uint8_t bitler[REG_DI_SAYISI];
        uint8_t ariza = 0U;
        uint16_t i;
        uint8_t k;

        for (k = 0U; (k < g->robot_sayisi) && (k < HNG_AZAMI_ROBOT); k++)
        {
            if (g->robotlar[k].state == HNG_RDURUM_FAULT)
            {
                ariza = 1U;
            }
        }

        bitler[REG_DI_ESTOP_ACTIVE] = (g->sistem_durumu == HNG_SISTEM_ESTOP) ? 1U : 0U;
        bitler[REG_DI_ANY_FAULT] = ariza;
        bitler[REG_DI_SECURE_SESSION_READY] = (g->guvenli_oturum_hazir != 0U) ? 1U : 0U;
        bitler[REG_DI_LAST_BOOT_WAS_FAULT] = (g->son_acilis_fault != 0U) ? 1U : 0U;

        for (i = 0U; i < adet; i++)
        {
            cikis[i] = bitler[adres + i];
        }
        sonuc = REG_TAMAM;
    }

    return sonuc;
}

reg_sonuc_t regmap_coil_yaz(regmap_ayarlar_t *a, uint16_t adres, uint8_t deger)
{
    reg_sonuc_t sonuc = REG_HATA_ADRES;

    if ((a != NULL) && (adres < REG_COIL_SAYISI))
    {
        sonuc = REG_TAMAM;
        if (deger > 1U)
        {
            sonuc = REG_HATA_DEGER;
        }
        else if (adres == REG_COIL_ESTOP_ENGAGE)
        {
            if (deger == 1U)
            {
                a->estop_istendi = 1U;
            }
            else if (a->estop_istendi != 0U)
            {
                sonuc = REG_HATA_DEGER;     /* kaldirma yalnizca guvenli kanaldan */
            }
            else
            {
                /* zaten kapali: degisiklik yok */
            }
        }
        else if (adres == REG_COIL_TELEMETRY_ENABLE)
        {
            a->telemetri_acik = deger;
        }
        else if (adres == REG_COIL_LOG_STREAM_ENABLE)
        {
            a->log_akisi_acik = deger;
        }
        else
        {
            a->otomatik_stok = deger;
        }
    }

    return sonuc;
}
