/* envanter.c testleri: baslangic envanteri, urunun raftan kontrole,
 * rampaya ve kamyona yolculugu, bozuk urunun bulunup iadeye gitmesi
 * (bozuk urun teslim edilemez), kapasiteler (kontrol tablasi 4, uc giris
 * kapisi x 30, rampa 2), agir/tehlikeli urunun raf siniri, kargo esigi ve "Envanter
 * tutarli" kurali (F4 kabul kapisi); F8: env_kopyala_hizli env_kopyala ile ayni
 * (tutarlilik denetimi haric). */
#include "unity.h"
#include "envanter.h"
#include "kilit.h"

#include <string.h>

#define ROBOT       0x10U
#define SIPARIS     7U

static urun_t urunler[ENV_URUN_AZAMI];
static env_ozet_t oz;

void setUp(void)
{
    harita_baslat();
    kilit_baslat();
    env_baslat(12345U);
}

void tearDown(void)
{
    TEST_ASSERT_EQUAL_HEX32(0U, kilit_tutulan());
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
}

/* Tutarlilik ve sayac dengesi: gelen = aktif + sevk + iade. F8: hizli kopya
 * (Dispatcher turu) ayni urunleri ve ayni ozeti verir; yalnizca tutarlilik
 * denetlenmez (ENV_TUTARLI_YOK). */
static void tutarli_mi(void)
{
    static urun_t hizli[ENV_URUN_AZAMI];
    env_ozet_t oz_hizli;

    TEST_ASSERT_EQUAL_UINT32(1U, env_kopyala(urunler, &oz));
    TEST_ASSERT_EQUAL_UINT8(1U, oz.tutarli);
    TEST_ASSERT_EQUAL_UINT32(1U, env_kopyala_hizli(hizli, &oz_hizli));
    TEST_ASSERT_EQUAL_UINT8(ENV_TUTARLI_YOK, oz_hizli.tutarli);
    TEST_ASSERT_EQUAL_MEMORY(urunler, hizli, sizeof(hizli));
    oz_hizli.tutarli = oz.tutarli;
    TEST_ASSERT_EQUAL_MEMORY(&oz, &oz_hizli, sizeof(oz));
    TEST_ASSERT_EQUAL_UINT32(1U, env_tutarli());
    TEST_ASSERT_EQUAL_UINT32(oz.sayac.gelen,
                             (uint32_t)oz.aktif + oz.sayac.sevk_arda + oz.sayac.sevk_baska + oz.sayac.iade);
    TEST_ASSERT_EQUAL_UINT8(oz.aktif, (uint8_t)(oz.rafta + oz.tasinan + oz.kontrolde + oz.rampada + oz.giriste));
}

/* Rafta duran, istenen bozukluktaki ilk urun (gercek bayrak). */
static urun_t rafta_bul(uint8_t bozuk)
{
    uint32_t i;

    (void)env_kopyala(urunler, NULL);
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if ((urunler[i].id != 0U) && (urunler[i].durum == URUN_RAFTA) &&
            (((urunler[i].bayrak & ENV_B_BOZUK) != 0U) == (bozuk != 0U)))
        {
            return urunler[i];
        }
    }
    TEST_FAIL_MESSAGE("uygun urun yok");
    return urunler[0];
}

static urun_t urun(uint16_t id)
{
    urun_t u;

    TEST_ASSERT_EQUAL_UINT32(1U, env_urun(id, &u));
    return u;
}

