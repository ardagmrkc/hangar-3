/*
 * dispatcher.c - Dispatcher cekirdegi
 *
 * Kilit: tur boyunca JobTable (1) tutulur; envanter fonksiyonlari icerde
 * Inventory (3) alir (1 -> 3 sirasina uygun). Rezervasyon (2) alinmaz.
 * Mesajlar ve robot uyarilari kilit icinde hazirlanir, sonra gonderilir.
 *
 * Butun donguler sabit ust sinirlidir: 64 is, 16 siparis, 32 urun, 16 robot.
 */
#include "dispatcher.h"
#include "is_tablosu.h"
#include "envanter.h"
#include "siparis_agaci.h"
#include "harita.h"
#include "rezervasyon.h"
#include "kilit.h"
#include "davranis.h"
#include "bus.h"
#include "bus_router.h"
#include "modlar.h"
#include "log_kayit.h"

#include <stddef.h>
#include <string.h>

_Static_assert(DSP_DEVRIYE_BATARYA <= DV_SARJ_ESIGI,
               "bos tarayici ya devriyeye ya sarja gidebilmeli (arada bekleyen kalmasin)");

#define GIDEN_AZAMI             24U
#define XORSHIFT_SIFIR_YERINE   0x9E3779B9U
#define DSP_TOHUM_KARISTIR      0x27D4EB2FU
#define ALARM_BITI              0x01U
#define RASTGELE_HUCRE_DENEME   64U
#define NADIR_YETENEK           ((uint16_t)(HNG_CAP_HEAVY | HNG_CAP_HAZMAT))
#define NADIR_CEZA              60      /* puan */

static dsp_ozet_t   ozet;
static uint32_t     rng = XORSHIFT_SIFIR_YERINE;
static volatile uint8_t otomatik = 1U;  /* ModbusSrv yazar (tek bayt) */
/* F5: depo modlari; dispatcher_depo_modlari ile (Dispatcher gorevi, turdan
 * once) yazilir, turda okunur. */
static uint8_t depo_modu[HNG_DEPO_SAYISI];
static uint16_t     sira;
static bus_mesaj_t  giden[GIDEN_AZAMI];
static uint8_t      giden_adet;
static uint32_t     son_giris_ms[ENV_SKU_SAYISI];
static uint8_t      giris_oldu[ENV_SKU_SAYISI];
static uint8_t      giris_tikali[ENV_SKU_SAYISI];   /* son denemede kapi/slot dolu */
static urun_t       urunler[ENV_URUN_AZAMI];    /* envanterin kopyasi (tur icinde tazelenir) */
static env_ozet_t   env;
static const robot_t *tur_robot;                /* turun robot kopyasi */
static uint8_t      tur_adet;
static uint8_t      k_sku[ENV_SKU_SAYISI];      /* tablada yeri ayrili siparis urunu */
static uint8_t      k_bu_tur;                   /* bu turda ayrilan tabla yeri */
static uint8_t      giris_acil;                 /* kapi doluyor: kapidan rafa isler once */
static uint8_t      uyarilacak[HNG_AZAMI_ROBOT];    /* isini birakmasi istenen robotlar */
static uint8_t      uyari_adet;

static uint32_t xorshift32(uint32_t *d)
{
    uint32_t x = *d;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *d = x;
    return x;
}

static uint16_t robot_biti(uint8_t id)
{
    uint16_t b = 0U;

    if ((id >= HNG_DUGUM_ROBOT_ILK) && (id <= HNG_DUGUM_ROBOT_SON))
    {
        b = (uint16_t)(1UL << ((uint32_t)id - HNG_DUGUM_ROBOT_ILK));
    }
    return b;
}

/* ---- Is yardimcilari (JobTable tutulurken) ----------------------------- */

static is_t *is_bul(is_tablosu_t *t, uint16_t id)
{
    uint32_t i;
    is_t *j = NULL;

    for (i = 0U; (i < IS_AZAMI) && (j == NULL) && (id != 0U); i++)
    {
        if (t->isler[i].id == id)
        {
            j = &t->isler[i];
        }
    }
    return j;
}

static uint32_t is_suruyor(const is_t *j)
{
    return ((j->durum == IS_ASSIGNED) || (j->durum == IS_IN_PROGRESS)) ? 1U : 0U;
}

/* Atanmayi bekliyor: PENDING ya da askiya alinmis (SUSPENDED). */
static uint32_t is_bekliyor(const is_t *j)
{
    return ((j->durum == IS_PENDING) || (j->durum == IS_SUSPENDED)) ? 1U : 0U;
}

static uint32_t robot_mesgul(const is_tablosu_t *t, uint8_t id)
{
    uint32_t i;
    uint32_t mesgul = 0U;

    for (i = 0U; i < IS_AZAMI; i++)
    {
        if ((t->isler[i].sahip == id) && (is_suruyor(&t->isler[i]) != 0U))
        {
            mesgul = 1U;
        }
    }
    return mesgul;
}

static uint16_t is_yetenegi(uint8_t tur, uint8_t sku)
{
    uint16_t caps;
    sku_t const s = env_sku(sku);

    switch (tur)
    {
    case IS_TUR_INSPECT:
        caps = HNG_CAP_INSPECT;
        break;
    case IS_TUR_LOAD:
        caps = HNG_CAP_LOAD;
        break;
    case IS_TUR_COUNT:
        caps = (uint16_t)(HNG_CAP_MOVE | HNG_CAP_SCAN);
        break;
    default:    /* PICK, TRANSFER, IADE, YERLESTIR: tasima */
        caps = (uint16_t)(HNG_CAP_MOVE | HNG_CAP_CARRY);
        if (s.tehlikeli != 0U)
        {
            caps |= HNG_CAP_HAZMAT;     /* dokuman: tehlikeli urun yalnizca HAZMAT */
        }
        if (s.agirlik_kg > ENV_AGIR_KG)
        {
            caps |= HNG_CAP_HEAVY;      /* dokuman: > 25 kg yalnizca HEAVY */
        }
        break;
    }
    return caps;
}

/* Oncelik (dokuman: 0 tahliye, 1 hazmat, 2 normal siparis, 3 sayim).
 * HAZMAT onceligi tehlikeli urunun siparis tasimalari (PICK, TRANSFER) ve
 * bozuk tehlikeli urunun iadesi (sizinti riski) icindir. Kapidan rafa
 * yerlestirme dokumanda yok (F4 eki): HAZMAT yetenegi ister ama normal
 * onceliklidir; yoksa az sayidaki HAZMAT robotunu stok yerlestirme isleri
 * doldurur ve tehlikeli urun siparisi ayni oncelikte oldugu icin onlari
 * kesemeyip bekler. */
static uint8_t is_onceligi(uint8_t tur, uint8_t sku)
{
    uint8_t o = IS_ONC_NORMAL;

    if (tur == IS_TUR_COUNT)
    {
        o = IS_ONC_SAYIM;
    }
    else if ((tur != IS_TUR_INSPECT) && (tur != IS_TUR_LOAD) && (tur != IS_TUR_YERLESTIR) &&
             (env_sku(sku).tehlikeli != 0U))
    {
        o = IS_ONC_HAZMAT;
    }
    else
    {
        /* normal */
    }
    return o;
}

