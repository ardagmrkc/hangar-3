/* davranis.c testleri (F4): siparisli butun dunyada her robot her adimda
 * fiziksel sinirlar icinde kalir ve yalnizca gecilebilir hucrelerde
 * bulunur; E-STOP robotlari ayni adimda durdurur; arizali ya da MOVE'u
 * kaldirilmis robot yatayda gitmez; batarya yolla azalir, dusukte robot
 * sarja gider; ayni tohum ayni hareketi verir; Dispatcher isin
 * birakilmasini isterse (preemption) robot urunu almadiysa hucre merkezinde
 * birakir, aldiysa reddeder; askiya alinan siparis yine teslim edilir.
 * F5: YANGIN'da tasiyici urunu bulundugu hucreye birakir ve tahliye olur,
 * yangin bitince urun yerden alinip siparis teslim edilir; SIZINTI/BAKIM'da
 * MOVE'suz robot a_max ile yavaslayarak durur. */
#include "unity.h"
#include "dunya_host.h"
#include "dispatcher.h"
#include "is_tablosu.h"
#include "envanter.h"
#include "harita.h"
#include "kilit.h"
#include "olcum_host.h"
#include "planlayici.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void setUp(void) {}
void tearDown(void) {}

#define DT              KIN_ADIM_MS
#define DV              ((KIN_A_MAX * KIN_ADIM_MS) / 1000U)
#define ADIM(ms)        ((ms) / DT)     /* ms'lik sure kac adim */
#define SIPARIS_ARALIK  3000U
#define AKTIF_AZAMI     8U

typedef struct
{
    uint32_t yol_mm[HNG_AZAMI_ROBOT];       /* |dx| + |dy| + |dz| toplami */
    uint32_t yatay_mm[HNG_AZAMI_ROBOT];
    int32_t  z_en_cok[HNG_AZAMI_ROBOT];
    uint32_t durum[HNG_AZAMI_ROBOT];        /* bit: HNG_RDURUM_* */
} ozet_t;

static dunya_t w;
static ozet_t oz;
static uint32_t rng;
static uint32_t son_siparis;

static uint32_t xs(void)
{
    uint32_t x = rng;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    rng = x;
    return x;
}

static void kur(uint32_t tohum)
{
    dunya_kur(&w, tohum);
    (void)memset(&oz, 0, sizeof(oz));
    rng = (tohum * 2654435761U) + 1U;
    son_siparis = 0U;
}

/* Ihlalde robotu, zamani ve iki adimin degerlerini yazar. */
static void sinir(uint32_t kosul, const robot_t *o, const robot_t *r, const char *ne)
{
    if (kosul == 0U)
    {
        static char msj[256];

        (void)snprintf(msj, sizeof(msj),
                       "%s: robot %02X tip %u t=%lu ms durum %u->%u konum (%ld,%ld,%ld)->(%ld,%ld,%ld) "
                       "hiz (%d,%d,%d)->(%d,%d,%d)", ne, r->id, r->type, (unsigned long)w.simdi_ms,
                       o->state, r->state, (long)o->pos.x_mm, (long)o->pos.y_mm, (long)o->pos.z_mm,
                       (long)r->pos.x_mm, (long)r->pos.y_mm, (long)r->pos.z_mm, o->vx, o->vy, o->vz,
                       r->vx, r->vy, r->vz);
        TEST_FAIL_MESSAGE(msj);
    }
}

static uint32_t ucan(const robot_t *r)
{
    return (r->type == HNG_ROBOT_SAYIM) ? 1U : 0U;
}

/* SIPARIS_ARALIK'ta bir, ayni anda en fazla AKTIF_AZAMI siparis. */
static void siparis_ver(void)
{
    dsp_ozet_t o;

    TEST_ASSERT_TRUE(dispatcher_ozet(&o));
    if (((w.simdi_ms - son_siparis) >= SIPARIS_ARALIK) &&
        ((o.siparis_alinan - o.siparis_teslim - o.siparis_basarisiz) < AKTIF_AZAMI))
    {
        uint8_t const sku = (uint8_t)(xs() % ENV_SKU_SAYISI);
        uint16_t const km = (uint16_t)(1U + (xs() % 120U));

        TEST_ASSERT_EQUAL_UINT8(DSP_SONUC_TAMAM, dispatcher_komut(DSP_KOMUT_SIPARIS, sku, km, w.simdi_ms));
        son_siparis = w.simdi_ms;
    }
}