static void test_baslangic_envanteri(void)
{
    uint32_t bozuk = 0U;
    uint32_t i;
    static urun_t ilk[ENV_URUN_AZAMI];

    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(ENV_BASLANGIC_URUN, oz.aktif);
    TEST_ASSERT_EQUAL_UINT8(ENV_BASLANGIC_URUN, oz.rafta);
    TEST_ASSERT_EQUAL_UINT32(ENV_BASLANGIC_URUN, oz.sayac.gelen);
    TEST_ASSERT_EQUAL_UINT8(0U, oz.k_dolu);
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        urun_t const *u = &urunler[i];
        uint32_t j;

        if (u->id == 0U)
        {
            continue;
        }
        TEST_ASSERT_EQUAL_UINT8(HRT_RAF, harita_tur(u->dugum));
        TEST_ASSERT_EQUAL_INT32(harita_raf_z(u->dugum), u->z);
        TEST_ASSERT_TRUE(u->sku < ENV_SKU_SAYISI);
        /* Agir ve tehlikeli urun en fazla 3000 mm'de. */
        if (env_sku_kisitli(u->sku) != 0U)
        {
            TEST_ASSERT_TRUE(u->z <= ENV_AGIR_Z_AZAMI);
        }
        /* Arayuz bozuklugu bilmez; bozuk urun paketli (kontrolden gecmis) olamaz. */
        TEST_ASSERT_EQUAL_HEX8(0U, u->bayrak & ENV_B_BOZUK_BILINEN);
        if ((u->bayrak & ENV_B_BOZUK) != 0U)
        {
            bozuk++;
            TEST_ASSERT_EQUAL_HEX8(0U, u->bayrak & ENV_B_PAKETLI);
        }
        /* Her rafta en fazla bir urun. */
        for (j = 0U; j < i; j++)
        {
            TEST_ASSERT_TRUE((urunler[j].id == 0U) || (urunler[j].dugum != u->dugum));
        }
    }
    TEST_ASSERT_EQUAL_UINT32(ENV_BASLANGIC_BOZUK, bozuk);

    /* Ayni tohum ayni yerlesim (kimlikler bilerek tekrar etmez). */
    (void)memcpy(ilk, urunler, sizeof(ilk));
    env_baslat(12345U);
    (void)env_kopyala(urunler, NULL);
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        TEST_ASSERT_EQUAL_HEX16(ilk[i].dugum, urunler[i].dugum);
        TEST_ASSERT_EQUAL_UINT8(ilk[i].sku, urunler[i].sku);
        TEST_ASSERT_EQUAL_HEX8(ilk[i].bayrak, urunler[i].bayrak);
    }
    env_baslat(54321U);
    (void)env_kopyala(urunler, NULL);
    {
        uint32_t farkli = 0U;

        for (i = 0U; i < ENV_URUN_AZAMI; i++)
        {
            farkli += (ilk[i].dugum != urunler[i].dugum) ? 1U : 0U;
        }
        TEST_ASSERT_TRUE(farkli > 0U);
    }
}

static void test_sku_tablosu(void)
{
    static const uint8_t kg[ENV_SKU_SAYISI] = { 5U, 12U, 15U, 40U, 3U, 20U };
    uint8_t s;

    for (s = 0U; s < ENV_SKU_SAYISI; s++)
    {
        TEST_ASSERT_EQUAL_UINT8(kg[s], env_sku(s).agirlik_kg);
        TEST_ASSERT_EQUAL_UINT8((s == 2U) ? 1U : 0U, env_sku(s).tehlikeli);
        /* Kisitli: tehlikeli ya da 25 kg'dan agir. */
        TEST_ASSERT_EQUAL_UINT32(((s == 2U) || (s == 3U)) ? 1U : 0U, env_sku_kisitli(s));
    }
    TEST_ASSERT_EQUAL_UINT8(0U, env_sku(ENV_SKU_SAYISI).agirlik_kg);
    TEST_ASSERT_EQUAL_UINT32(0U, env_sku_kisitli(ENV_SKU_SAYISI));
}