static is_t *is_olustur(is_tablosu_t *t, uint8_t tur, uint16_t siparis, uint16_t urun,
                        uint8_t sku, dugum_t kaynak, dugum_t hedef, int16_t kz, int16_t hz,
                        uint32_t simdi)
{
    uint32_t i;
    is_t *j = NULL;

    for (i = 0U; (i < IS_AZAMI) && (j == NULL); i++)
    {
        if (t->isler[i].durum == IS_BOS)
        {
            j = &t->isler[i];
        }
    }
    if (j != NULL)
    {
        (void)memset(j, 0, sizeof(*j));
        t->son_is_id++;
        if (t->son_is_id == 0U)
        {
            t->son_is_id = 1U;
        }
        j->id = t->son_is_id;
        j->tur = tur;
        j->oncelik = is_onceligi(tur, sku);
        j->etkin_oncelik = j->oncelik;
        j->req_caps = is_yetenegi(tur, sku);
        j->siparis_id = siparis;
        j->urun_id = urun;
        j->durum = IS_PENDING;
        j->kaynak = kaynak;
        j->hedef = hedef;
        j->kaynak_z = kz;
        j->hedef_z = hz;
        j->t_olusma_ms = simdi;
        j->t_gonderim_ms = simdi;
        if (urun != 0U)
        {
            uint32_t k;

            env_is_yaz(urun, j->id);
            for (k = 0U; k < ENV_URUN_AZAMI; k++)
            {
                if (urunler[k].id == urun)
                {
                    urunler[k].is = j->id;      /* bu turda ikinci is acilmasin */
                }
            }
        }
    }
    return j;
}

static void is_sil(is_t *j)
{
    if (j->urun_id != 0U)
    {
        env_is_yaz(j->urun_id, 0U);
    }
    (void)memset(j, 0, sizeof(*j));
}

static void giden_ekle(const bus_mesaj_t *m)
{
    if (giden_adet < GIDEN_AZAMI)
    {
        giden[giden_adet] = *m;
        giden_adet++;
    }
    else
    {
        ozet.gonderim_dusen++;
    }
}

/* F5 olay katalogu: siparis u16, durum u8, neden u8, sure_s u16. */
static void siparis_bitti_logu(const siparis_t *s, uint32_t simdi)
{
    uint8_t a[LOG_ARG_BOYU];
    uint32_t const sure_s = (simdi - s->t_alindi_ms) / 1000U;

    (void)memset(a, 0, sizeof(a));
    log_arg16(a, 0U, s->id);
    a[2] = s->durum;
    a[3] = s->neden;
    log_arg16(a, 4U, (sure_s > 0xFFFFU) ? 0xFFFFU : (uint16_t)sure_s);
    log_olay(LOG_SRC_DISPATCHER, (s->durum == SIP_BASARISIZ) ? HNG_LOG_WARN : HNG_LOG_INFO,
             EVT_ORDER_DONE, a, 6U);
}

static void atama_mesaji(const is_t *j, uint16_t km)
{
    bus_mesaj_t m;
    bus_gorev_t g;
    uint8_t a[LOG_ARG_BOYU];

    g.is_id = j->id;
    g.epoch = j->epoch;
    g.tur = j->tur;
    g.oncelik = j->oncelik;
    g.urun = j->urun_id;
    g.kaynak = j->kaynak;
    g.hedef = j->hedef;
    g.kaynak_z = j->kaynak_z;
    g.hedef_z = j->hedef_z;
    g.siparis = j->siparis_id;
    g.req_caps = j->req_caps;
    g.km = km;
    bus_gorev_kodla(&m, j->sahip, sira, &g);
    sira++;
    giden_ekle(&m);

    /* is u16, epoch u16, robot u8, tur u8, oncelik u8 */
    (void)memset(a, 0, sizeof(a));
    log_arg16(a, 0U, j->id);
    log_arg16(a, 2U, j->epoch);
    a[4] = j->sahip;
    a[5] = j->tur;
    a[6] = j->oncelik;
    log_olay(LOG_SRC_DISPATCHER, HNG_LOG_INFO, EVT_JOB_ASSIGN, a, 7U);
}

static void durum_mesaji(const siparis_t *s)
{
    bus_mesaj_t m;

    bus_mesaj_baslat(&m, HNG_TIP_ORDER_STATUS, HNG_DUGUM_STM32, HNG_DUGUM_PC, sira);
    sira++;
    bus_ekle16(&m, s->id);
    bus_ekle8(&m, s->durum);
    bus_ekle8(&m, s->adim);
    bus_ekle8(&m, s->neden);
    bus_ekle8(&m, s->kargo);
    bus_ekle16(&m, s->urun_id);
    bus_ekle16(&m, s->is_id);
    bus_ekle8(&m, s->sku);
    giden_ekle(&m);
}

static uint16_t siparis_km(const is_tablosu_t *t, uint16_t siparis)
{
    uint32_t i;
    uint16_t km = 0U;

    for (i = 0U; i < SIP_AZAMI; i++)
    {
        if ((siparis != 0U) && (t->siparisler[i].id == siparis))
        {
            km = t->siparisler[i].km;
        }
    }
    return km;
}

/* ---- Modlar (F5) --------------------------------------------------------- */

/* Robotun efektif yetenegi: caps & caps_override & bulundugu deponun mod
 * maskesi. */
static uint16_t robot_eff(const robot_t *r)
{
    return etkin_yetenek_hesapla(r, depo_modu);
}

/* Isin dokundugu depolar (kaynak, hedef) bu robota isin yeteneklerini
 * veriyor mu. Depo disi hucre (dis halka) kisitlanmaz. */
static uint32_t depolar_izinli(const is_t *j, const robot_t *r)
{
    dugum_t const yer[2] = { j->kaynak, j->hedef };
    uint32_t izin = 1U;
    uint32_t i;

    for (i = 0U; i < 2U; i++)
    {
        uint8_t const d = (yer[i] != (dugum_t)HRT_YOK) ? harita_depo(yer[i]) : HNG_DEPO_SAYISI;

        if ((d < HNG_DEPO_SAYISI) &&
            ((mod_maskesi(depo_modu[d], r->caps) & j->req_caps) != j->req_caps))
        {
            izin = 0U;
        }
    }
    return izin;
}

/* ---- Siparisler --------------------------------------------------------- */

static void siparis_basarisiz(siparis_t *s, uint8_t neden, uint32_t simdi)
{
    if (s->urun_id != 0U)
    {
        env_k_birak(s->urun_id);
        env_siparis_birak(s->urun_id);
    }
    s->durum = SIP_BASARISIZ;
    s->neden = neden;
    s->is_id = 0U;
    s->t_bitti_ms = simdi;
    ozet.siparis_basarisiz++;
    siparis_bitti_logu(s, simdi);
    durum_mesaji(s);
}

/* Robot isi basaramadi (urunu almadan once). Tekrar denenir; LOAD disinda
 * DSP_DENEME_AZAMI'dan sonra vazgecilir. */
static void is_basarisiz(is_t *j, siparis_t *s, uint32_t simdi)
{
    urun_t u;

    if (j->sonuc == IS_SONUC_MOD)
    {
        /* F5: mod / CAPS_OVERRIDE kesti; robotun sucu degil, deneme sayilmaz.
         * Urun yere birakildiysa is o hucreden yeniden baslar. */
        if ((j->urun_id != 0U) && (env_urun(j->urun_id, &u) != 0U) && (u.durum == URUN_YERDE))
        {
            j->kaynak = u.dugum;
            j->kaynak_z = 0;
        }
        j->durum = IS_PENDING;
        j->sahip = IS_YOK_ROBOT;
        j->epoch++;
        j->gonderim = 0U;
        j->sonuc = IS_SONUC_TAMAM;
        j->t_gonderim_ms = simdi;
        ozet.mod_kesti++;
    }
    else if ((j->tur == IS_TUR_LOAD) || (j->deneme < DSP_DENEME_AZAMI))
    {
        j->deneme++;
        j->red_maskesi |= robot_biti(j->sahip);
        j->durum = IS_PENDING;
        j->sahip = IS_YOK_ROBOT;
        j->epoch++;
        j->gonderim = 0U;
        j->t_gonderim_ms = simdi;
    }
    else
    {
        is_sil(j);
        if (s != NULL)
        {
            siparis_basarisiz(s, SIP_NEDEN_DENEME, simdi);
        }
    }
}

