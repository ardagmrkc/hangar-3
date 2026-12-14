/* dispatcher.c testleri (dokuman, birim testleri: "dispatcher - robot
 * secimi, preemption, PENDING yaslanmasi").
 *
 * Dispatcher tek basina calistirilir: robotlar elle doldurulan kayitlardir
 * (hareket yok), isler is tablosuna dogrudan yazilir. Otomatik stok kapali,
 * siparis yok: tabloda yalnizca testin isleri bulunur. Robotun "isini
 * birak" uyarisi (dsp_robot_uyar) dunya_host.c'de sayilir. Testlerin
 * cogu tablo gudumludur: her satir bir durum ve beklenen sonuc. */
#include "unity.h"
#include "dispatcher.h"
#include "is_tablosu.h"
#include "envanter.h"
#include "harita.h"
#include "bus_host.h"
#include "dunya_host.h"

#include <string.h>

#define T0_MS           1000000U
#define TUR_MS          50U
#define YOK             0xFFU

#define C_NORMAL        ((uint16_t)(HNG_CAP_MOVE | HNG_CAP_CARRY))
#define C_HAZMAT        ((uint16_t)(HNG_CAP_MOVE | HNG_CAP_SCAN | HNG_CAP_DETECT | HNG_CAP_CARRY | HNG_CAP_HAZMAT))
#define C_HAZMAT_IS     ((uint16_t)(HNG_CAP_MOVE | HNG_CAP_CARRY | HNG_CAP_HAZMAT))

static robot_t robotlar[HNG_AZAMI_ROBOT];
static uint8_t adet;
static uint32_t simdi;
static uint16_t son_id;

/* Yerler: isin kaynagi kapi (giris); YAKIN kapinin kendisi, KOMSU kapinin
 * bir komsusu, UZAK kapiya en uzak park yeri. */
enum { YER_YAKIN, YER_KOMSU, YER_UZAK };
static dugum_t yerler[3];

static void sifirla(void)
{
    dugum_t komsu[4];
    int32_t en_uzak = -1;
    uint8_t i;

    dispatcher_otomatik_stok(0U);
    dispatcher_dunya_kur(7U);
    dispatcher_baslat(7U);
    bus_host_temizle();
    (void)memset(robotlar, 0, sizeof(robotlar));
    adet = 0U;
    simdi = T0_MS;
    son_id = 1000U;

    yerler[YER_YAKIN] = harita_giris();
    TEST_ASSERT_TRUE(harita_komsular(harita_giris(), 0U, komsu) > 0U);
    yerler[YER_KOMSU] = komsu[0];
    for (i = 0U; i < harita_park_sayisi(); i++)
    {
        int32_t const d = harita_uzaklik_mm(harita_giris(), harita_park(i));

        if (d > en_uzak)
        {
            en_uzak = d;
            yerler[YER_UZAK] = harita_park(i);
        }
    }
    TEST_ASSERT_TRUE(en_uzak > 10000);
}

void setUp(void)
{
    sifirla();
}

void tearDown(void)
{
    uint8_t const normal[HNG_DEPO_SAYISI] = { HNG_MOD_NORMAL, HNG_MOD_NORMAL, HNG_MOD_NORMAL };

    dispatcher_depo_modlari(normal);
    dispatcher_otomatik_stok(1U);
}

static robot_t *robot_ekle(uint8_t tip, uint16_t caps, uint8_t yer)
{
    robot_t *r = &robotlar[adet];

    r->id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + adet);
    r->type = tip;
    r->caps = caps;
    r->caps_override = HNG_CAP_HEPSI;
    r->pos = harita_merkez(yerler[yer]);
    r->depot = harita_depo(yerler[yer]);
    r->state = HNG_RDURUM_IDLE;
    r->battery_pct = 100U;
    r->hedef_dugum = 0xFFFFU;
    adet++;
    return r;
}

/* PENDING is: kapidan kontrol istasyonuna, yas_ms once olusturulmus. */
static uint16_t is_ekle(uint8_t tur, uint8_t oncelik, uint16_t caps, uint16_t siparis, uint32_t yas_ms)
{
    is_tablosu_t *const t = is_tablosu_kilitle();
    uint16_t id = 0U;
    uint32_t i;

    TEST_ASSERT_NOT_NULL(t);
    for (i = 0U; (i < IS_AZAMI) && (id == 0U); i++)
    {
        is_t *const j = &t->isler[i];

        if (j->id == 0U)
        {
            (void)memset(j, 0, sizeof(*j));
            son_id++;
            j->id = son_id;
            j->tur = tur;
            j->durum = IS_PENDING;
            j->oncelik = oncelik;
            j->etkin_oncelik = oncelik;
            j->req_caps = caps;
            j->siparis_id = siparis;
            j->kaynak = harita_giris();
            j->hedef = harita_kontrol();
            j->t_olusma_ms = simdi - yas_ms;
            id = j->id;
        }
    }
    is_tablosu_birak();
    TEST_ASSERT_NOT_EQUAL(0U, id);
    return id;
}