/* Saglam urun: raf -> kontrol (paketlenir) -> rampa -> kamyon. */
static void test_teslim_akisi(void)
{
    urun_t const u0 = rafta_bul(0U);
    uint16_t id;
    uint8_t yuva;

    id = env_siparis_icin_sec(u0.sku, SIPARIS);
    TEST_ASSERT_TRUE(id != 0U);
    TEST_ASSERT_EQUAL_UINT16(SIPARIS, urun(id).siparis);
    TEST_ASSERT_EQUAL_UINT16(0U, env_siparis_icin_sec(u0.sku, 0U));   /* siparis 0 gecersiz */
    tutarli_mi();

    /* Yanlis yerden alinmaz; dogru raftan alinir. */
    TEST_ASSERT_EQUAL_UINT32(0U, env_al(id, ROBOT, harita_kontrol()));
    TEST_ASSERT_EQUAL_UINT32(1U, env_al(id, ROBOT, urun(id).dugum));
    TEST_ASSERT_EQUAL_UINT8(URUN_TASINIYOR, urun(id).durum);
    TEST_ASSERT_EQUAL_UINT8(ROBOT, urun(id).tutan);
    TEST_ASSERT_EQUAL_UINT32(0U, env_al(id, ROBOT, (dugum_t)HRT_YOK));   /* ikinci kez alinmaz */
    tutarli_mi();

    /* Kontrol: tabla ayrilir, urun birakilir, denetlenir. */
    TEST_ASSERT_EQUAL_UINT32(2U, env_kontrol(id));                       /* henuz kontrolde degil */
    TEST_ASSERT_EQUAL_UINT32(1U, env_k_ayir(id));
    TEST_ASSERT_EQUAL_UINT32(0U, env_birak_kontrol(id, ROBOT + 1U));     /* tasiyan o degil */
    TEST_ASSERT_EQUAL_UINT32(1U, env_birak_kontrol(id, ROBOT));
    TEST_ASSERT_EQUAL_UINT8(URUN_KONTROLDE, urun(id).durum);
    TEST_ASSERT_EQUAL_UINT32(0U, env_kontrol(id));
    TEST_ASSERT_EQUAL_HEX8(ENV_B_PAKETLI, urun(id).bayrak & ENV_B_PAKETLI);
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(1U, oz.k_dolu);

    /* Rampa: yuva ayrilir, birakilir, YUKLEYICI kamyona yukler. */
    TEST_ASSERT_EQUAL_UINT32(1U, env_al(id, ROBOT, harita_kontrol()));
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(0U, oz.k_dolu);
    TEST_ASSERT_EQUAL_UINT8(KARGO_YOK, env_sevk(id, 10U));              /* rampada degil */
    yuva = env_rampa_ayir(id);
    TEST_ASSERT_TRUE(yuva < HRT_RAMPA_SAYISI);
    TEST_ASSERT_EQUAL_UINT8(yuva, env_rampa_ayir(id));                  /* ayni yuva */
    TEST_ASSERT_EQUAL_UINT32(1U, env_birak_rampa(id, ROBOT));
    TEST_ASSERT_EQUAL_UINT8(URUN_RAMPADA, urun(id).durum);
    TEST_ASSERT_EQUAL_HEX16(harita_rampa(yuva), urun(id).dugum);
    tutarli_mi();

    TEST_ASSERT_EQUAL_UINT8(KARGO_ARDA, env_sevk(id, ENV_ARDA_KM_AZAMI));
    {
        urun_t u;

        TEST_ASSERT_EQUAL_UINT32(0U, env_urun(id, &u));                  /* envanterden silindi */
    }
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT32(1U, oz.sayac.sevk_arda);
    TEST_ASSERT_EQUAL_UINT8(ENV_BASLANGIC_URUN - 1U, oz.aktif);
}

/* Kargo esigi: <= 50 km ArdaKargo, otesi BaskaKargo. */
static void test_kargo_esigi(void)
{
    uint16_t const km[2] = { ENV_ARDA_KM_AZAMI + 1U, 1U };
    uint8_t const beklenen[2] = { KARGO_BASKA, KARGO_ARDA };
    uint32_t n;

    for (n = 0U; n < 2U; n++)
    {
        urun_t const u = rafta_bul(0U);

        TEST_ASSERT_EQUAL_UINT32(1U, env_al(u.id, ROBOT, u.dugum));
        TEST_ASSERT_TRUE(env_rampa_ayir(u.id) < HRT_RAMPA_SAYISI);
        TEST_ASSERT_EQUAL_UINT32(1U, env_birak_rampa(u.id, ROBOT));
        TEST_ASSERT_EQUAL_UINT8(beklenen[n], env_sevk(u.id, km[n]));
    }
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT32(1U, oz.sayac.sevk_arda);
    TEST_ASSERT_EQUAL_UINT32(1U, oz.sayac.sevk_baska);
}