/* Bir adim; her robotun sinirlarini denetler ve ozete ekler. */
static void adim(uint32_t izin)
{
    robot_t once[HNG_AZAMI_ROBOT];
    uint8_t k;

    (void)memcpy(once, w.robotlar, sizeof(once));
    dunya_adim(&w, izin, NULL);

    for (k = 0U; k < w.adet; k++)
    {
        robot_t const *r = &w.robotlar[k];
        robot_t const *o = &once[k];
        dv_tip_t const t = davranis_tip(r->type);
        dugum_t const hucre = harita_konumdan(r->pos);
        uint32_t yatay;
        int32_t dx;
        int32_t dy;
        int32_t dz;

        /* Haritada ve gecilebilir hucrede. Sabit robotlar istasyonunda
         * (kontrol, teslim yuvasi) durur; drone havada raflarin ustunde
         * olabilir. */
        sinir(hucre != (dugum_t)HRT_YOK, o, r, "haritanin disinda");
        if (davranis_sabit(r->type) == 0U)
        {
            uint8_t const gecilir = ((ucan(r) != 0U) && (r->pos.z_mm > 0)) ? harita_gecilir(hucre, 1U)
                                                                            : harita_gecilir(hucre, 0U);
            sinir(gecilir, o, r, "gecilemeyen hucrede");
        }
        sinir((r->pos.z_mm >= 0) && (r->pos.z_mm <= t.z_azami), o, r, "z siniri");

        /* Hiz sinirlari: yatay ve dikey ayri parcalarda. */
        yatay = kin_karekok((uint64_t)(((int64_t)r->vx * r->vx) + ((int64_t)r->vy * r->vy)));
        sinir(yatay <= t.v_yatay, o, r, "yatay hiz");
        sinir((uint32_t)abs(r->vz) <= t.v_dikey, o, r, "dikey hiz");

        /* a_max: her bilesen adim basina en fazla dv (+1 yuvarlama). E-STOP
         * haric: sanal motor surucusu hizi aninda sifirlar (asagida). */
        sinir((izin == 0U) ||
              (((uint32_t)abs(r->vx - o->vx) <= (DV + 1U)) && ((uint32_t)abs(r->vy - o->vy) <= (DV + 1U)) &&
               ((uint32_t)abs(r->vz - o->vz) <= (DV + 1U))), o, r, "ivme");

        /* Konum degisimi hizla tutarli. */
        dx = abs(r->pos.x_mm - o->pos.x_mm);
        dy = abs(r->pos.y_mm - o->pos.y_mm);
        dz = abs(r->pos.z_mm - o->pos.z_mm);
        sinir((uint32_t)(dx + dy) <= ((((uint32_t)t.v_yatay * DT) / 1000U) + 2U), o, r, "yatay adim");
        sinir((uint32_t)dz <= ((((uint32_t)t.v_dikey * DT) / 1000U) + 1U), o, r, "dikey adim");

        /* E-STOP: ayni adimda sifir hiz ve STOPPED (FAULT korunur). */
        if (izin == 0U)
        {
            TEST_ASSERT_EQUAL_INT16(0, r->vx);
            TEST_ASSERT_EQUAL_INT16(0, r->vy);
            TEST_ASSERT_EQUAL_INT16(0, r->vz);
            TEST_ASSERT_EQUAL_INT32(o->pos.x_mm, r->pos.x_mm);
            TEST_ASSERT_EQUAL_INT32(o->pos.y_mm, r->pos.y_mm);
            TEST_ASSERT_EQUAL_INT32(o->pos.z_mm, r->pos.z_mm);
            TEST_ASSERT_TRUE((r->state == HNG_RDURUM_STOPPED) || (r->state == HNG_RDURUM_FAULT));
        }

        oz.yol_mm[k] += (uint32_t)(dx + dy + dz);
        oz.yatay_mm[k] += (uint32_t)(dx + dy);
        if (r->pos.z_mm > oz.z_en_cok[k])
        {
            oz.z_en_cok[k] = r->pos.z_mm;
        }
        oz.durum[k] |= 1U << r->state;
    }
}

static void surdur(uint32_t sure_ms, uint32_t siparisli)
{
    uint32_t const bitis = w.simdi_ms + sure_ms;

    while (w.simdi_ms < bitis)
    {
        if (siparisli != 0U)
        {
            siparis_ver();
        }
        adim(1U);
    }
}

#define GORULDU(k, d)   ((oz.durum[(k)] & (1U << (d))) != 0U)