static is_t *bul(is_tablosu_t *t, uint16_t id)
{
    uint32_t i;
    is_t *j = NULL;

    for (i = 0U; (i < IS_AZAMI) && (j == NULL); i++)
    {
        if (t->isler[i].id == id)
        {
            j = &t->isler[i];
        }
    }
    TEST_ASSERT_NOT_NULL(j);
    return j;
}

static is_t is_oku(uint16_t id)
{
    is_tablosu_t *const t = is_tablosu_kilitle();
    is_t kopya;

    TEST_ASSERT_NOT_NULL(t);
    kopya = *bul(t, id);
    is_tablosu_birak();
    return kopya;
}

static void durum_yaz(uint16_t id, uint8_t durum)
{
    is_tablosu_t *const t = is_tablosu_kilitle();

    TEST_ASSERT_NOT_NULL(t);
    bul(t, id)->durum = durum;
    is_tablosu_birak();
}

/* Robot isi aldi ve kabul etti (Dispatcher atamasinin yerine). */
static void suruyor_yap(uint16_t id, robot_t *r)
{
    is_tablosu_t *const t = is_tablosu_kilitle();
    is_t *j;
    uint16_t epoch;

    TEST_ASSERT_NOT_NULL(t);
    j = bul(t, id);
    j->durum = IS_ASSIGNED;
    j->sahip = r->id;
    j->epoch++;
    epoch = j->epoch;
    is_tablosu_birak();
    TEST_ASSERT_TRUE(is_kabul(id, epoch, r->id));
    r->job_id = id;
    r->job_epoch = epoch;
    r->state = HNG_RDURUM_MOVING;
}

static void tur(void)
{
    dispatcher_adim(robotlar, adet, simdi);
    simdi += TUR_MS;
    bus_host_temizle();
}

static dsp_ozet_t ozet(void)
{
    dsp_ozet_t o;

    TEST_ASSERT_TRUE(dispatcher_ozet(&o));
    return o;
}

/* Tabloda testin isleri disinda is yok (otomatik stok kapali). */
static void test_tabloda_yabanci_is_yok(void)
{
    is_tablosu_t kopya;
    uint32_t i;

    robot_ekle(HNG_ROBOT_TASIYICI, C_NORMAL, YER_YAKIN);
    tur();
    tur();
    TEST_ASSERT_TRUE(is_tablosu_kopyala(&kopya));
    for (i = 0U; i < IS_AZAMI; i++)
    {
        TEST_ASSERT_EQUAL_UINT16(0U, kopya.isler[i].id);
    }
}

/* ---- Robot secimi (dokuman: filtre ve puan) ------------------------------ */

typedef struct
{
    uint8_t tip;            /* 0: robot yok */
    uint8_t yer;
    uint8_t durum;
    uint8_t batarya;
    uint8_t mesgul;         /* robot kaydinda is var */
    uint8_t red;            /* is bu robotu reddetmis */
} robot_satir_t;

typedef struct
{
    const char   *ad;
    uint16_t      is_caps;
    robot_satir_t r[3];
    uint8_t       kazanan;  /* robot sirasi, YOK: is bekler */
} secim_satir_t;

#define R_NORMAL(yer)       { HNG_ROBOT_TASIYICI, (yer), HNG_RDURUM_IDLE, 100U, 0U, 0U }
#define R_HAZMAT(yer)       { HNG_ROBOT_HAZMAT, (yer), HNG_RDURUM_IDLE, 100U, 0U, 0U }
#define R_DURUM(yer, d)     { HNG_ROBOT_TASIYICI, (yer), (d), 100U, 0U, 0U }
#define R_YOK               { 0U, 0U, 0U, 0U, 0U, 0U }