/* Ortami tarayan robot bozuk urunu bulur; bilinen bozuk siparise
 * verilmez, iade rafina gider ve silinir. */
static void test_bozuk_urun_taramayla_bulunur_iade_edilir(void)
{
    urun_t const b = rafta_bul(1U);
    dugum_t const yan = harita_erisim(b.dugum);
    uint16_t sec;

    TEST_ASSERT_EQUAL_UINT16(0U, env_tara(harita_giris(1U)));             /* yakinda bozuk yok */
    TEST_ASSERT_EQUAL_UINT16(b.id, env_tara(yan));
    TEST_ASSERT_EQUAL_HEX8(ENV_B_BOZUK_BILINEN, urun(b.id).bayrak & ENV_B_BOZUK_BILINEN);
    TEST_ASSERT_EQUAL_UINT16(0U, env_tara(yan));                        /* ikinci kez sayilmaz */
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT32(1U, oz.sayac.bozuk_bildirim);

    /* Ayni cesitten baska urun yoksa siparise urun cikmaz; varsa o secilir. */
    sec = env_siparis_icin_sec(b.sku, SIPARIS);
    TEST_ASSERT_TRUE(sec != b.id);

    TEST_ASSERT_EQUAL_UINT32(1U, env_al(b.id, ROBOT, b.dugum));
    TEST_ASSERT_EQUAL_UINT32(1U, env_birak_iade(b.id, ROBOT));
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT32(1U, oz.sayac.iade);
    TEST_ASSERT_EQUAL_UINT8(ENV_BASLANGIC_URUN - 1U, oz.aktif);
}

/* Taramadan kacan bozuk urunu kontrol istasyonu yakalar; rampaya
 * ulassa bile kamyona yuklenmez. */
static void test_bozuk_urun_teslim_edilemez(void)
{
    urun_t const b = rafta_bul(1U);

    TEST_ASSERT_EQUAL_UINT32(1U, env_al(b.id, ROBOT, b.dugum));
    TEST_ASSERT_EQUAL_UINT32(1U, env_k_ayir(b.id));
    TEST_ASSERT_EQUAL_UINT32(1U, env_birak_kontrol(b.id, ROBOT));
    TEST_ASSERT_EQUAL_UINT32(1U, env_kontrol(b.id));
    TEST_ASSERT_EQUAL_HEX8(0U, urun(b.id).bayrak & ENV_B_PAKETLI);
    TEST_ASSERT_EQUAL_HEX8(ENV_B_BOZUK_BILINEN, urun(b.id).bayrak & ENV_B_BOZUK_BILINEN);

    /* Kurala aykiri olarak rampaya getirilse de sevk reddedilir. */
    TEST_ASSERT_EQUAL_UINT32(1U, env_al(b.id, ROBOT, harita_kontrol()));
    TEST_ASSERT_TRUE(env_rampa_ayir(b.id) < HRT_RAMPA_SAYISI);
    TEST_ASSERT_EQUAL_UINT32(1U, env_birak_rampa(b.id, ROBOT));
    TEST_ASSERT_EQUAL_UINT8(KARGO_YOK, env_sevk(b.id, 10U));
    TEST_ASSERT_EQUAL_UINT8(URUN_RAMPADA, urun(b.id).durum);
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT32(0U, oz.sayac.sevk_arda + oz.sayac.sevk_baska);
}