static void test_siparisli_dunyada_fiziksel_sinirlar(void)
{
    static const uint32_t tohumlar[] = { 73U, 1U };
    uint32_t i;

    for (i = 0U; i < (sizeof(tohumlar) / sizeof(tohumlar[0])); i++)
    {
        uint32_t catal = 0U;
        uint32_t drone_ucus = 0U;
        uint32_t calisan = 0U;
        uint8_t k;
        dsp_ozet_t o;

        kur(tohumlar[i]);
        (void)memset(&g_olcum_host, 0, sizeof(g_olcum_host));
        surdur(600000U, 1U);         /* 10 dakika */
        /* F8: bir planlayici isindeki arama sayisi: yanasma 1 + yol 1
         * (PLAN_IS_AZAMI_BFS). Robotlar birbirinin uzerinden gectigi icin
         * tikanma / geri cekilme aramasi yok; once robot adiminda 8'e
         * cikabiliyordu. */
        printf("tohum %u: %u arama, adimda en cok %u\n", (unsigned)tohumlar[i],
               (unsigned)g_olcum_host.bfs, (unsigned)g_olcum_host.is_bfs_max);
        TEST_ASSERT_TRUE(g_olcum_host.bfs > 0U);
        TEST_ASSERT_TRUE(g_olcum_host.is_bfs_max <= PLAN_IS_AZAMI_BFS);

        for (k = 0U; k < w.adet; k++)
        {
            robot_t const *r = &w.robotlar[k];

            if (davranis_sabit(r->type) != 0U)
            {
                TEST_ASSERT_EQUAL_UINT32(0U, oz.yatay_mm[k]);    /* yerinden ayrilmaz */
            }
            if ((r->type == HNG_ROBOT_TASIYICI) && (oz.z_en_cok[k] >= 1500))
            {
                catal++;                /* raf seviyesine kalkti */
            }
            if ((ucan(r) != 0U) && (oz.z_en_cok[k] == DV_UCUS_Z_MM))
            {
                drone_ucus++;
            }
            if (GORULDU(k, HNG_RDURUM_WORKING))
            {
                calisan++;
            }
        }
        TEST_ASSERT_TRUE(catal > 0U);
        TEST_ASSERT_TRUE(drone_ucus > 0U);
        TEST_ASSERT_TRUE(calisan >= 4U);
        TEST_ASSERT_TRUE(dispatcher_ozet(&o));
        TEST_ASSERT_TRUE(o.siparis_teslim > 0U);
        TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
    }
}

/* F8: robotun yol aramalari planlayicida (plan_is.c asamalari). Planlayici
 * senkron calisinca (istek konunca is hemen biter, robot sonucu ayni adimda
 * alir) 10 dakikalik siparisli dunyanin izi (yatay yol + son konumlar) ve
 * arama sayisi sabittir: davranisi istemeden degistiren her degisiklik
 * burada yakalanir. Davranis bilerek degistirilirse izler guncellenir
 * (son degisiklik: robotlar birbirinin uzerinden gecer, F8). */
static void test_planlayici_senkron_davranis_izi(void)
{
    static const uint32_t tohumlar[] = { 73U, 1U };
    static const uint32_t izler[] = { 0x8F61A592U, 0x3C17E210U };
    static const uint32_t aramalar[] = { 286U, 302U };
    uint32_t i;

    for (i = 0U; i < (sizeof(tohumlar) / sizeof(tohumlar[0])); i++)
    {
        uint32_t iz = 0U;
        uint8_t k;

        kur(tohumlar[i]);
        planlayici_senkron(1U);
        (void)memset(&g_olcum_host, 0, sizeof(g_olcum_host));
        surdur(600000U, 1U);
        planlayici_senkron(0U);
        for (k = 0U; k < w.adet; k++)
        {
            iz = (iz * 31U) + oz.yatay_mm[k] + (uint32_t)w.robotlar[k].pos.x_mm +
                 (uint32_t)w.robotlar[k].pos.y_mm;
        }
        printf("tohum %u: iz 0x%08X, %u arama\n", (unsigned)tohumlar[i], (unsigned)iz,
               (unsigned)g_olcum_host.bfs);
        TEST_ASSERT_EQUAL_HEX32(izler[i], iz);
        TEST_ASSERT_EQUAL_UINT32(aramalar[i], g_olcum_host.bfs);
    }
}