static const secim_satir_t secim[] = {
    { "yakin olan kazanir", C_NORMAL,
      { R_NORMAL(YER_UZAK), R_NORMAL(YER_YAKIN), R_YOK }, 1U },
    { "yetenegi eksik robot secilmez", C_HAZMAT_IS,
      { R_NORMAL(YER_YAKIN), R_HAZMAT(YER_UZAK), R_YOK }, 1U },
    { "arizali, durmus, sarjdaki robot secilmez", C_NORMAL,
      { R_DURUM(YER_YAKIN, HNG_RDURUM_FAULT), R_DURUM(YER_YAKIN, HNG_RDURUM_STOPPED),
        R_DURUM(YER_YAKIN, HNG_RDURUM_CHARGING) }, YOK },
    { "uygun tek robot uzakta da olsa secilir", C_NORMAL,
      { R_DURUM(YER_YAKIN, HNG_RDURUM_FAULT), R_DURUM(YER_YAKIN, HNG_RDURUM_STOPPED),
        R_NORMAL(YER_UZAK) }, 2U },
    { "batarya tahmini enerji + %20'nin altinda", C_NORMAL,
      { { HNG_ROBOT_TASIYICI, YER_YAKIN, HNG_RDURUM_IDLE, 19U, 0U, 0U }, R_NORMAL(YER_UZAK), R_YOK }, 1U },
    { "nadir yetenekli robot normal ise ceza alir", C_NORMAL,
      { R_HAZMAT(YER_YAKIN), R_NORMAL(YER_KOMSU), R_YOK }, 1U },
    { "nadir yetenekli robot tek basina normal isi alir", C_NORMAL,
      { R_HAZMAT(YER_YAKIN), R_YOK, R_YOK }, 0U },
    { "isi reddetmis robot secilmez", C_NORMAL,
      { { HNG_ROBOT_TASIYICI, YER_YAKIN, HNG_RDURUM_IDLE, 100U, 0U, 1U }, R_NORMAL(YER_UZAK), R_YOK }, 1U },
    { "mesgul robot secilmez", C_NORMAL,
      { { HNG_ROBOT_TASIYICI, YER_YAKIN, HNG_RDURUM_IDLE, 100U, 1U, 0U }, R_NORMAL(YER_UZAK), R_YOK }, 1U },
};

static void test_robot_secimi(void)
{
    uint32_t s;

    for (s = 0U; s < (sizeof(secim) / sizeof(secim[0])); s++)
    {
        secim_satir_t const *const c = &secim[s];
        uint16_t red = 0U;
        uint16_t id;
        is_t j;
        uint32_t k;

        sifirla();
        for (k = 0U; k < 3U; k++)
        {
            if (c->r[k].tip != 0U)
            {
                robot_t *const r = robot_ekle(c->r[k].tip,
                                              (c->r[k].tip == HNG_ROBOT_HAZMAT) ? C_HAZMAT : C_NORMAL,
                                              c->r[k].yer);

                r->state = c->r[k].durum;
                r->battery_pct = c->r[k].batarya;
                r->job_id = (c->r[k].mesgul != 0U) ? 999U : 0U;
                red |= (c->r[k].red != 0U) ? (uint16_t)(1U << k) : 0U;
            }
        }
        id = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, c->is_caps, 0U, 0U);
        if (red != 0U)
        {
            is_tablosu_t *const t = is_tablosu_kilitle();

            TEST_ASSERT_NOT_NULL(t);
            bul(t, id)->red_maskesi = red;
            is_tablosu_birak();
        }
        tur();
        j = is_oku(id);
        if (c->kazanan == YOK)
        {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(IS_PENDING, j.durum, c->ad);
        }
        else
        {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(IS_ASSIGNED, j.durum, c->ad);
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(robotlar[c->kazanan].id, j.sahip, c->ad);
        }
    }
}

/* ---- PENDING yaslanmasi -------------------------------------------------- */

typedef struct
{
    uint8_t  oncelik;
    uint8_t  durum;
    uint32_t yas_ms;
    uint8_t  etkin;     /* beklenen */
} yas_satir_t;

static const yas_satir_t yaslar[] = {
    { IS_ONC_NORMAL,  IS_PENDING,   0U,       IS_ONC_NORMAL },
    { IS_ONC_NORMAL,  IS_PENDING,   29900U,   IS_ONC_NORMAL },  /* sonraki tur da esigin altinda */
    { IS_ONC_NORMAL,  IS_PENDING,   30000U,   IS_ONC_HAZMAT },
    { IS_ONC_NORMAL,  IS_PENDING,   600000U,  IS_ONC_HAZMAT },  /* tahliye kademesine cikmaz */
    { IS_ONC_SAYIM,   IS_PENDING,   30000U,   IS_ONC_NORMAL },
    { IS_ONC_SAYIM,   IS_PENDING,   60000U,   IS_ONC_HAZMAT },
    { IS_ONC_SAYIM,   IS_PENDING,   90000U,   IS_ONC_HAZMAT },
    { IS_ONC_HAZMAT,  IS_PENDING,   120000U,  IS_ONC_HAZMAT },
    { IS_ONC_TAHLIYE, IS_PENDING,   60000U,   IS_ONC_TAHLIYE },
    { IS_ONC_NORMAL,  IS_SUSPENDED, 45000U,   IS_ONC_HAZMAT },  /* askidaki is de yaslanir */
    { IS_ONC_NORMAL,  IS_DONE,      90000U,   IS_ONC_NORMAL },  /* bekleyen degil */
};