static void test_kontrol_tablasi_ve_rampa_kapasitesi(void)
{
    uint16_t id[ENV_K_KAPASITE + 1U];
    uint32_t i;

    (void)env_kopyala(urunler, NULL);
    for (i = 0U; i <= ENV_K_KAPASITE; i++)
    {
        id[i] = urunler[i].id;
        TEST_ASSERT_TRUE(id[i] != 0U);
    }
    for (i = 0U; i < ENV_K_KAPASITE; i++)
    {
        TEST_ASSERT_EQUAL_UINT32(1U, env_k_ayir(id[i]));
    }
    TEST_ASSERT_EQUAL_UINT32(1U, env_k_ayir(id[0]));                    /* zaten ayrilmis */
    TEST_ASSERT_EQUAL_UINT32(0U, env_k_ayir(id[ENV_K_KAPASITE]));       /* tabla dolu */
    env_k_birak(id[0]);
    TEST_ASSERT_EQUAL_UINT32(1U, env_k_ayir(id[ENV_K_KAPASITE]));
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(ENV_K_KAPASITE, oz.k_dolu);

    /* Rampada iki yuva. */
    TEST_ASSERT_EQUAL_UINT8(0U, env_rampa_ayir(id[1]));
    TEST_ASSERT_EQUAL_UINT8(1U, env_rampa_ayir(id[2]));
    TEST_ASSERT_EQUAL_UINT8(ENV_YOK, env_rampa_ayir(id[3]));
    env_rampa_birak(id[1]);
    TEST_ASSERT_EQUAL_UINT8(0U, env_rampa_ayir(id[3]));
    TEST_ASSERT_EQUAL_UINT8(ENV_YOK, env_rampa_ayir(0U));
    tutarli_mi();
}

/* Baslangic urunlerini iadeye gonderir: urun slotlari ve raflar bosalir. */
static void baslangici_bosalt(void)
{
    uint32_t i;

    (void)env_kopyala(urunler, NULL);
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if (urunler[i].id != 0U)
        {
            TEST_ASSERT_EQUAL_UINT32(1U, env_al(urunler[i].id, ROBOT, urunler[i].dugum));
            TEST_ASSERT_EQUAL_UINT32(1U, env_birak_iade(urunler[i].id, ROBOT));
        }
    }
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(0U, oz.aktif);
}

/* Bir kapida bekleyen urun sayisi. */
static uint32_t kapida(uint8_t g)
{
    uint32_t i;
    uint32_t n = 0U;

    (void)env_kopyala(urunler, NULL);
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if ((urunler[i].id != 0U) && (urunler[i].durum == URUN_GIRISTE) &&
            (urunler[i].dugum == harita_giris(g)))
        {
            n++;
        }
    }
    return n;
}

/* Uc kapi: urun en bos kapiya gelir, kapi basina en fazla
 * ENV_GIRIS_KAPASITE (30) urun; uc kapi doluysa urun slotu bos olsa da
 * urun gelmez. Bosalan kapi yeniden urun alir. */