static void test_estop_ayni_adimda_durdurur(void)
{
    uint32_t i;
    uint32_t hareketli = 0U;
    pos_t donmus[HNG_AZAMI_ROBOT];
    uint8_t k;

    kur(73U);
    /* Robotlar hareket halindeyken yakala. */
    for (i = 0U; (i < ADIM(200000U)) && (hareketli < 3U); i++)
    {
        siparis_ver();
        adim(1U);
        hareketli = 0U;
        for (k = 0U; k < w.adet; k++)
        {
            if ((w.robotlar[k].vx != 0) || (w.robotlar[k].vy != 0) || (w.robotlar[k].vz != 0))
            {
                hareketli++;
            }
        }
    }
    TEST_ASSERT_TRUE(hareketli >= 3U);

    adim(0U);                   /* hiz, konum, durum adim() icinde denetlenir */
    for (k = 0U; k < w.adet; k++)
    {
        donmus[k] = w.robotlar[k].pos;
    }
    for (i = 0U; i < ADIM(10000U); i++)
    {
        adim(0U);
    }
    for (k = 0U; k < w.adet; k++)
    {
        TEST_ASSERT_EQUAL_MEMORY(&donmus[k], &w.robotlar[k].pos, sizeof(pos_t));
    }

    /* Izin donunce (F7: guvenli E-STOP kaldirma) sifir hizdan devam. */
    hareketli = 0U;
    for (i = 0U; (i < ADIM(20000U)) && (hareketli == 0U); i++)
    {
        adim(1U);
        for (k = 0U; k < w.adet; k++)
        {
            if ((w.robotlar[k].vx != 0) || (w.robotlar[k].vy != 0) || (w.robotlar[k].vz != 0))
            {
                hareketli = 1U;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1U, hareketli);
    surdur(60000U, 1U);
}

/* Ilk hareketli TASIYICI (filo_uret: kayit 0). */
static uint8_t ilk_tasiyici(void)
{
    uint8_t k;

    for (k = 0U; k < w.adet; k++)
    {
        if (w.robotlar[k].type == HNG_ROBOT_TASIYICI)
        {
            return k;
        }
    }
    TEST_FAIL_MESSAGE("tasiyici yok");
    return 0U;
}

static void test_arizali_robot_hareket_etmez(void)
{
    uint8_t k;
    pos_t p0;

    kur(73U);
    k = ilk_tasiyici();
    w.robotlar[k].state = HNG_RDURUM_FAULT;
    p0 = w.robotlar[k].pos;
    surdur(180000U, 1U);
    TEST_ASSERT_EQUAL_UINT8(HNG_RDURUM_FAULT, w.robotlar[k].state);
    TEST_ASSERT_EQUAL_MEMORY(&p0, &w.robotlar[k].pos, sizeof(pos_t));
    TEST_ASSERT_EQUAL_UINT16(0U, w.robotlar[k].job_id);
    TEST_ASSERT_EQUAL_UINT32(0U, oz.yol_mm[k]);
}

static void test_move_kaldirilan_robot_yatayda_gitmez(void)
{
    uint8_t k;
    pos_t p0;

    kur(1U);
    k = ilk_tasiyici();
    w.robotlar[k].caps_override = (uint16_t)~HNG_CAP_MOVE;
    p0 = w.robotlar[k].pos;
    surdur(180000U, 1U);
    TEST_ASSERT_EQUAL_UINT32(0U, oz.yatay_mm[k]);
    TEST_ASSERT_EQUAL_INT32(p0.x_mm, w.robotlar[k].pos.x_mm);
    TEST_ASSERT_EQUAL_INT32(p0.y_mm, w.robotlar[k].pos.y_mm);
}

/* Batarya her DV_MESAFE_BASINA_YUZDE mm'de %1 duser (sarj olmayanlar). */
static void test_batarya_yolla_azalir(void)
{
    uint8_t bas[HNG_AZAMI_ROBOT];
    uint32_t denetlenen = 0U;
    uint8_t k;

    kur(73U);
    for (k = 0U; k < w.adet; k++)
    {
        bas[k] = w.robotlar[k].battery_pct;
    }
    surdur(600000U, 1U);
    for (k = 0U; k < w.adet; k++)
    {
        robot_t const *r = &w.robotlar[k];

        if (davranis_sabit(r->type) != 0U)
        {
            TEST_ASSERT_EQUAL_UINT8(100U, r->battery_pct);
        }
        else if ((w.davranis[k].sayac.sarj == 0U) && (r->state != HNG_RDURUM_CHARGING))
        {
            int32_t const dusen = (int32_t)bas[k] - (int32_t)r->battery_pct;
            int32_t const beklenen = (int32_t)(oz.yol_mm[k] / DV_MESAFE_BASINA_YUZDE);

            TEST_ASSERT_INT32_WITHIN(1, beklenen, dusen);
            if (oz.yol_mm[k] > (2U * DV_MESAFE_BASINA_YUZDE))
            {
                denetlenen++;
            }
        }
        else
        {
            /* sarj oldu: azalma yolla birebir degil */
        }
    }
    TEST_ASSERT_TRUE(denetlenen >= 3U);
}

/* Sarj esiginin altindaki bos robot sarja gider, dolar, ChargeSem'i geri
 * verir. */
static void test_dusuk_bataryali_bos_robot_sarja_gider(void)
{
    uint8_t k;
    uint32_t i;
    uint32_t sarjda = 0U;

    kur(73U);
    k = ilk_tasiyici();
    w.robotlar[k].battery_pct = (uint8_t)(DV_SARJ_ESIGI - 5U);
    for (i = 0U; (i < ADIM(240000U)) && (w.robotlar[k].battery_pct < 100U); i++)
    {
        adim(1U);
        if (w.robotlar[k].state == HNG_RDURUM_CHARGING)
        {
            sarjda++;
            TEST_ASSERT_EQUAL_UINT8(HRT_SARJ, harita_tur(harita_konumdan(w.robotlar[k].pos)));
        }
    }
    TEST_ASSERT_TRUE(sarjda > 0U);
    TEST_ASSERT_EQUAL_UINT8(100U, w.robotlar[k].battery_pct);
    TEST_ASSERT_EQUAL_UINT32(1U, w.davranis[k].sayac.sarj);

    /* Dolunca istasyondan ayrilir: semaforlar baslangica doner. */
    surdur(30000U, 0U);
    TEST_ASSERT_EQUAL_UINT8(0U, w.davranis[k].sarj_alindi);
    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        uint32_t tutan = 0U;
        uint8_t j;

        for (j = 0U; j < w.adet; j++)
        {
            if ((w.davranis[j].sarj_alindi != 0U) && (w.davranis[j].sarj_depo == i))
            {
                tutan++;
            }
        }
        TEST_ASSERT_EQUAL_UINT32(KAYNAK_SARJ_BASLANGIC, kaynak_bos((kaynak_id_t)(KAYNAK_SARJ_A + i)) + tutan);
    }
}

/* Is ve urun kimlikleri dunya yeniden kurulunca bilerek sifirlanmaz
 * (is_tablosu_sifirla, env_baslat: eski filodan gec gelen yazma yeni isle
 * karismasin); hareketi belirleyen alanlar karsilastirilir. */
static void hareket_alanlari(robot_t *r)
{
    r->job_id = 0U;
    r->job_epoch = 0U;
    r->pkg_id = 0U;
}

static void test_ayni_tohum_ayni_hareket(void)
{
    static robot_t ilk[HNG_AZAMI_ROBOT];
    uint8_t k;

    kur(999U);
    surdur(300000U, 1U);
    (void)memcpy(ilk, w.robotlar, sizeof(ilk));
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        hareket_alanlari(&ilk[k]);
    }

    kur(999U);
    surdur(300000U, 1U);
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        hareket_alanlari(&w.robotlar[k]);
    }
    TEST_ASSERT_EQUAL_MEMORY(ilk, w.robotlar, sizeof(ilk));

    /* Ayni filo, farkli siparis sirasi: farkli hareket. */
    kur(999U);
    rng ^= 0x5A5A5A5AU;
    surdur(300000U, 1U);
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        hareket_alanlari(&w.robotlar[k]);
    }
    TEST_ASSERT_TRUE(memcmp(ilk, w.robotlar, sizeof(ilk)) != 0);
}