static void test_yaslanma_kademeleri(void)
{
    uint16_t id[sizeof(yaslar) / sizeof(yaslar[0])];
    uint32_t kazanc = 0U;
    uint32_t bekleyen = 0U;
    uint32_t s;
    dsp_ozet_t o;

    for (s = 0U; s < (sizeof(yaslar) / sizeof(yaslar[0])); s++)
    {
        id[s] = is_ekle(IS_TUR_YERLESTIR, yaslar[s].oncelik, C_NORMAL, 7U, yaslar[s].yas_ms);
        durum_yaz(id[s], yaslar[s].durum);
        kazanc += (uint32_t)yaslar[s].oncelik - yaslar[s].etkin;
        bekleyen += ((yaslar[s].durum == IS_PENDING) || (yaslar[s].durum == IS_SUSPENDED)) ? 1U : 0U;
    }
    tur();      /* robot yok: yalnizca yaslanma ve sayaclar */
    for (s = 0U; s < (sizeof(yaslar) / sizeof(yaslar[0])); s++)
    {
        is_t const j = is_oku(id[s]);

        TEST_ASSERT_EQUAL_UINT8(yaslar[s].etkin, j.etkin_oncelik);
        TEST_ASSERT_EQUAL_UINT8(yaslar[s].oncelik, j.oncelik);      /* temel degismez */
    }
    o = ozet();
    TEST_ASSERT_EQUAL_UINT32(kazanc, o.yaslanma);
    TEST_ASSERT_EQUAL_UINT16(bekleyen, o.bekleyen_is);

    /* Kademe bir kez sayilir; zaman ilerledikce yenisi eklenir. */
    tur();
    TEST_ASSERT_EQUAL_UINT32(kazanc, ozet().yaslanma);
    simdi += 30000U;
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ONC_HAZMAT, is_oku(id[0]).etkin_oncelik);
    TEST_ASSERT_EQUAL_UINT8(IS_ONC_HAZMAT, is_oku(id[1]).etkin_oncelik);
    TEST_ASSERT_EQUAL_UINT8(IS_ONC_HAZMAT, is_oku(id[4]).etkin_oncelik);
    TEST_ASSERT_EQUAL_UINT32(kazanc + 3U, ozet().yaslanma);
}

/* ---- Atama sirasi --------------------------------------------------------- */

typedef struct
{
    uint8_t  oncelik;
    uint8_t  durum;
    uint16_t caps;
    uint16_t siparis;
    uint32_t yas_ms;
} is_satir_t;

typedef struct
{
    const char *ad;
    is_satir_t  a;
    is_satir_t  b;
    uint8_t     a_once;     /* tek robot: 1 ise a alir, 0 ise b */
} sira_satir_t;

static const sira_satir_t siralar[] = {
    { "yaslanan normal is yeni siparis isinin onune gecer",
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 0U, 31000U },
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 5U, 1000U }, 1U },
    { "yaslanan normal is HAZMAT isinin onune gecmez",
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 0U, 200000U },
      { IS_ONC_HAZMAT, IS_PENDING, C_HAZMAT_IS, 5U, 1000U }, 0U },
    { "ayni kademede siparise bagli is once",
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 0U, 10000U },
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 5U, 1000U }, 0U },
    { "ikisi de yasliysa siparise bakilmaz, en eski once",
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 0U, 100000U },
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 5U, 40000U }, 1U },
    { "ayni kademede nadir yetenek isteyen is once",
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 0U, 10000U },
      { IS_ONC_NORMAL, IS_PENDING, C_HAZMAT_IS, 0U, 1000U }, 0U },
    { "askidaki is kuyrukta, yaslanmis olarak",
      { IS_ONC_NORMAL, IS_SUSPENDED, C_NORMAL, 5U, 50000U },
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 6U, 1000U }, 1U },
    { "sayim isi siparisten sonra",
      { IS_ONC_SAYIM, IS_PENDING, C_NORMAL, 0U, 0U },
      { IS_ONC_NORMAL, IS_PENDING, C_NORMAL, 0U, 0U }, 0U },
};

static void test_atama_sirasi(void)
{
    uint32_t s;

    for (s = 0U; s < (sizeof(siralar) / sizeof(siralar[0])); s++)
    {
        sira_satir_t const *const c = &siralar[s];
        robot_t const *r;
        uint16_t a;
        uint16_t b;
        is_t ja;
        is_t jb;

        sifirla();
        r = robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_YAKIN);     /* iki isi de yapabilir */
        a = is_ekle(IS_TUR_YERLESTIR, c->a.oncelik, c->a.caps, c->a.siparis, c->a.yas_ms);
        b = is_ekle(IS_TUR_YERLESTIR, c->b.oncelik, c->b.caps, c->b.siparis, c->b.yas_ms);
        durum_yaz(a, c->a.durum);
        durum_yaz(b, c->b.durum);
        tur();
        ja = is_oku(a);
        jb = is_oku(b);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE((c->a_once != 0U) ? IS_ASSIGNED : c->a.durum, ja.durum, c->ad);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE((c->a_once != 0U) ? c->b.durum : IS_ASSIGNED, jb.durum, c->ad);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(r->id, (c->a_once != 0U) ? ja.sahip : jb.sahip, c->ad);
    }
}