static void test_uc_kapi_kapi_basina_otuz(void)
{
    static uint16_t id[HRT_GIRIS_SAYISI * ENV_GIRIS_KAPASITE];
    uint32_t i;
    uint8_t g;

    TEST_ASSERT_EQUAL_UINT32(30U, ENV_GIRIS_KAPASITE);
    TEST_ASSERT_EQUAL_UINT32(3U, HRT_GIRIS_SAYISI);
    TEST_ASSERT_TRUE(ENV_URUN_AZAMI > (HRT_GIRIS_SAYISI * ENV_GIRIS_KAPASITE));
    baslangici_bosalt();

    for (i = 0U; i < (HRT_GIRIS_SAYISI * ENV_GIRIS_KAPASITE); i++)
    {
        id[i] = env_giris_ekle((uint8_t)(i % ENV_SKU_SAYISI), 0U);
        TEST_ASSERT_TRUE(id[i] != 0U);
        TEST_ASSERT_EQUAL_UINT8(URUN_GIRISTE, urun(id[i]).durum);
        /* en bos kapi, esitlikte kucuk indeks: G1, G2, G3, G1, ... */
        TEST_ASSERT_EQUAL_HEX16(harita_giris((uint8_t)(i % HRT_GIRIS_SAYISI)), urun(id[i]).dugum);
    }
    for (g = 0U; g < HRT_GIRIS_SAYISI; g++)
    {
        TEST_ASSERT_EQUAL_UINT32(ENV_GIRIS_KAPASITE, kapida(g));
    }
    TEST_ASSERT_EQUAL_UINT16(0U, env_giris_ekle(1U, 0U));               /* uc kapi da dolu */
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(HRT_GIRIS_SAYISI * ENV_GIRIS_KAPASITE, oz.giriste);

    /* G2'den bir urun alinir: yeni urun G2'ye gelir. */
    TEST_ASSERT_EQUAL_UINT32(0U, env_al(id[1], ROBOT, harita_giris(0U)));  /* yanlis kapi */
    TEST_ASSERT_EQUAL_UINT32(1U, env_al(id[1], ROBOT, harita_giris(1U)));
    TEST_ASSERT_EQUAL_UINT32(1U, env_birak_iade(id[1], ROBOT));
    i = env_giris_ekle(2U, 0U);
    TEST_ASSERT_TRUE(i != 0U);
    TEST_ASSERT_EQUAL_HEX16(harita_giris(1U), urun((uint16_t)i).dugum);
    TEST_ASSERT_EQUAL_UINT16(0U, env_giris_ekle(2U, 0U));
    tutarli_mi();
}

/* Kapidan gelen urun bos rafa yerlestirilir; kisitli urun 3000 mm'yi
 * gecmez; urun slotlari dolunca kapiya urun gelmez. */
static void test_giris_ve_yerlestirme(void)
{
    enum { ADET = ENV_URUN_AZAMI - ENV_BASLANGIC_URUN };
    static uint16_t id[ADET];
    static dugum_t raf[ADET];
    uint32_t i;
    uint8_t g;

    for (i = 0U; i < ADET; i++)
    {
        id[i] = env_giris_ekle((uint8_t)((i == 0U) ? 3U : 1U), 0U);    /* ilki 40 kg */
        TEST_ASSERT_TRUE(id[i] != 0U);
        TEST_ASSERT_EQUAL_UINT8(URUN_GIRISTE, urun(id[i]).durum);
        TEST_ASSERT_TRUE(harita_giris_indeksi(urun(id[i]).dugum) < HRT_GIRIS_SAYISI);
    }
    TEST_ASSERT_EQUAL_UINT16(0U, env_giris_ekle(1U, 0U));               /* urun slotlari dolu */
    TEST_ASSERT_EQUAL_UINT16(0U, env_giris_ekle(ENV_SKU_SAYISI, 0U));   /* gecersiz cesit */
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(ADET, oz.giriste);
    TEST_ASSERT_EQUAL_UINT32(ENV_URUN_AZAMI, oz.sayac.gelen);
    for (g = 0U; g < HRT_GIRIS_SAYISI; g++)
    {
        TEST_ASSERT_TRUE(kapida(g) <= ENV_GIRIS_KAPASITE);
        TEST_ASSERT_TRUE(kapida(g) >= (ADET / HRT_GIRIS_SAYISI));      /* kapilar dengeli */
    }

    for (i = 0U; i < ADET; i++)
    {
        uint32_t j;

        raf[i] = env_raf_ayir(id[i]);
        TEST_ASSERT_EQUAL_UINT8(HRT_RAF, harita_tur(raf[i]));
        TEST_ASSERT_EQUAL_HEX16(HRT_YOK, env_raf_ayir(id[i]));          /* ikinci kez ayrilmaz */
        for (j = 0U; j < i; j++)
        {
            TEST_ASSERT_TRUE(raf[j] != raf[i]);
        }
    }
    TEST_ASSERT_TRUE(harita_raf_z(raf[0]) <= ENV_AGIR_Z_AZAMI);
    tutarli_mi();

    for (i = 0U; i < ADET; i++)
    {
        dugum_t const kapi = urun(id[i]).dugum;

        TEST_ASSERT_EQUAL_UINT32(1U, env_al(id[i], ROBOT, kapi));
        TEST_ASSERT_EQUAL_UINT32(0U, env_birak_raf(id[i], ROBOT, harita_raf(0U) == raf[i] ?
                                                   harita_raf(1U) : harita_raf(0U)));    /* baska raf */
        TEST_ASSERT_EQUAL_UINT32(1U, env_birak_raf(id[i], ROBOT, raf[i]));
        TEST_ASSERT_EQUAL_UINT8(URUN_RAFTA, urun(id[i]).durum);
        TEST_ASSERT_EQUAL_INT32(harita_raf_z(raf[i]), urun(id[i]).z);
    }
    tutarli_mi();
    TEST_ASSERT_EQUAL_UINT8(ENV_URUN_AZAMI, oz.rafta);
}