static void test_parametreler(void)
{
    robot_t r;
    davranis_t d;

    TEST_ASSERT_EQUAL_UINT16(2000U, davranis_tip(HNG_ROBOT_GEZGIN).v_yatay);
    TEST_ASSERT_EQUAL_UINT16(800U, davranis_tip(HNG_ROBOT_AGIR).v_yatay);
    TEST_ASSERT_EQUAL_INT32(DV_UCUS_Z_MM, davranis_tip(HNG_ROBOT_SAYIM).z_azami);
    TEST_ASSERT_EQUAL_INT32(4500, davranis_tip(HNG_ROBOT_TASIYICI).z_azami);
    TEST_ASSERT_EQUAL_INT32(DV_YUKLEME_Z_MM, davranis_tip(HNG_ROBOT_YUKLEYICI).z_azami);
    TEST_ASSERT_EQUAL_UINT16(0U, davranis_tip(HNG_ROBOT_KONTROL).v_yatay);
    TEST_ASSERT_EQUAL_UINT16(0U, davranis_tip(HNG_ROBOT_TIP_SAYISI).v_yatay);
    TEST_ASSERT_EQUAL_UINT32(1U, davranis_sabit(HNG_ROBOT_KONTROL));
    TEST_ASSERT_EQUAL_UINT32(1U, davranis_sabit(HNG_ROBOT_YUKLEYICI));
    TEST_ASSERT_EQUAL_UINT32(0U, davranis_sabit(HNG_ROBOT_SAYIM));

    /* En yuksek raf seviyesi catalli tasiyiciya erisilebilir. */
    {
        int32_t z_en_cok = 0;
        uint8_t i;

        for (i = 0U; i < harita_raf_sayisi(); i++)
        {
            if (harita_raf_z(harita_raf(i)) > z_en_cok)
            {
                z_en_cok = harita_raf_z(harita_raf(i));
            }
        }
        TEST_ASSERT_EQUAL_INT32(davranis_tip(HNG_ROBOT_TASIYICI).z_azami, z_en_cok);
    }

    kur(5U);
    r = w.robotlar[0];
    davranis_baslat(NULL, &r, 1U);
    davranis_baslat(&d, NULL, 1U);
    davranis_adim(NULL, &r, 0U, 1U, DT);
    davranis_adim(&d, NULL, 0U, 1U, DT);
    davranis_baslat(&d, &r, 0U);        /* tohum 0 ve id karisimi 0 olmasin */
    TEST_ASSERT_TRUE(d.rng != 0U);
}

/* ---- Preemption (robot tarafi) ------------------------------------------ */