/* ---- Preemption ----------------------------------------------------------- */

/* HAZMAT robotu normal iste (x), HAZMAT isi (j) bekliyor, baska HAZMAT
 * robotu yok: robottan isi birakmasi istenir; robot kabul edince x askiya
 * alinir, j o robota, x bos normal robota atanir. */
static void test_preemption_akisi(void)
{
    robot_t *const h = robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_YAKIN);
    robot_t *const n = robot_ekle(HNG_ROBOT_TASIYICI, C_NORMAL, YER_UZAK);
    uint16_t const x = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 0U);
    uint16_t j;
    uint32_t const uyari = dunya_uyari_sayisi();
    uint32_t const askiya = g_is.askiya;
    is_t kx;

    suruyor_yap(x, h);
    n->job_id = 998U;                       /* normal robot da mesgul */
    j = is_ekle(IS_TUR_PICK, IS_ONC_HAZMAT, C_HAZMAT_IS, 5U, 0U);

    tur();
    kx = is_oku(x);
    TEST_ASSERT_EQUAL_UINT16(j, kx.askiya_lehine);
    TEST_ASSERT_EQUAL_UINT8(IS_IN_PROGRESS, kx.durum);
    TEST_ASSERT_EQUAL_UINT8(IS_PENDING, is_oku(j).durum);
    TEST_ASSERT_EQUAL_UINT32(uyari + 1U, dunya_uyari_sayisi());     /* kilit disinda, bir kez */
    TEST_ASSERT_EQUAL_HEX8(h->id, dunya_son_uyarilan());
    TEST_ASSERT_EQUAL_UINT32(1U, ozet().askiya_istek);

    tur();                                  /* istek suruyor: tekrar uyarilmaz */
    TEST_ASSERT_EQUAL_UINT32(uyari + 1U, dunya_uyari_sayisi());
    TEST_ASSERT_EQUAL_UINT32(1U, ozet().askiya_istek);

    /* Robot guvenli noktada kabul eder (checkpoint: islem 3). */
    TEST_ASSERT_TRUE(is_askiya_al(x, kx.epoch, h->id, 3U));
    kx = is_oku(x);
    TEST_ASSERT_EQUAL_UINT8(IS_SUSPENDED, kx.durum);
    TEST_ASSERT_EQUAL_HEX8(IS_YOK_ROBOT, kx.sahip);
    TEST_ASSERT_EQUAL_UINT16(3U, kx.adim);
    TEST_ASSERT_EQUAL_UINT8(1U, kx.askiya_sayisi);
    TEST_ASSERT_EQUAL_UINT16(0U, kx.askiya_lehine);
    TEST_ASSERT_EQUAL_UINT32(askiya + 1U, g_is.askiya);
    TEST_ASSERT_FALSE(is_askiya_al(x, (uint16_t)(kx.epoch - 1U), h->id, 3U));   /* eski epoch */

    h->job_id = 0U;
    h->state = HNG_RDURUM_IDLE;
    n->job_id = 0U;
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);
    TEST_ASSERT_EQUAL_HEX8(h->id, is_oku(j).sahip);
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(x).durum);              /* askidaki is devam eder */
    TEST_ASSERT_EQUAL_HEX8(n->id, is_oku(x).sahip);
    TEST_ASSERT_EQUAL_UINT8(1U, is_oku(x).askiya_sayisi);
}

typedef struct
{
    const char *ad;
    uint8_t     x_tur;
    uint8_t     x_oncelik;
    uint8_t     x_etkin;
    uint8_t     x_askiya;
    uint8_t     x_urun_robotta;
    uint8_t     j_oncelik;
    uint8_t     j_red;          /* j HAZMAT robotunu reddetmis */
    uint8_t     h_batarya;
    uint8_t     istek;          /* beklenen */
} kesme_satir_t;