/* Siparisin adiminin isi icin kaynak/hedef. */
static void is_yerleri(uint8_t tur, const urun_t *u, dugum_t *kaynak, dugum_t *hedef,
                       int16_t *kz, int16_t *hz)
{
    *kaynak = u->dugum;
    *hedef = (dugum_t)HRT_YOK;
    *kz = (u->durum == URUN_RAFTA) ? u->z : 0;
    *hz = 0;
    switch (tur)
    {
    case IS_TUR_PICK:
        *hedef = harita_kontrol();
        break;
    case IS_TUR_INSPECT:
        *kaynak = harita_kontrol();
        *hedef = harita_kontrol();
        break;
    case IS_TUR_LOAD:
        /* YUKLEYICI rampanin altindaki teslim yerinde durur */
        *hedef = harita_teslim(u->rampa);
        break;
    case IS_TUR_IADE:
        *hedef = harita_iade();
        break;
    default:    /* TRANSFER: rampa yuvasini robot secer (DockSem) */
        break;
    }
}

/* Bu urun cesidinin siparisi kontrol tablasinda yer ayirabilir mi?
 * Ayni robot sinifina (ornek: yalnizca AGIR tasiyabilir) dusen siparisler
 * tablada en fazla "o sinifta robot sayisi + 1" yer tutar: tek robotun
 * yetisemedigi siparisler tablayi doldurup digerlerini bekletmesin. */
static uint32_t k_yeri_verilebilir(uint8_t sku)
{
    uint16_t const caps = is_yetenegi(IS_TUR_PICK, sku);
    uint32_t robot = 0U;
    uint32_t tutulan = 0U;
    uint32_t i;

    for (i = 0U; i < tur_adet; i++)
    {
        robot_t const *r = &tur_robot[i];
        uint16_t const eff = robot_eff(r);

        if ((r->id != 0U) && ((eff & caps) == caps) && (r->state != HNG_RDURUM_FAULT))
        {
            robot++;
        }
    }
    for (i = 0U; i < ENV_SKU_SAYISI; i++)
    {
        if (is_yetenegi(IS_TUR_PICK, (uint8_t)i) == caps)
        {
            tutulan += k_sku[i];
        }
    }
    return (tutulan < (robot + 1U)) ? 1U : 0U;
}

/* Kapidaki bu cesit bir urunun henuz atanmamis rafa yerlestirme isini
 * siler (urun siparise gidecek). 1: silindi. */
static uint32_t kapidan_yerlestirme_iptal(is_tablosu_t *t, uint8_t sku)
{
    uint32_t i;
    uint32_t silindi = 0U;

    for (i = 0U; (i < IS_AZAMI) && (silindi == 0U); i++)
    {
        is_t *j = &t->isler[i];
        urun_t x;

        if ((j->tur == IS_TUR_YERLESTIR) && (is_bekliyor(j) != 0U) &&
            (env_urun(j->urun_id, &x) != 0U) && (x.durum == URUN_GIRISTE) && (x.sku == sku) &&
            (x.siparis == 0U))
        {
            is_sil(j);
            silindi = 1U;
        }
    }
    return silindi;
}

static void siparis_isle(is_tablosu_t *t, siparis_t *s, uint32_t simdi)
{
    agac_girdi_t g;
    agac_karar_t k;
    is_t *j = NULL;
    urun_t u;
    uint32_t devam = 1U;

    (void)memset(&g, 0, sizeof(g));
    (void)memset(&u, 0, sizeof(u));
    g.adim = s->adim;
    g.km = s->km;
    g.otomatik_stok = otomatik;

    if (s->is_id != 0U)
    {
        j = is_bul(t, s->is_id);
        if (j == NULL)
        {
            s->is_id = 0U;      /* olmamali: is kayboldu, adim yeniden */
        }
        else if (j->durum == IS_DONE)
        {
            g.is_bitti = 1U;
            g.hasarli = (j->sonuc == IS_SONUC_HASARLI) ? 1U : 0U;
        }
        else if (j->durum == IS_FAILED)
        {
            is_basarisiz(j, s, simdi);
            devam = 0U;
        }
        else
        {
            /* Is suruyor. Henuz atanmamis (ya da askidaki) bir raf isinin
             * urunu bu arada bozuk bildirildiyse is iptal edilir, baska urun
             * aranir. */
            if ((is_bekliyor(j) != 0U) && (harita_tur(j->kaynak) == HRT_RAF) &&
                (env_urun(s->urun_id, &u) != 0U) && ((u.bayrak & ENV_B_BOZUK_BILINEN) != 0U))
            {
                env_k_birak(s->urun_id);
                env_siparis_birak(s->urun_id);
                is_sil(j);
                s->is_id = 0U;
                s->urun_id = 0U;
                s->adim = SIP_ADIM_SEC;
            }
            devam = 0U;
        }
    }

    if ((devam != 0U) && (g.adim == SIP_ADIM_SEC))
    {
        if ((s->urun_id != 0U) &&
            ((env_urun(s->urun_id, &u) == 0U) || ((u.bayrak & ENV_B_BOZUK_BILINEN) != 0U)))
        {
            env_k_birak(s->urun_id);
            env_siparis_birak(s->urun_id);
            s->urun_id = 0U;
        }
        if (s->urun_id == 0U)
        {
            s->urun_id = env_siparis_icin_sec(s->sku, s->id);
        }
        if ((s->urun_id == 0U) && (k_yeri_verilebilir(s->sku) != 0U) &&
            (((uint32_t)env.k_dolu + k_bu_tur) < ENV_K_KAPASITE) &&
            (kapidan_yerlestirme_iptal(t, s->sku) != 0U))
        {
            /* Kapidaki urun henuz rafa tasinmadi: siparis dogrudan alir. */
            s->urun_id = env_siparis_icin_sec(s->sku, s->id);
        }
        if ((s->urun_id != 0U) && (env_urun(s->urun_id, &u) != 0U))
        {
            if (s->durum == SIP_STOK_BEKLIYOR)
            {
                s->durum = SIP_ALINDI;      /* stok geldi */
                durum_mesaji(s);
            }
            g.urun_var = 1U;
            g.paketli = ((u.bayrak & ENV_B_PAKETLI) != 0U) ? 1U : 0U;
            if ((g.paketli == 0U) && (u.k_ayrildi != 0U))
            {
                g.k_yer_var = 1U;           /* onceki turda ayrilmis */
            }
            else if ((g.paketli == 0U) && (k_yeri_verilebilir(s->sku) != 0U))
            {
                g.k_yer_var = (uint8_t)env_k_ayir(s->urun_id);
                if ((g.k_yer_var != 0U) && (s->sku < ENV_SKU_SAYISI))
                {
                    k_sku[s->sku]++;
                    k_bu_tur++;
                }
            }
            else
            {
                /* paketli ya da sinifin tabla payi dolu */
            }
            if ((g.paketli == 0U) && (g.k_yer_var == 0U) && (u.durum == URUN_GIRISTE))
            {
                /* Kapidaki urun bekletilmez (kapi 4 yerlik, tikanirsa yeni
                 * urun gelemez): rafa yerlestirilir, siparis sonra alir. */
                env_siparis_birak(s->urun_id);
                s->urun_id = 0U;
            }
        }
        if ((s->durum == SIP_STOK_BEKLIYOR) && (s->sku < ENV_SKU_SAYISI) &&
            ((env.gelecek[s->sku] > 0U) || ((otomatik != 0U) && (giris_tikali[s->sku] != 0U))))
        {
            /* Urun yolda (rafa yerlestiriliyor) ya da kapi dolu oldugu icin
             * gelemiyor (stok sorunu degil, kuyruk): sure islemez. */
            s->t_adim_ms = simdi;
        }
        g.stok_bekleme_ms = (s->durum == SIP_STOK_BEKLIYOR) ? (simdi - s->t_adim_ms) : 0U;
    }

    if (devam != 0U)
    {
        k = siparis_karar(&g);
        switch (k.eylem)
        {
        case AGAC_STOK_BEKLE:
            if (s->durum != SIP_STOK_BEKLIYOR)
            {
                s->durum = SIP_STOK_BEKLIYOR;
                s->t_adim_ms = simdi;
                durum_mesaji(s);
            }
            break;

        case AGAC_IS:
            if (env_urun(s->urun_id, &u) != 0U)
            {
                dugum_t kaynak;
                dugum_t hedef;
                int16_t kz;
                int16_t hz;
                is_t *yeni;

                is_yerleri(k.is_tur, &u, &kaynak, &hedef, &kz, &hz);
                yeni = is_olustur(t, k.is_tur, s->id, s->urun_id, s->sku, kaynak, hedef, kz, hz, simdi);
                if (yeni != NULL)
                {
                    if (j != NULL)
                    {
                        is_sil(j);          /* biten adimin isi */
                        env_is_yaz(s->urun_id, yeni->id);
                    }
                    s->is_id = yeni->id;
                    s->adim = k.sonraki_adim;
                    s->durum = SIP_HAZIRLANIYOR;
                    s->t_adim_ms = simdi;
                    if (k.kargo != KARGO_YOK)
                    {
                        s->kargo = k.kargo;
                    }
                    durum_mesaji(s);
                }
            }
            break;

        case AGAC_IADE:
            if (env_urun(s->urun_id, &u) != 0U)
            {
                dugum_t kaynak;
                dugum_t hedef;
                int16_t kz;
                int16_t hz;
                is_t *yeni;

                is_yerleri(IS_TUR_IADE, &u, &kaynak, &hedef, &kz, &hz);
                yeni = is_olustur(t, IS_TUR_IADE, 0U, s->urun_id, s->sku, kaynak, hedef, kz, hz, simdi);
                if (yeni != NULL)
                {
                    if (j != NULL)
                    {
                        is_sil(j);
                        env_is_yaz(u.id, yeni->id);
                    }
                    env_siparis_birak(u.id);
                    s->urun_id = 0U;
                    s->is_id = 0U;
                    s->adim = SIP_ADIM_SEC;
                    s->hasar_sayisi++;
                    s->t_adim_ms = simdi;
                    durum_mesaji(s);
                }
            }
            break;

        case AGAC_TESLIM:
            if (j != NULL)
            {
                is_sil(j);
            }
            s->durum = SIP_TESLIM_EDILDI;
            s->adim = SIP_ADIM_BITTI;
            s->kargo = k.kargo;
            s->is_id = 0U;
            s->t_bitti_ms = simdi;
            ozet.siparis_teslim++;
            siparis_bitti_logu(s, simdi);
            if (k.kargo == KARGO_ARDA)
            {
                ozet.teslim_arda++;
            }
            else
            {
                ozet.teslim_baska++;
            }
            durum_mesaji(s);
            break;

        case AGAC_BASARISIZ:
            if (j != NULL)
            {
                is_sil(j);
            }
            siparis_basarisiz(s, k.neden, simdi);
            break;

        default:    /* AGAC_BEKLE */
            break;
        }
    }
}