#define LEHINE_ID       60000U      /* testin bekleyen isi: kimse yapamaz */

static is_t *is_bul(is_tablosu_t *t, uint16_t id)
{
    uint32_t i;
    is_t *j = NULL;

    for (i = 0U; (i < IS_AZAMI) && (j == NULL); i++)
    {
        if ((id != 0U) && (t->isler[i].id == id))
        {
            j = &t->isler[i];
        }
    }
    return j;
}

static is_t is_kopya(uint16_t id)
{
    is_tablosu_t *const t = is_tablosu_kilitle();
    is_t k;
    is_t const *j;

    (void)memset(&k, 0, sizeof(k));
    TEST_ASSERT_NOT_NULL(t);
    j = is_bul(t, id);
    if (j != NULL)
    {
        k = *j;
    }
    is_tablosu_birak();
    return k;
}

/* Dispatcher'in istegini taklit eder: kimsenin yapamayacagi bekleyen bir
 * is (sayim onceligi: kendisi kimseyi kesmez) ve x'te onun lehine istek. */
static void istek_yaz(uint16_t x)
{
    is_tablosu_t *const t = is_tablosu_kilitle();
    uint32_t i;
    uint32_t yazildi = 0U;

    TEST_ASSERT_NOT_NULL(t);
    for (i = 0U; (i < IS_AZAMI) && (yazildi == 0U); i++)
    {
        is_t *const j = &t->isler[i];

        if (j->id == 0U)
        {
            (void)memset(j, 0, sizeof(*j));
            j->id = LEHINE_ID;
            j->tur = IS_TUR_COUNT;
            j->durum = IS_PENDING;
            j->oncelik = IS_ONC_SAYIM;
            j->etkin_oncelik = IS_ONC_SAYIM;
            j->req_caps = (uint16_t)(HNG_CAP_LOAD | HNG_CAP_INSPECT | HNG_CAP_HAZMAT | HNG_CAP_HEAVY);
            j->kaynak = harita_kontrol();
            j->hedef = harita_kontrol();
            j->t_olusma_ms = w.simdi_ms;
            yazildi = 1U;
        }
    }
    TEST_ASSERT_TRUE(yazildi);
    is_bul(t, x)->askiya_lehine = LEHINE_ID;
    is_tablosu_birak();
}

static void lehine_sil(void)
{
    is_tablosu_t *const t = is_tablosu_kilitle();
    is_t *j;

    TEST_ASSERT_NOT_NULL(t);
    j = is_bul(t, LEHINE_ID);
    if (j != NULL)
    {
        (void)memset(j, 0, sizeof(*j));
    }
    is_tablosu_birak();
}

/* Tek siparis verir; siparis isini (urun alinmis ya da alinmamis) suren
 * robotu bekler. Dondurur: robot sirasi. */
static uint8_t siparis_isi_suren(uint32_t urunlu)
{
    uint32_t const bitis = w.simdi_ms + 600000U;
    uint8_t bulunan = 0xFFU;

    TEST_ASSERT_EQUAL_UINT8(DSP_SONUC_TAMAM, dispatcher_komut(DSP_KOMUT_SIPARIS, 1U, 20U, w.simdi_ms));
    while ((bulunan == 0xFFU) && (w.simdi_ms < bitis))
    {
        uint8_t k;

        adim(1U);
        for (k = 0U; k < w.adet; k++)
        {
            davranis_t const *const d = &w.davranis[k];

            if ((davranis_sabit(w.robotlar[k].type) == 0U) && (d->is_var != 0U) &&
                (d->mod == DV_MOD_IS) && (d->urun_alindi == urunlu) && (d->parca_aktif != 0U) &&
                (is_kopya(d->is.is_id).durum == IS_IN_PROGRESS) && (is_kopya(d->is.is_id).siparis_id != 0U))
            {
                bulunan = k;
            }
        }
    }
    TEST_ASSERT_NOT_EQUAL_UINT8(0xFFU, bulunan);
    return bulunan;
}

static void siparis_teslim_bekle(void)
{
    uint32_t const bitis = w.simdi_ms + 1200000U;
    dsp_ozet_t o;

    do
    {
        adim(1U);
        TEST_ASSERT_TRUE(dispatcher_ozet(&o));
    } while ((o.siparis_teslim == 0U) && (o.siparis_basarisiz == 0U) && (w.simdi_ms < bitis));
    TEST_ASSERT_EQUAL_UINT32(1U, o.siparis_teslim);
}