static const kesme_satir_t kesmeler[] = {
    { "normal is HAZMAT isi icin kesilir",
      IS_TUR_YERLESTIR, IS_ONC_NORMAL, IS_ONC_NORMAL, 0U, 0U, IS_ONC_HAZMAT, 0U, 100U, 1U },
    { "yaslanmis normal is de HAZMAT icin kesilir",
      IS_TUR_YERLESTIR, IS_ONC_NORMAL, IS_ONC_HAZMAT, 0U, 0U, IS_ONC_HAZMAT, 0U, 100U, 1U },
    { "esit temel oncelik kesmez",
      IS_TUR_YERLESTIR, IS_ONC_HAZMAT, IS_ONC_HAZMAT, 0U, 0U, IS_ONC_HAZMAT, 0U, 100U, 0U },
    { "yaslanarak one gecmis is kesilmez",
      IS_TUR_COUNT, IS_ONC_SAYIM, IS_ONC_HAZMAT, 0U, 0U, IS_ONC_NORMAL, 0U, 100U, 0U },
    { "sayim isi kimseyi kesmez",
      IS_TUR_YERLESTIR, IS_ONC_SAYIM, IS_ONC_SAYIM, 0U, 0U, IS_ONC_SAYIM, 0U, 100U, 0U },
    { "urun robottayken kesilmez",
      IS_TUR_YERLESTIR, IS_ONC_NORMAL, IS_ONC_NORMAL, 0U, 1U, IS_ONC_HAZMAT, 0U, 100U, 0U },
    { "sabit istasyon isi (LOAD) kesilmez",
      IS_TUR_LOAD, IS_ONC_NORMAL, IS_ONC_NORMAL, 0U, 0U, IS_ONC_HAZMAT, 0U, 100U, 0U },
    { "sabit istasyon isi (INSPECT) kesilmez",
      IS_TUR_INSPECT, IS_ONC_NORMAL, IS_ONC_NORMAL, 0U, 0U, IS_ONC_HAZMAT, 0U, 100U, 0U },
    { "iki kez askiya alinan is artik kesilmez",
      IS_TUR_YERLESTIR, IS_ONC_NORMAL, IS_ONC_NORMAL, DSP_ASKIYA_AZAMI, 0U, IS_ONC_HAZMAT, 0U, 100U, 0U },
    { "bekleyen isi reddetmis robot istenmez",
      IS_TUR_YERLESTIR, IS_ONC_NORMAL, IS_ONC_NORMAL, 0U, 0U, IS_ONC_HAZMAT, 1U, 100U, 0U },
    { "bataryasi yetmeyen robot istenmez",
      IS_TUR_YERLESTIR, IS_ONC_NORMAL, IS_ONC_NORMAL, 0U, 0U, IS_ONC_HAZMAT, 0U, 19U, 0U },
};

/* Raftaki ilk urunu robota aldirir (envanter: TASINIYOR). */
static uint16_t urunu_robota_al(uint8_t robot)
{
    static urun_t urunler[ENV_URUN_AZAMI];
    uint32_t i;
    uint16_t id = 0U;

    TEST_ASSERT_TRUE(env_kopyala(urunler, NULL));
    for (i = 0U; (i < ENV_URUN_AZAMI) && (id == 0U); i++)
    {
        if ((urunler[i].id != 0U) && (urunler[i].durum == URUN_RAFTA))
        {
            TEST_ASSERT_TRUE(env_al(urunler[i].id, robot, urunler[i].dugum));
            id = urunler[i].id;
        }
    }
    TEST_ASSERT_NOT_EQUAL(0U, id);
    return id;
}

static void test_preemption_kosullari(void)
{
    uint32_t s;

    for (s = 0U; s < (sizeof(kesmeler) / sizeof(kesmeler[0])); s++)
    {
        kesme_satir_t const *const c = &kesmeler[s];
        robot_t *h;
        uint16_t x;
        uint16_t j;
        uint32_t uyari;
        is_tablosu_t *t;

        sifirla();
        h = robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_YAKIN);
        h->battery_pct = c->h_batarya;
        x = is_ekle(c->x_tur, c->x_oncelik, C_NORMAL, 0U, 0U);
        suruyor_yap(x, h);
        j = is_ekle(IS_TUR_PICK, c->j_oncelik, C_HAZMAT_IS, 5U, 0U);
        t = is_tablosu_kilitle();
        TEST_ASSERT_NOT_NULL(t);
        bul(t, x)->etkin_oncelik = c->x_etkin;
        bul(t, x)->askiya_sayisi = c->x_askiya;
        bul(t, x)->urun_id = (c->x_urun_robotta != 0U) ? urunu_robota_al(h->id) : 0U;
        bul(t, j)->red_maskesi = (c->j_red != 0U) ? 1U : 0U;
        is_tablosu_birak();
        uyari = dunya_uyari_sayisi();

        tur();
        TEST_ASSERT_EQUAL_UINT16_MESSAGE((c->istek != 0U) ? j : 0U, is_oku(x).askiya_lehine, c->ad);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(uyari + c->istek, dunya_uyari_sayisi(), c->ad);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(c->istek, ozet().askiya_istek, c->ad);
    }
}

/* Istek; robot kabul etmeden: bekleyen is baska robot bulursa, kesilen is
 * biterse ya da sure dolarsa geri alinir. Robot reddederse (urun robotta)
 * istek kalkar. */
static void istek_kur(robot_t **h, uint16_t *x, uint16_t *j)
{
    sifirla();
    *h = robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_YAKIN);
    *x = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 9U, 0U);   /* siparisli: biten is silinmez */
    suruyor_yap(*x, *h);
    *j = is_ekle(IS_TUR_PICK, IS_ONC_HAZMAT, C_HAZMAT_IS, 5U, 0U);
    tur();
    TEST_ASSERT_EQUAL_UINT16(*j, is_oku(*x).askiya_lehine);
}