/* ---- Envanterin istedigi isler ------------------------------------------ */

static void envanter_isleri(is_tablosu_t *t, uint32_t simdi)
{
    uint32_t i;

    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        urun_t const u = urunler[i];
        uint8_t const bozuk = ((u.bayrak & ENV_B_BOZUK_BILINEN) != 0U) ? 1U : 0U;

        if ((u.id == 0U) || (u.is != 0U) || (u.siparis != 0U))
        {
            continue;
        }
        if ((u.durum == URUN_GIRISTE) || ((u.durum == URUN_KONTROLDE) && (bozuk == 0U)) ||
            ((u.durum == URUN_YERDE) && (bozuk == 0U)))
        {
            /* Rafa yerlestir (kapidan gelen, siparisi biten ya da YANGIN'da
             * yere birakilip isi kalmamis urun) */
            dugum_t const raf = (u.hedef_raf != (dugum_t)HRT_YOK) ? u.hedef_raf : env_raf_ayir(u.id);

            if (raf != (dugum_t)HRT_YOK)
            {
                (void)is_olustur(t, IS_TUR_YERLESTIR, 0U, u.id, u.sku, u.dugum, raf, 0,
                                 (int16_t)harita_raf_z(raf), simdi);
            }
        }
        else if (((u.durum == URUN_KONTROLDE) || (u.durum == URUN_RAFTA) ||
                  (u.durum == URUN_YERDE)) && (bozuk != 0U))
        {
            /* Bozuk urun teslim edilemez: iade rafina */
            (void)is_olustur(t, IS_TUR_IADE, 0U, u.id, u.sku, u.dugum, harita_iade(),
                             (u.durum == URUN_RAFTA) ? u.z : 0, 0, simdi);
        }
        else
        {
            /* yerinde */
        }
    }
}

static uint32_t kapidaki(uint8_t sku)
{
    uint32_t i;
    uint32_t n = 0U;

    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if ((urunler[i].id != 0U) && (urunler[i].sku == sku) && (urunler[i].durum == URUN_GIRISTE))
        {
            n++;
        }
    }
    return n;
}

static void otomatik_giris(const is_tablosu_t *t, uint32_t simdi)
{
    uint8_t sku;

    for (sku = 0U; (sku < ENV_SKU_SAYISI) && (otomatik != 0U); sku++)
    {
        uint32_t bekleyen = 0U;
        uint32_t i;

        for (i = 0U; i < SIP_AZAMI; i++)
        {
            if ((t->siparisler[i].sku == sku) && (t->siparisler[i].durum == SIP_STOK_BEKLIYOR))
            {
                bekleyen++;
            }
        }
        if ((env.mevcut[sku] == 0U) && ((uint32_t)env.gelecek[sku] < ((bekleyen > 0U) ? bekleyen : 1U)) &&
            (kapidaki(sku) < DSP_GIRIS_SKU_AZAMI) &&
            ((giris_oldu[sku] == 0U) || ((simdi - son_giris_ms[sku]) >= DSP_GIRIS_ARALIK_MS)))
        {
            uint32_t n;

            giris_tikali[sku] = 0U;
            for (n = 0U; n < DSP_GIRIS_PARTI; n++)
            {
                uint8_t const bozuk = ((xorshift32(&rng) % DSP_BOZUK_GIRIS_ORAN) == 0U) ? 1U : 0U;

                if (env_giris_ekle(sku, bozuk) != 0U)
                {
                    ozet.oto_giris++;
                }
                else
                {
                    giris_tikali[sku] = 1U;     /* kapi ya da urun tablosu dolu */
                }
            }
            son_giris_ms[sku] = simdi;
            giris_oldu[sku] = 1U;
        }
    }
}