/* Kapidaki urun siparise secilirse ayrilan rafi bosalir. */
static void test_kapidaki_urun_siparise_oncelikli(void)
{
    uint16_t const id = env_giris_ekle(0U, 0U);
    dugum_t const raf = env_raf_ayir(id);
    uint16_t sec;

    TEST_ASSERT_TRUE(raf != (dugum_t)HRT_YOK);
    sec = env_siparis_icin_sec(0U, SIPARIS);
    /* Paketli raf urunu yoksa kapidaki secilir; secildiyse raf ayirmasi kalkar. */
    if (sec == id)
    {
        TEST_ASSERT_EQUAL_HEX16(HRT_YOK, urun(id).hedef_raf);
        TEST_ASSERT_TRUE(env_raf_ayir(env_giris_ekle(0U, 0U)) != (dugum_t)HRT_YOK);
    }
    else
    {
        TEST_ASSERT_EQUAL_HEX8(ENV_B_PAKETLI, urun(sec).bayrak & ENV_B_PAKETLI);
    }
    env_siparis_birak(sec);
    TEST_ASSERT_EQUAL_UINT16(0U, urun(sec).siparis);
    tutarli_mi();
}

/* Kilit sirasi: Inventory (3) en son alinir. JobTable (1) ya da
 * Reservation (2) tutulurken envanter cagrilabilir; Inventory tutulurken
 * (ozyineleme) cagri basarisiz olur ve sayilir. */
static void test_kilit_sirasi(void)
{
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_IS_TABLOSU));
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_REZERVASYON));
    TEST_ASSERT_EQUAL_UINT32(1U, env_tutarli());
    kilit_birak(KILIT_REZERVASYON);
    kilit_birak(KILIT_IS_TABLOSU);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);

    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_ENVANTER));
    TEST_ASSERT_EQUAL_UINT32(0U, env_tutarli());
    TEST_ASSERT_EQUAL_UINT16(0U, env_giris_ekle(1U, 0U));
    kilit_birak(KILIT_ENVANTER);
    TEST_ASSERT_EQUAL_UINT32(2U, g_kilit.sira_ihlali);
    TEST_ASSERT_TRUE(g_env.kilit_hatasi >= 2U);
    g_kilit.sira_ihlali = 0U;          /* tearDown icin: ihlal bilerek yapildi */
    tutarli_mi();
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_baslangic_envanteri);
    RUN_TEST(test_sku_tablosu);
    RUN_TEST(test_teslim_akisi);
    RUN_TEST(test_kargo_esigi);
    RUN_TEST(test_bozuk_urun_taramayla_bulunur_iade_edilir);
    RUN_TEST(test_bozuk_urun_teslim_edilemez);
    RUN_TEST(test_kontrol_tablasi_ve_rampa_kapasitesi);
    RUN_TEST(test_giris_ve_yerlestirme);
    RUN_TEST(test_uc_kapi_kapi_basina_otuz);
    RUN_TEST(test_kapidaki_urun_siparise_oncelikli);
    RUN_TEST(test_kilit_sirasi);
    return UNITY_END();
}