static void test_istek_geri_alinir(void)
{
    robot_t *h;
    uint16_t x;
    uint16_t j;
    uint32_t uyari;
    uint32_t red;
    is_t kx;

    /* 1. bekleyen is baska robot buldu: istek ayni turda geri alinir, robot
     *    sonra kabul etmek isterse reddedilir ve isine devam eder */
    istek_kur(&h, &x, &j);
    robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_KOMSU);
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);
    kx = is_oku(x);
    TEST_ASSERT_EQUAL_UINT16(0U, kx.askiya_lehine);
    TEST_ASSERT_EQUAL_UINT32(1U, ozet().askiya_geri);
    TEST_ASSERT_FALSE(is_askiya_al(x, kx.epoch, h->id, 1U));
    TEST_ASSERT_EQUAL_UINT8(IS_IN_PROGRESS, is_oku(x).durum);

    /* 2. kesilen is bitti */
    istek_kur(&h, &x, &j);
    TEST_ASSERT_TRUE(is_bitir(x, is_oku(x).epoch, h->id, IS_SONUC_TAMAM));
    tur();
    TEST_ASSERT_EQUAL_UINT16(0U, is_oku(x).askiya_lehine);
    TEST_ASSERT_EQUAL_UINT32(1U, ozet().askiya_geri);

    /* 3. robot guvenli noktaya zamaninda varmadi: istek dusurulur, sonraki
     *    turda yeniden istenir (robot yeniden uyarilir) */
    istek_kur(&h, &x, &j);
    uyari = dunya_uyari_sayisi();
    while (ozet().askiya_geri == 0U)
    {
        TEST_ASSERT_TRUE(simdi < (T0_MS + DSP_ASKIYA_BEKLEME_MS + 1000U));
        tur();
    }
    TEST_ASSERT_TRUE(simdi >= (T0_MS + DSP_ASKIYA_BEKLEME_MS));
    TEST_ASSERT_EQUAL_UINT32(uyari, dunya_uyari_sayisi());
    tur();
    TEST_ASSERT_EQUAL_UINT16(j, is_oku(x).askiya_lehine);
    TEST_ASSERT_EQUAL_UINT32(uyari + 1U, dunya_uyari_sayisi());
    TEST_ASSERT_EQUAL_UINT32(2U, ozet().askiya_istek);

    /* 4. robot reddeder (urunu aldi): istek kalkar, is suruyor */
    istek_kur(&h, &x, &j);
    red = g_is.askiya_red;
    TEST_ASSERT_TRUE(is_askiya_reddet(x, is_oku(x).epoch, h->id));
    TEST_ASSERT_EQUAL_UINT16(0U, is_oku(x).askiya_lehine);
    TEST_ASSERT_EQUAL_UINT8(IS_IN_PROGRESS, is_oku(x).durum);
    TEST_ASSERT_EQUAL_UINT32(red + 1U, g_is.askiya_red);
    TEST_ASSERT_FALSE(is_askiya_reddet(x, is_oku(x).epoch, h->id));    /* istek yok */
}

/* ---- Bekleme olcumu (dokuman: starvation telemetride gorunur) ------------ */

static void test_hazmat_bekleme_olcumu(void)
{
    dsp_ozet_t o;

    (void)is_ekle(IS_TUR_PICK, IS_ONC_HAZMAT, C_HAZMAT_IS, 5U, 45000U);
    (void)is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 90000U);
    (void)is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 10000U);
    tur();
    o = ozet();
    TEST_ASSERT_EQUAL_UINT32(45000U, o.en_uzun_hazmat_bekleme_ms);
    TEST_ASSERT_EQUAL_UINT32(90000U, o.en_uzun_bekleme_ms);
    TEST_ASSERT_EQUAL_UINT32(2U, o.alarm);      /* 30 s'yi asan iki is */
    TEST_ASSERT_EQUAL_UINT16(3U, o.bekleyen_is);
}

/* ---- Depo modlari (F5, dokuman "Modlar") --------------------------------- */

static void modlari_ver(uint8_t d0, uint8_t d1, uint8_t d2)
{
    uint8_t const m[HNG_DEPO_SAYISI] = { d0, d1, d2 };

    dispatcher_depo_modlari(m);
}

static void mod_kur(uint8_t depo, uint8_t mod)
{
    uint8_t m[HNG_DEPO_SAYISI] = { HNG_MOD_NORMAL, HNG_MOD_NORMAL, HNG_MOD_NORMAL };

    m[depo] = mod;
    dispatcher_depo_modlari(m);
}

/* Isin hedef deposu (kontrol istasyonu) BAKIM/YANGIN/SIZINTI iken, kurala
 * uymayan robota atama yapilmaz; mod kalkinca atanir. */