static uint32_t devriyeci(const robot_t *r)
{
    uint16_t const eff = robot_eff(r);

    return ((r->id != 0U) && ((eff & (HNG_CAP_MOVE | HNG_CAP_SCAN)) == (HNG_CAP_MOVE | HNG_CAP_SCAN)) &&
            ((eff & (HNG_CAP_COUNT | HNG_CAP_DETECT)) != 0U) && ((eff & HNG_CAP_CARRY) == 0U)) ? 1U : 0U;
}

static dugum_t rastgele_koridor(void)
{
    uint32_t tur;
    dugum_t d = (dugum_t)HRT_YOK;

    for (tur = 0U; (tur < RASTGELE_HUCRE_DENEME) && (d == (dugum_t)HRT_YOK); tur++)
    {
        dugum_t const aday = (dugum_t)(xorshift32(&rng) % HRT_DUGUM_SAYISI);

        if (harita_tur(aday) == HRT_KORIDOR)
        {
            d = aday;
        }
    }
    return d;
}

static void devriye_isleri(is_tablosu_t *t, const robot_t robotlar[HNG_AZAMI_ROBOT],
                           uint8_t adet, uint32_t simdi)
{
    uint32_t bos = 0U;
    uint32_t bekleyen = 0U;
    uint32_t aktif = 0U;
    uint32_t i;

    for (i = 0U; i < adet; i++)
    {
        robot_t const *r = &robotlar[i];

        if ((devriyeci(r) != 0U) && (r->state == HNG_RDURUM_IDLE) && (r->job_id == 0U) &&
            (r->battery_pct >= DSP_DEVRIYE_BATARYA) && (robot_mesgul(t, r->id) == 0U))
        {
            bos++;
        }
    }
    for (i = 0U; i < IS_AZAMI; i++)
    {
        if ((t->isler[i].tur == IS_TUR_COUNT) && (is_bekliyor(&t->isler[i]) != 0U))
        {
            bekleyen++;
        }
        if ((t->isler[i].tur == IS_TUR_COUNT) && (t->isler[i].durum != IS_BOS))
        {
            aktif++;
        }
    }
    /* Devriye koridor tuketir: ayni anda en fazla DSP_DEVRIYE_AZAMI. */
    for (i = bekleyen; (i < bos) && (aktif < DSP_DEVRIYE_AZAMI); i++)
    {
        aktif++;
        dugum_t const hedef = rastgele_koridor();

        if (hedef != (dugum_t)HRT_YOK)
        {
            (void)is_olustur(t, IS_TUR_COUNT, 0U, 0U, 0U, hedef, hedef, 0, 0, simdi);
        }
    }
}

/* ---- Robot secimi ve atama ------------------------------------------------ */

/* Robot bu isi yapabilir mi (yetenek, istasyon konumu, yukseklik, batarya);
 * mesguliyet haric (askiya alma adayinda da kullanilir). Uygunsa puan
 * (dokuman: kucuk olan kazanir), degilse -1. */
static int32_t robot_puani(const is_t *j, const robot_t *r)
{
    uint16_t const eff = robot_eff(r);
    dugum_t const konum = harita_konumdan(r->pos);
    int32_t const z_gerek = (j->kaynak_z > j->hedef_z) ? j->kaynak_z : j->hedef_z;
    dugum_t const ikinci = (j->hedef != (dugum_t)HRT_YOK) ? j->hedef : harita_rampa(0U);
    int32_t mesafe_mm = 0;
    int32_t puan = -1;
    uint32_t uygun = 1U;

    if ((r->id == 0U) || ((eff & j->req_caps) != j->req_caps) ||
        (r->state == HNG_RDURUM_FAULT) || (r->state == HNG_RDURUM_STOPPED) ||
        (davranis_tip(r->type).z_azami < z_gerek) || (depolar_izinli(j, r) == 0U))
    {
        uygun = 0U;     /* F5: BAKIM / YANGIN / SIZINTI deposu isin yetenegini vermiyor */
    }
    else if ((j->tur == IS_TUR_COUNT) && (devriyeci(r) == 0U))
    {
        uygun = 0U;     /* devriye yalnizca tasiyici olmayan tarayicilara */
    }
    else if (((j->tur == IS_TUR_INSPECT) && (konum != harita_kontrol())) ||
             ((j->tur == IS_TUR_LOAD) && (konum != j->hedef)))
    {
        uygun = 0U;     /* sabit istasyon robotu kendi yerinde olmali */
    }
    else if (davranis_sabit(r->type) == 0U)
    {
        mesafe_mm = harita_uzaklik_mm(konum, j->kaynak) + harita_uzaklik_mm(j->kaynak, ikinci);
        if (mesafe_mm < 0)
        {
            mesafe_mm = 0x7FFFFF;
        }
        /* dokuman: batarya >= tahmini enerji + %20 */
        if ((int32_t)r->battery_pct <
            ((mesafe_mm / (int32_t)DV_MESAFE_BASINA_YUZDE) + (int32_t)DSP_BATARYA_PAYI))
        {
            uygun = 0U;
        }
    }
    else
    {
        /* sabit robot: mesafe 0 */
    }

    if (uygun != 0U)
    {
        /* dokuman: puan = mesafe_m + (100 - batarya) / 2 + (baska depo ? 50 : 0);
         * ek: isin istemedigi nadir yetenek (HEAVY, HAZMAT) tasiyan robota
         * ceza, o robot kendi sinifinin islerine bos kalsin. */
        puan = (mesafe_mm / 1000) + ((100 - (int32_t)r->battery_pct) / 2) +
               ((r->depot != harita_depo(j->kaynak)) ? 50 : 0) +
               ((((eff & NADIR_YETENEK) & (uint16_t)(~j->req_caps)) != 0U) ? NADIR_CEZA : 0);
    }
    return puan;
}

static uint32_t robot_sec(const is_tablosu_t *t, const is_t *j,
                          const robot_t robotlar[HNG_AZAMI_ROBOT], uint8_t adet,
                          uint16_t secilenler)
{
    uint32_t en_iyi = HNG_AZAMI_ROBOT;
    int32_t en_iyi_puan = 0x7FFFFFFF;
    uint32_t k;

    for (k = 0U; k < adet; k++)
    {
        robot_t const *r = &robotlar[k];
        uint16_t const bit = robot_biti(r->id);
        int32_t puan;

        if ((r->id == 0U) || ((secilenler & bit) != 0U) || ((j->red_maskesi & bit) != 0U) ||
            (r->job_id != 0U) || (r->state == HNG_RDURUM_CHARGING) ||
            (robot_mesgul(t, r->id) != 0U))
        {
            continue;
        }
        puan = robot_puani(j, r);
        if ((puan >= 0) && (puan < en_iyi_puan))
        {
            en_iyi_puan = puan;
            en_iyi = k;
        }
    }
    return en_iyi;
}

static const robot_t *robot_kaydi(const robot_t robotlar[HNG_AZAMI_ROBOT], uint8_t adet, uint8_t id)
{
    uint32_t k;
    const robot_t *r = NULL;

    for (k = 0U; (k < adet) && (r == NULL); k++)
    {
        if ((id != 0U) && (robotlar[k].id == id))
        {
            r = &robotlar[k];
        }
    }
    return r;
}

/* Urun bir robotun ustunde mi (turun envanter kopyasina gore). */
static uint32_t urun_robotta(uint16_t urun)
{
    uint32_t i;
    uint32_t robotta = 0U;

    for (i = 0U; (i < ENV_URUN_AZAMI) && (urun != 0U); i++)
    {
        if ((urunler[i].id == urun) && (urunler[i].durum == URUN_TASINIYOR))
        {
            robotta = 1U;
        }
    }
    return robotta;
}