static void test_askiya_istegi_guvenli_noktada_birakilir(void)
{
    uint8_t k;
    uint16_t x;
    uint32_t const bitis_sinir = DSP_ASKIYA_BEKLEME_MS;
    uint32_t bas;
    robot_t const *r;

    kur(21U);
    dispatcher_otomatik_stok(0U);
    k = siparis_isi_suren(0U);
    r = &w.robotlar[k];
    x = w.davranis[k].is.is_id;
    istek_yaz(x);
    davranis_askiya_iste(&w.davranis[k]);
    TEST_ASSERT_EQUAL_UINT8(1U, w.davranis[k].askiya_istendi);

    /* Parca (hucre arasi hareket) yarida kesilmez: robot hucre merkezinde
     * isi birakir. */
    bas = w.simdi_ms;
    while ((w.davranis[k].sayac.askiya == 0U) && ((w.simdi_ms - bas) < bitis_sinir))
    {
        adim(1U);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, w.davranis[k].sayac.askiya);
    TEST_ASSERT_EQUAL_UINT8(0U, w.davranis[k].askiya_istendi);
    TEST_ASSERT_EQUAL_UINT8(0U, w.davranis[k].parca_aktif);
    TEST_ASSERT_EQUAL_UINT8(0U, w.davranis[k].urun_alindi);
    TEST_ASSERT_EQUAL_INT32(harita_merkez(harita_konumdan(r->pos)).x_mm, r->pos.x_mm);
    TEST_ASSERT_EQUAL_INT32(harita_merkez(harita_konumdan(r->pos)).y_mm, r->pos.y_mm);
    TEST_ASSERT_EQUAL_UINT8(1U, is_kopya(x).askiya_sayisi);
    TEST_ASSERT_EQUAL_UINT16(0U, is_kopya(x).askiya_lehine);
    /* ayni adimda Dispatcher yeniden atamis olabilir */
    TEST_ASSERT_TRUE((is_kopya(x).durum == IS_SUSPENDED) || (is_kopya(x).durum == IS_ASSIGNED) ||
                     (is_kopya(x).durum == IS_IN_PROGRESS));

    /* Askidaki is yeniden atanir, siparis teslim edilir. */
    lehine_sil();
    siparis_teslim_bekle();
    dispatcher_otomatik_stok(1U);
}

static void test_urun_robottayken_askiya_reddedilir(void)
{
    uint8_t k;
    uint16_t x;

    kur(22U);
    dispatcher_otomatik_stok(0U);
    k = siparis_isi_suren(1U);
    x = w.davranis[k].is.is_id;
    istek_yaz(x);
    davranis_askiya_iste(&w.davranis[k]);
    adim(1U);
    TEST_ASSERT_EQUAL_UINT32(1U, w.davranis[k].sayac.askiya_red);
    TEST_ASSERT_EQUAL_UINT32(0U, w.davranis[k].sayac.askiya);
    TEST_ASSERT_EQUAL_UINT16(0U, is_kopya(x).askiya_lehine);
    TEST_ASSERT_EQUAL_UINT8(IS_IN_PROGRESS, is_kopya(x).durum);
    TEST_ASSERT_EQUAL_UINT16(x, w.robotlar[k].job_id);
    TEST_ASSERT_EQUAL_UINT8(1U, w.davranis[k].urun_alindi);

    lehine_sil();
    siparis_teslim_bekle();
    dispatcher_otomatik_stok(1U);
}

/* Istek Dispatcher'da geri alinmis (tabloda istek yok): robot guvenli
 * noktada is_askiya_al'i reddedilir, isine devam eder. */
static void test_geri_alinan_istekte_robot_devam_eder(void)
{
    uint8_t k;
    uint16_t x;

    kur(23U);
    dispatcher_otomatik_stok(0U);
    k = siparis_isi_suren(0U);
    x = w.davranis[k].is.is_id;
    davranis_askiya_iste(&w.davranis[k]);
    {
        /* Robot ilk guvenli noktada (Dispatcher'in bekleme suresi icinde)
         * tetige bakar ve temizler. */
        uint32_t const bas = w.simdi_ms;

        while ((w.davranis[k].askiya_istendi != 0U) && ((w.simdi_ms - bas) < DSP_ASKIYA_BEKLEME_MS))
        {
            adim(1U);
        }
    }
    TEST_ASSERT_EQUAL_UINT8(0U, w.davranis[k].askiya_istendi);
    TEST_ASSERT_EQUAL_UINT32(0U, w.davranis[k].sayac.askiya);
    TEST_ASSERT_EQUAL_UINT8(0U, is_kopya(x).askiya_sayisi);
    TEST_ASSERT_EQUAL_UINT16(x, w.robotlar[k].job_id);
    davranis_askiya_iste(NULL);         /* NULL guvenli */

    siparis_teslim_bekle();
    dispatcher_otomatik_stok(1U);
}

/* ---- Depo modlari (F5) -------------------------------------------------- */

static void modlar(uint8_t mod)
{
    uint8_t d;

    for (d = 0U; d < HNG_DEPO_SAYISI; d++)
    {
        w.depo_modu[d] = mod;
    }
}