static void test_mod_atama_kurallari(void)
{
    uint8_t const hd = harita_depo(harita_kontrol());
    uint16_t j;
    robot_t *t;

    TEST_ASSERT_LESS_THAN_UINT8(HNG_DEPO_SAYISI, hd);

    /* BAKIM: o depoya hic atama yok (HAZMAT robot dahil) */
    t = robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_YAKIN);
    (void)t;
    j = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 0U);
    mod_kur(hd, HNG_MOD_BAKIM);
    tur();
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_PENDING, is_oku(j).durum);
    modlari_ver(HNG_MOD_NORMAL, HNG_MOD_NORMAL, HNG_MOD_NORMAL);
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);

    /* YANGIN: CARRY gerektiren is atanmaz (yalnizca MOVE/SCAN/DETECT) */
    sifirla();
    (void)robot_ekle(HNG_ROBOT_TASIYICI, C_NORMAL, YER_YAKIN);
    j = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 0U);
    mod_kur(hd, HNG_MOD_YANGIN);
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_PENDING, is_oku(j).durum);

    /* SIZINTI: HAZMAT olmayan robot durur; HAZMAT robot ayni isi alir */
    mod_kur(hd, HNG_MOD_SIZINTI);
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_PENDING, is_oku(j).durum);
    t = robot_ekle(HNG_ROBOT_HAZMAT, C_HAZMAT, YER_UZAK);
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);
    TEST_ASSERT_EQUAL_UINT8(t->id, is_oku(j).sahip);

    /* Ilgisiz depodaki mod atamayi etkilemez */
    sifirla();
    (void)robot_ekle(HNG_ROBOT_TASIYICI, C_NORMAL, YER_YAKIN);
    j = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 0U);
    {
        uint8_t d;
        uint8_t const kd = harita_depo(harita_giris());

        for (d = 0U; d < HNG_DEPO_SAYISI; d++)
        {
            if ((d != hd) && (d != kd))
            {
                mod_kur(d, HNG_MOD_BAKIM);
            }
        }
    }
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);
    modlari_ver(HNG_MOD_NORMAL, HNG_MOD_NORMAL, HNG_MOD_NORMAL);
}

/* Robotun efektif yetenegi CAPS_OVERRIDE ile duserse is atanmaz. */
static void test_caps_override_atama(void)
{
    robot_t *const r = robot_ekle(HNG_ROBOT_TASIYICI, C_NORMAL, YER_YAKIN);
    uint16_t const j = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 0U);

    r->caps_override = HNG_CAP_MOVE;
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_PENDING, is_oku(j).durum);
    r->caps_override = HNG_CAP_HEPSI;
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);
}

/* Mod isi kesti (IS_SONUC_MOD): yeniden kuyruga girer, deneme sayilmaz,
 * robot reddedenler listesine eklenmez. */
static void test_mod_kesintisi_yeniden_kuyruk(void)
{
    robot_t *const r = robot_ekle(HNG_ROBOT_TASIYICI, C_NORMAL, YER_YAKIN);
    uint16_t const j = is_ekle(IS_TUR_YERLESTIR, IS_ONC_NORMAL, C_NORMAL, 0U, 0U);   /* siparissiz: bagimsiz_isler isler */
    uint16_t epoch;
    is_t k;

    suruyor_yap(j, r);
    epoch = is_oku(j).epoch;
    mod_kur(harita_depo(harita_kontrol()), HNG_MOD_YANGIN);
    TEST_ASSERT_TRUE(is_bitir(j, epoch, r->id, IS_SONUC_MOD));
    r->job_id = 0U;
    r->state = HNG_RDURUM_IDLE;
    tur();
    k = is_oku(j);
    TEST_ASSERT_EQUAL_UINT8(IS_PENDING, k.durum);
    TEST_ASSERT_EQUAL_UINT8(0U, k.deneme);
    TEST_ASSERT_EQUAL_HEX16(0U, k.red_maskesi);
    TEST_ASSERT_TRUE(k.epoch > epoch);
    TEST_ASSERT_EQUAL_UINT32(1U, ozet().mod_kesti);

    modlari_ver(HNG_MOD_NORMAL, HNG_MOD_NORMAL, HNG_MOD_NORMAL);
    tur();
    TEST_ASSERT_EQUAL_UINT8(IS_ASSIGNED, is_oku(j).durum);
    TEST_ASSERT_EQUAL_UINT8(r->id, is_oku(j).sahip);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_tabloda_yabanci_is_yok);
    RUN_TEST(test_robot_secimi);
    RUN_TEST(test_yaslanma_kademeleri);
    RUN_TEST(test_atama_sirasi);
    RUN_TEST(test_preemption_akisi);
    RUN_TEST(test_preemption_kosullari);
    RUN_TEST(test_istek_geri_alinir);
    RUN_TEST(test_hazmat_bekleme_olcumu);
    RUN_TEST(test_mod_atama_kurallari);
    RUN_TEST(test_caps_override_atama);
    RUN_TEST(test_mod_kesintisi_yeniden_kuyruk);
    return UNITY_END();
}