/* Bekleyen isin etkin onceligi: her DSP_YASLANMA_MS beklemede bir kademe,
 * en cok HAZMAT kademesine kadar. HAZMAT ve tahliye yaslanmaz. */
static uint8_t yasli_oncelik(const is_t *j, uint32_t simdi)
{
    uint8_t e = j->oncelik;

    if (j->oncelik > IS_ONC_HAZMAT)
    {
        uint32_t const kademe = (simdi - j->t_olusma_ms) / DSP_YASLANMA_MS;
        uint32_t const pay = (uint32_t)j->oncelik - IS_ONC_HAZMAT;

        e = (uint8_t)((uint32_t)j->oncelik - ((kademe < pay) ? kademe : pay));
    }
    return e;
}

static void yaslandir(is_tablosu_t *t, uint32_t simdi)
{
    uint32_t i;

    for (i = 0U; i < IS_AZAMI; i++)
    {
        is_t *j = &t->isler[i];

        if (is_bekliyor(j) != 0U)
        {
            uint8_t const e = yasli_oncelik(j, simdi);

            if (e < j->etkin_oncelik)
            {
                ozet.yaslanma += (uint32_t)j->etkin_oncelik - e;
                j->etkin_oncelik = e;
            }
        }
    }
}

/* Kapi doluyorsa kapidan rafa yerlestirme isi siparis isi kadar oncelikli:
 * kapi tikanirsa hicbir cesidin stogu gelemez. */
static uint32_t kapi_isi(const is_t *j)
{
    return ((giris_acil != 0U) && (j->tur == IS_TUR_YERLESTIR) &&
            (j->kaynak == harita_giris())) ? 1U : 0U;
}

/* Atama sirasi (once gelen 1):
 *  1. etkin oncelik (dokuman: 0 tahliye .. 3 sayim; bekledikce yukselir),
 *  2. temel oncelik: yaslanarak bir kademeye cikan is o kademenin asil
 *     islerinin (ornek: HAZMAT siparisi) onune gecmez, normal islerin
 *     onune gecer,
 *  3. nadir yetenek isteyen is (genel is ozel robotu kapmasin),
 *  4. siparise bagli is (rafa yerlestirme/iade beklesin; kapi doluyorsa
 *     kapidan yerlestirme de bu sinifta); ikisi de yaslandiysa bu kural
 *     atlanir, siparisler yaslanan isi sonsuza dek bekletemez,
 *  5. en eski. */
static uint32_t once_atanir(const is_t *a, const is_t *b)
{
    uint32_t const na = ((a->req_caps & NADIR_YETENEK) != 0U) ? 1U : 0U;
    uint32_t const nb = ((b->req_caps & NADIR_YETENEK) != 0U) ? 1U : 0U;
    uint32_t const sa = ((a->siparis_id != 0U) || (kapi_isi(a) != 0U)) ? 1U : 0U;
    uint32_t const sb = ((b->siparis_id != 0U) || (kapi_isi(b) != 0U)) ? 1U : 0U;
    uint32_t const yasli = (a->etkin_oncelik < a->oncelik) ? 1U : 0U;
    uint32_t once;

    if (a->etkin_oncelik != b->etkin_oncelik)
    {
        once = (a->etkin_oncelik < b->etkin_oncelik) ? 1U : 0U;
    }
    else if (a->oncelik != b->oncelik)
    {
        once = (a->oncelik < b->oncelik) ? 1U : 0U;
    }
    else if (na != nb)
    {
        once = (na > nb) ? 1U : 0U;
    }
    else if ((yasli == 0U) && (sa != sb))
    {
        once = (sa > sb) ? 1U : 0U;     /* temel ve etkin esit: ikisi de yasli ya da degil */
    }
    else
    {
        once = ((int32_t)(a->t_olusma_ms - b->t_olusma_ms) < 0) ? 1U : 0U;
    }
    return once;
}

/* Bekleyen j icin robot yok: temel onceligi j'ninkinden dusuk suren bir
 * isin robotundan isi birakmasi istenir (dokuman: preemption). Kosullar:
 *  - j atama sirasinda da o isin onunde (once_atanir): yaslanarak j'nin
 *    ustune cikmis is (ornek: uzun bekleyen sayim, yeni normal is) kesilmez;
 *    kesilseydi bir sonraki turda sirada one gecip robotu geri isterdi,
 *  - robot j'yi yapabilir (yetenek, batarya, yukseklik),
 *  - suren isin urunu henuz alinmadi (robot urunu birakacak yer bulamaz),
 *  - sabit istasyon isleri (INSPECT, LOAD) kesilmez,
 *  - is en fazla DSP_ASKIYA_AZAMI kez askiya alinir (kesilen is de biter),
 *  - j icin zaten bir istek yok.
 * Once en dusuk oncelikli is, esitse robotu j'ye en uygun (puan) olan. */
static void askiya_iste(is_tablosu_t *t, const is_t *j, const robot_t robotlar[HNG_AZAMI_ROBOT],
                        uint8_t adet, uint16_t *secilenler, uint32_t simdi)
{
    is_t *kurban = NULL;
    int32_t kurban_puan = 0x7FFFFFFF;
    uint32_t istek_var = 0U;
    uint32_t i;

    for (i = 0U; i < IS_AZAMI; i++)
    {
        if (t->isler[i].askiya_lehine == j->id)
        {
            istek_var = 1U;
        }
    }
    for (i = 0U; (i < IS_AZAMI) && (istek_var == 0U) && (j->oncelik < IS_ONC_SAYIM); i++)
    {
        is_t *x = &t->isler[i];
        robot_t const *r;
        uint16_t bit;
        int32_t puan;

        if ((x->durum != IS_IN_PROGRESS) || (x->oncelik <= j->oncelik) || (once_atanir(j, x) == 0U) ||
            (x->askiya_lehine != 0U) ||
            (x->askiya_sayisi >= DSP_ASKIYA_AZAMI) || (x->tur == IS_TUR_INSPECT) ||
            (x->tur == IS_TUR_LOAD) || (urun_robotta(x->urun_id) != 0U))
        {
            continue;
        }
        r = robot_kaydi(robotlar, adet, x->sahip);
        bit = robot_biti(x->sahip);
        if ((r == NULL) || ((*secilenler & bit) != 0U) || ((j->red_maskesi & bit) != 0U))
        {
            continue;
        }
        puan = robot_puani(j, r);
        if ((puan >= 0) &&
            ((kurban == NULL) || (x->oncelik > kurban->oncelik) ||
             ((x->oncelik == kurban->oncelik) && (puan < kurban_puan))))
        {
            kurban = x;
            kurban_puan = puan;
        }
    }
    if ((kurban != NULL) && (uyari_adet < HNG_AZAMI_ROBOT))
    {
        kurban->askiya_lehine = j->id;
        kurban->t_askiya_ms = simdi;
        *secilenler |= robot_biti(kurban->sahip);   /* bu turda baska ise verilmez */
        uyarilacak[uyari_adet] = kurban->sahip;
        uyari_adet++;
        ozet.askiya_istek++;
        {
            /* is u16, lehine u16, robot u8 */
            uint8_t a[LOG_ARG_BOYU];

            (void)memset(a, 0, sizeof(a));
            log_arg16(a, 0U, kurban->id);
            log_arg16(a, 2U, j->id);
            a[4] = kurban->sahip;
            log_olay(LOG_SRC_DISPATCHER, HNG_LOG_INFO, EVT_PREEMPT, a, 5U);
        }
    }
}