/* YANGIN: urunu tasiyan robot bulundugu hucreye birakir, is kesilir
 * (IS_SONUC_MOD, deneme sayilmaz), robot cikisa gider ve orada bekler.
 * Yangin bitince urun yerden alinip siparis yine teslim edilir. */
static void test_yangin_urunu_birakir_tahliye(void)
{
    uint8_t k;
    uint16_t urun;
    uint32_t bas;
    urun_t u;
    davranis_t const *d;

    kur(21U);
    dispatcher_otomatik_stok(0U);
    k = siparis_isi_suren(1U);
    d = &w.davranis[k];
    urun = d->is.urun;
    modlar(HNG_MOD_YANGIN);

    bas = w.simdi_ms;
    while ((d->sayac.yere_birakma == 0U) && ((w.simdi_ms - bas) < 120000U))
    {
        adim(1U);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, d->sayac.yere_birakma);
    TEST_ASSERT_TRUE(env_urun(urun, &u) != 0U);
    TEST_ASSERT_EQUAL_UINT8(URUN_YERDE, u.durum);
    TEST_ASSERT_EQUAL_UINT16(0U, w.robotlar[k].pkg_id);

    /* tahliye: cikis kapisina gider, orada bekler; yeni is almaz */
    bas = w.simdi_ms;
    while ((d->tahliye_bitti == 0U) && ((w.simdi_ms - bas) < 300000U))
    {
        adim(1U);
    }
    TEST_ASSERT_EQUAL_UINT8(1U, d->tahliye_bitti);
    TEST_ASSERT_TRUE(d->sayac.tahliye >= 1U);
    surdur(5000U, 0U);
    TEST_ASSERT_EQUAL_UINT8(0U, d->is_var);
    TEST_ASSERT_EQUAL_INT16(0, w.robotlar[k].vx);
    TEST_ASSERT_EQUAL_INT16(0, w.robotlar[k].vy);
    {
        dsp_ozet_t o;

        TEST_ASSERT_TRUE(dispatcher_ozet(&o));
        TEST_ASSERT_TRUE(o.mod_kesti >= 1U);
        TEST_ASSERT_EQUAL_UINT32(0U, o.siparis_basarisiz);
    }

    modlar(HNG_MOD_NORMAL);
    siparis_teslim_bekle();
    TEST_ASSERT_EQUAL_UINT8(0U, d->tahliye_bitti);
    dispatcher_otomatik_stok(1U);
}

/* SIZINTI: HAZMAT olmayan robotun yetenegi 0: yerinde durur, isini
 * birakmaz; mod kalkinca devam eder. BAKIM ayni. */
static void test_sizinti_hazmat_disi_durur(void)
{
    uint8_t k;
    uint16_t x;
    robot_t once;

    kur(23U);
    dispatcher_otomatik_stok(0U);
    k = siparis_isi_suren(0U);
    TEST_ASSERT_TRUE((w.robotlar[k].caps & HNG_CAP_HAZMAT) == 0U);
    x = w.davranis[k].is.is_id;
    modlar(HNG_MOD_SIZINTI);
    surdur(3000U, 0U);
    once = w.robotlar[k];
    surdur(2000U, 0U);
    TEST_ASSERT_EQUAL_INT32(once.pos.x_mm, w.robotlar[k].pos.x_mm);
    TEST_ASSERT_EQUAL_INT32(once.pos.y_mm, w.robotlar[k].pos.y_mm);
    TEST_ASSERT_EQUAL_INT16(0, w.robotlar[k].vx);
    TEST_ASSERT_EQUAL_INT16(0, w.robotlar[k].vy);

    modlar(HNG_MOD_BAKIM);
    surdur(2000U, 0U);
    TEST_ASSERT_EQUAL_INT32(once.pos.x_mm, w.robotlar[k].pos.x_mm);

    modlar(HNG_MOD_NORMAL);
    siparis_teslim_bekle();
    (void)x;
    dispatcher_otomatik_stok(1U);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_siparisli_dunyada_fiziksel_sinirlar);
    RUN_TEST(test_planlayici_senkron_davranis_izi);
    RUN_TEST(test_estop_ayni_adimda_durdurur);
    RUN_TEST(test_arizali_robot_hareket_etmez);
    RUN_TEST(test_move_kaldirilan_robot_yatayda_gitmez);
    RUN_TEST(test_batarya_yolla_azalir);
    RUN_TEST(test_dusuk_bataryali_bos_robot_sarja_gider);
    RUN_TEST(test_ayni_tohum_ayni_hareket);
    RUN_TEST(test_parametreler);
    RUN_TEST(test_askiya_istegi_guvenli_noktada_birakilir);
    RUN_TEST(test_urun_robottayken_askiya_reddedilir);
    RUN_TEST(test_geri_alinan_istekte_robot_devam_eder);
    RUN_TEST(test_yangin_urunu_birakir_tahliye);
    RUN_TEST(test_sizinti_hazmat_disi_durur);
    return UNITY_END();
}