static void atamalar(is_tablosu_t *t, const robot_t robotlar[HNG_AZAMI_ROBOT], uint8_t adet,
                     uint32_t simdi)
{
    uint8_t sira_ind[IS_AZAMI];
    uint32_t bekleyen = 0U;
    uint16_t secilenler = 0U;
    uint32_t transfer = 0U;
    uint32_t i;

    /* Robot rampa yuvasini (DockSem) urunu aldiktan sonra ayirir; yuva
     * bekleyen robot urunle bekler. Ayni anda en fazla DSP_TRANSFER_AZAMI
     * TRANSFER: bekleyen kuyrugu sinirli kalsin. Bekleyen isler siraya
     * dizilir (ekleme siralamasi, en fazla 64). */
    for (i = 0U; i < IS_AZAMI; i++)
    {
        is_t const *j = &t->isler[i];

        if ((j->tur == IS_TUR_TRANSFER) && (is_suruyor(j) != 0U))
        {
            transfer++;
        }
        if (is_bekliyor(j) != 0U)
        {
            uint32_t k = bekleyen;

            while ((k > 0U) && (once_atanir(j, &t->isler[sira_ind[k - 1U]]) != 0U))
            {
                sira_ind[k] = sira_ind[k - 1U];
                k--;
            }
            sira_ind[k] = (uint8_t)i;
            bekleyen++;
        }
    }

    for (i = 0U; i < bekleyen; i++)
    {
        is_t *j = &t->isler[sira_ind[i]];
        uint32_t k;

        if ((j->tur == IS_TUR_TRANSFER) && (transfer >= DSP_TRANSFER_AZAMI))
        {
            continue;
        }
        k = robot_sec(t, j, robotlar, adet, secilenler);
        if (k < HNG_AZAMI_ROBOT)
        {
            j->durum = IS_ASSIGNED;
            j->sahip = robotlar[k].id;
            j->epoch++;
            j->gonderim = 1U;
            j->t_gonderim_ms = simdi;
            secilenler |= robot_biti(robotlar[k].id);
            if (j->tur == IS_TUR_TRANSFER)
            {
                transfer++;
            }
            atama_mesaji(j, siparis_km(t, j->siparis_id));
            ozet.atama++;
        }
        else
        {
            askiya_iste(t, j, robotlar, adet, &secilenler, simdi);
        }
    }
}

/* Cevapsiz atamalar, reddedenlerin unutulmasi, alarm, sayaclar. */
static void is_takibi(is_tablosu_t *t, uint32_t simdi)
{
    uint32_t i;
    uint16_t aktif = 0U;
    uint16_t bekleyen = 0U;
    uint32_t en_uzun = 0U;
    uint32_t en_uzun_hazmat = 0U;

    for (i = 0U; i < IS_AZAMI; i++)
    {
        is_t *j = &t->isler[i];

        if ((j->durum == IS_ASSIGNED) && ((simdi - j->t_gonderim_ms) >= DSP_ACK_BEKLEME_MS))
        {
            if (j->gonderim < DSP_GONDERIM_AZAMI)
            {
                j->gonderim++;
                j->t_gonderim_ms = simdi;
                atama_mesaji(j, siparis_km(t, j->siparis_id));
                ozet.yeniden_gonderim++;
            }
            else
            {
                /* robot cevap vermiyor: is beklemeye, eski atama gecersiz */
                j->red_maskesi |= robot_biti(j->sahip);
                j->durum = IS_PENDING;
                j->sahip = IS_YOK_ROBOT;
                j->epoch++;
                j->gonderim = 0U;
                j->t_gonderim_ms = simdi;
            }
        }
        if (j->askiya_lehine != 0U)
        {
            /* Askiya alma istegi: robot kabul etmeden is bittiyse, bekleyen
             * is baska robot bulduysa ya da robot guvenli noktaya zamaninda
             * varmadiysa geri alinir (robot is_askiya_al'da istegi bulamaz,
             * isine devam eder). */
            is_t const *const lehine = is_bul(t, j->askiya_lehine);

            if ((j->durum != IS_IN_PROGRESS) || (lehine == NULL) || (is_bekliyor(lehine) == 0U) ||
                ((simdi - j->t_askiya_ms) >= DSP_ASKIYA_BEKLEME_MS))
            {
                j->askiya_lehine = 0U;
                ozet.askiya_geri++;
            }
        }
        if (is_bekliyor(j) != 0U)
        {
            uint32_t const bekleme = simdi - j->t_olusma_ms;

            if ((j->red_maskesi != 0U) && ((simdi - j->t_gonderim_ms) >= DSP_RED_UNUTMA_MS))
            {
                j->red_maskesi = 0U;
            }
            if ((bekleme >= DSP_ALARM_MS) && ((j->rsv & ALARM_BITI) == 0U))
            {
                j->rsv |= ALARM_BITI;
                ozet.alarm++;
            }
            if (bekleme > en_uzun)
            {
                en_uzun = bekleme;
            }
            if ((j->oncelik == IS_ONC_HAZMAT) && (bekleme > en_uzun_hazmat))
            {
                en_uzun_hazmat = bekleme;
            }
            bekleyen++;
        }
        else if (is_suruyor(j) != 0U)
        {
            aktif++;
        }
        else
        {
            /* bos / biten */
        }
    }
    ozet.aktif_is = aktif;
    ozet.bekleyen_is = bekleyen;
    if (en_uzun > ozet.en_uzun_bekleme_ms)
    {
        ozet.en_uzun_bekleme_ms = en_uzun;
    }
    if (en_uzun_hazmat > ozet.en_uzun_hazmat_bekleme_ms)
    {
        ozet.en_uzun_hazmat_bekleme_ms = en_uzun_hazmat;
    }
}

/* Siparise bagli olmayan bitmis isler. */
static void bagimsiz_isler(is_tablosu_t *t, uint32_t simdi)
{
    uint32_t i;

    for (i = 0U; i < IS_AZAMI; i++)
    {
        is_t *j = &t->isler[i];

        if (j->siparis_id == 0U)
        {
            if (j->durum == IS_DONE)
            {
                is_sil(j);
            }
            else if (j->durum == IS_FAILED)
            {
                is_basarisiz(j, NULL, simdi);
            }
            else
            {
                /* suruyor */
            }
        }
    }
}

static void gonder(void)
{
    uint8_t i;

    kilit_bekleme_denetimi();
    for (i = 0U; i < giden_adet; i++)
    {
        if (bus_gonder(&giden[i]) == 0U)
        {
            ozet.gonderim_dusen++;
        }
    }
    giden_adet = 0U;
    for (i = 0U; i < uyari_adet; i++)
    {
        dsp_robot_uyar(uyarilacak[i]);
    }
    uyari_adet = 0U;
}

/* ---- Genel arayuz ----------------------------------------------------------- */

void dispatcher_dunya_kur(uint32_t tohum)
{
    harita_baslat();
    rez_sifirla();
    kaynaklari_sifirla();
    env_baslat(tohum);
    is_tablosu_sifirla();
}

void dispatcher_baslat(uint32_t tohum)
{
    /* Ozeti okuyan (ModbusSrv, JobTable kilidiyle) yarim sifirlanmis
     * sayac gormesin. Kilit alinamazsa yine sifirlanir. */
    is_tablosu_t *const t = is_tablosu_kilitle();

    (void)memset(&ozet, 0, sizeof(ozet));
    (void)memset(son_giris_ms, 0, sizeof(son_giris_ms));
    (void)memset(giris_oldu, 0, sizeof(giris_oldu));
    (void)memset(giris_tikali, 0, sizeof(giris_tikali));
    giden_adet = 0U;
    uyari_adet = 0U;
    rng = tohum ^ DSP_TOHUM_KARISTIR;
    if (rng == 0U)
    {
        rng = XORSHIFT_SIFIR_YERINE;
    }
    ozet.otomatik_stok = otomatik;
    if (t != NULL)
    {
        is_tablosu_birak();
    }
}

void dispatcher_depo_modlari(const uint8_t modlar[HNG_DEPO_SAYISI])
{
    uint32_t d;

    for (d = 0U; (d < HNG_DEPO_SAYISI) && (modlar != NULL); d++)
    {
        depo_modu[d] = (modlar[d] <= HNG_MOD_BAKIM) ? modlar[d] : HNG_MOD_BAKIM;
    }
}

void dispatcher_otomatik_stok(uint8_t acik)
{
    /* Yalnizca bayt yazilir (ModbusSrv); ozet kilit altinda turda guncellenir. */
    otomatik = (acik != 0U) ? 1U : 0U;
}

uint8_t dispatcher_komut(uint8_t komut, uint8_t sku, uint16_t km, uint32_t simdi_ms)
{
    uint8_t sonuc = DSP_SONUC_GECERSIZ;
    is_tablosu_t *t = is_tablosu_kilitle();

    if (t != NULL)
    {
        if ((komut == DSP_KOMUT_SIPARIS) && (sku < ENV_SKU_SAYISI) && (km > 0U) &&
            (km <= DSP_KM_AZAMI))
        {
            siparis_t *s = NULL;
            uint32_t i;

            /* Bos slot, yoksa en eski biten siparisin yeri. */
            for (i = 0U; (i < SIP_AZAMI) && (s == NULL); i++)
            {
                if (t->siparisler[i].durum == SIP_BOS)
                {
                    s = &t->siparisler[i];
                }
            }
            for (i = 0U; i < SIP_AZAMI; i++)
            {
                siparis_t *a = &t->siparisler[i];

                if (((a->durum == SIP_TESLIM_EDILDI) || (a->durum == SIP_BASARISIZ)) &&
                    ((s == NULL) ||
                     ((s->durum != SIP_BOS) && (a->t_bitti_ms < s->t_bitti_ms))))
                {
                    s = a;
                }
            }
            if (s != NULL)
            {
                (void)memset(s, 0, sizeof(*s));
                t->son_siparis_id++;
                if (t->son_siparis_id == 0U)
                {
                    t->son_siparis_id = 1U;
                }
                s->id = t->son_siparis_id;
                s->sku = sku;
                s->km = km;
                s->durum = SIP_ALINDI;
                s->adim = SIP_ADIM_SEC;
                s->t_alindi_ms = simdi_ms;
                s->t_adim_ms = simdi_ms;
                ozet.siparis_alinan++;
                ozet.son_siparis_id = s->id;
                durum_mesaji(s);
                {
                    /* siparis u16, sku u8, rsv, km u16 */
                    uint8_t a[LOG_ARG_BOYU];

                    (void)memset(a, 0, sizeof(a));
                    log_arg16(a, 0U, s->id);
                    a[2] = sku;
                    log_arg16(a, 4U, km);
                    log_olay(LOG_SRC_DISPATCHER, HNG_LOG_INFO, EVT_ORDER_NEW, a, 6U);
                }
                sonuc = DSP_SONUC_TAMAM;
            }
            else
            {
                ozet.siparis_reddedilen++;
                sonuc = DSP_SONUC_DOLU;
            }
        }
        else if ((komut == DSP_KOMUT_URUN_GETIR) && (sku < ENV_SKU_SAYISI))
        {
            uint8_t const bozuk = ((xorshift32(&rng) % DSP_BOZUK_GIRIS_ORAN) == 0U) ? 1U : 0U;

            if (env_giris_ekle(sku, bozuk) != 0U)
            {
                ozet.urun_girisi++;
                sonuc = DSP_SONUC_TAMAM;
            }
            else
            {
                sonuc = DSP_SONUC_DOLU;
            }
        }
        else
        {
            /* gecersiz komut / deger */
        }
        ozet.komut_sayaci++;
        ozet.son_komut_sonucu = sonuc;
        is_tablosu_birak();
        gonder();
    }
    return sonuc;
}

void dispatcher_adim(const robot_t robotlar[HNG_AZAMI_ROBOT], uint8_t adet, uint32_t simdi_ms)
{
    is_tablosu_t *t;
    uint8_t const n = (adet <= HNG_AZAMI_ROBOT) ? adet : (uint8_t)HNG_AZAMI_ROBOT;

    if (robotlar == NULL)
    {
        return;
    }

    t = is_tablosu_kilitle();
    if (t != NULL)
    {
        uint32_t i;
        uint16_t aktif_siparis = 0U;

        uint8_t sira_ind[SIP_AZAMI];
        uint32_t adet_sip = 0U;

        tur_robot = robotlar;
        tur_adet = n;
        ozet.otomatik_stok = otomatik;
        (void)env_kopyala(urunler, &env);
        (void)memset(k_sku, 0, sizeof(k_sku));
        k_bu_tur = 0U;
        giris_acil = (env.giriste >= (ENV_GIRIS_KAPASITE - 1U)) ? 1U : 0U;
        for (i = 0U; i < ENV_URUN_AZAMI; i++)
        {
            if ((urunler[i].id != 0U) && (urunler[i].k_ayrildi != 0U) &&
                (urunler[i].siparis != 0U) && (urunler[i].sku < ENV_SKU_SAYISI))
            {
                k_sku[urunler[i].sku]++;
            }
        }

        bagimsiz_isler(t, simdi_ms);

        /* Aktif siparisler gelis sirasiyla (kimlik artan): tabla yeri ve
         * stok once eski siparise. */
        for (i = 0U; i < SIP_AZAMI; i++)
        {
            siparis_t const *s = &t->siparisler[i];

            if ((s->durum == SIP_ALINDI) || (s->durum == SIP_STOK_BEKLIYOR) ||
                (s->durum == SIP_HAZIRLANIYOR))
            {
                uint32_t k = adet_sip;

                while ((k > 0U) && (t->siparisler[sira_ind[k - 1U]].id > s->id))
                {
                    sira_ind[k] = sira_ind[k - 1U];
                    k--;
                }
                sira_ind[k] = (uint8_t)i;
                adet_sip++;
            }
        }
        for (i = 0U; i < adet_sip; i++)
        {
            siparis_isle(t, &t->siparisler[sira_ind[i]], simdi_ms);
            aktif_siparis++;
        }

        /* Siparisler bu turda urun ayirdi: envanter isleri tazelenmis
         * kopyaya bakar (siparise ayrilan urune yerlestirme isi acilmasin). */
        (void)env_kopyala(urunler, &env);
        envanter_isleri(t, simdi_ms);
        otomatik_giris(t, simdi_ms);
        devriye_isleri(t, robotlar, n, simdi_ms);
        yaslandir(t, simdi_ms);
        atamalar(t, robotlar, n, simdi_ms);
        is_takibi(t, simdi_ms);
        ozet.aktif_siparis = aktif_siparis;
        ozet.otomatik_stok = otomatik;
        is_tablosu_birak();
        gonder();
    }
}

uint32_t dispatcher_ozet(dsp_ozet_t *o)
{
    uint32_t tamam = 0U;

    if ((o != NULL) && (is_tablosu_kilitle() != NULL))
    {
        *o = ozet;
        is_tablosu_birak();
        tamam = 1U;
    }
    return tamam;
}
