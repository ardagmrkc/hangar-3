/* wcet_cekirdek.c testleri (F8): gorev degisimi ve is sinirlari olaylarindan
 * C (calisilan sure) ve R (serbestten bitise) hesabi, otomatik olculen
 * kutuphane gorevleri, butce asimi ve deadline kacirma, robot satirinin
 * toplanmasi, sifirlama, sayac tasmasi ve zamanlama tablosunun (500-599)
 * register kodlamasi. Zaman dongu cinsinden; MHZ = 100 (1 us = 100 dongu). */
#include "unity.h"
#include "wcet_cekirdek.h"
#include "regmap.h"

#include <string.h>

#define MHZ     100U
#define US(x)   ((uint32_t)(x) * MHZ)

void setUp(void)
{
    uint8_t s;

    wcet_c_baslat(MHZ);
    for (s = 0U; s < WCET_SLOT_SAYISI; s++)
    {
        wcet_c_kaydet(s);
    }
}

void tearDown(void)
{
}

static wcet_sinif_ozet_t ozet(uint8_t sinif)
{
    wcet_ozet_t o;

    (void)memset(&o, 0, sizeof(o));
    wcet_c_ozet(&o);
    return o.sinif[sinif];
}

static void test_slot_siniflari(void)
{
    TEST_ASSERT_EQUAL_UINT8(WCET_SAFETY, wcet_slot_sinifi(WCET_SAFETY));
    TEST_ASSERT_EQUAL_UINT8(WCET_DISPATCHER, wcet_slot_sinifi(WCET_DISPATCHER));
    TEST_ASSERT_EQUAL_UINT8(WCET_ROBOT, wcet_slot_sinifi(WCET_SLOT_ROBOT0));
    TEST_ASSERT_EQUAL_UINT8(WCET_ROBOT, wcet_slot_sinifi(WCET_SLOT_ROBOT0 + 15U));
    TEST_ASSERT_EQUAL_UINT8(WCET_WDGMGR, wcet_slot_sinifi(WCET_SLOT_WDGMGR));
    TEST_ASSERT_EQUAL_UINT8(WCET_LOGGER, wcet_slot_sinifi(WCET_SLOT_LOGGER));
    TEST_ASSERT_EQUAL_UINT8(WCET_MONITOR, wcet_slot_sinifi(WCET_SLOT_MONITOR));
    TEST_ASSERT_EQUAL_UINT8(WCET_PLANLAYICI, wcet_slot_sinifi(WCET_SLOT_PLANLAYICI));
    TEST_ASSERT_EQUAL_UINT8(WCET_SINIF_SAYISI, wcet_slot_sinifi(WCET_SLOT_SAYISI));
    TEST_ASSERT_EQUAL_UINT32(28U, WCET_SLOT_SAYISI);
    TEST_ASSERT_EQUAL_UINT32(13U, WCET_SINIF_SAYISI);
    /* Robot deadline'i 2 ms adim (KIN_ADIM_MS), otomatikler kutuphane gorevleri */
    TEST_ASSERT_EQUAL_UINT32(2000U, wcet_siniflar[WCET_ROBOT].d_us);
    TEST_ASSERT_EQUAL_UINT8(1U, wcet_siniflar[WCET_EMAC].oto);
    TEST_ASSERT_EQUAL_UINT8(1U, wcet_siniflar[WCET_IP].oto);
    TEST_ASSERT_EQUAL_UINT8(1U, wcet_siniflar[WCET_TMRSVC].oto);
    TEST_ASSERT_EQUAL_UINT8(0U, wcet_siniflar[WCET_MODBUS].oto);
}

/* Is araya ust oncelikli gorev girerek bolunur: C yalnizca calisilan sure,
 * R serbestten bitise. Is suruyorken gelen hazir olayi (mutex donusu)
 * serbest anini degistirmez. */
static void test_c_ve_r_ayri_olculur(void)
{
    uint8_t const s = WCET_DISPATCHER;
    wcet_is_t is;
    wcet_sinif_ozet_t z;

    wcet_c_hazir(s, US(10));            /* serbest */
    wcet_c_iceri(s, US(15));
    wcet_c_basla(s, US(15));
    wcet_c_disari(s, US(20), 0U);       /* ust oncelikli girdi */
    wcet_c_hazir(s, US(22));            /* is suruyor: yok sayilir */
    wcet_c_iceri(s, US(30));
    TEST_ASSERT_EQUAL_UINT32(0U, wcet_c_bitir(s, US(35), &is));
    TEST_ASSERT_EQUAL_UINT32(10U, is.c_us);  /* 5 + 5 */
    TEST_ASSERT_EQUAL_UINT32(25U, is.r_us);  /* 35 - 10 */

    z = ozet(WCET_DISPATCHER);
    TEST_ASSERT_EQUAL_UINT32(10U, z.c_max_us);
    TEST_ASSERT_EQUAL_UINT32(25U, z.r_max_us);
    TEST_ASSERT_EQUAL_UINT32(1U, z.is_sayisi);
    TEST_ASSERT_EQUAL_UINT16(0U, z.asim);
    TEST_ASSERT_EQUAL_UINT16(0U, z.kacirma);
}

/* Gorev bloke olmadan yeni ise baslarsa (kuyrukta mesaj vardi) serbest =
 * baslangic; ikinci isin C'si ilkininkinden bagimsiz. */
static void test_bloke_olmadan_yeni_is(void)
{
    uint8_t const s = WCET_BUSROUTER;
    wcet_is_t is;

    wcet_c_hazir(s, US(0));
    wcet_c_iceri(s, US(0));
    wcet_c_basla(s, US(0));
    (void)wcet_c_bitir(s, US(4), &is);
    TEST_ASSERT_EQUAL_UINT32(4U, is.c_us);
    wcet_c_basla(s, US(5));             /* hazir olayi yok */
    (void)wcet_c_bitir(s, US(7), &is);
    TEST_ASSERT_EQUAL_UINT32(2U, is.c_us);
    TEST_ASSERT_EQUAL_UINT32(2U, is.r_us);
    TEST_ASSERT_EQUAL_UINT32(4U, ozet(WCET_BUSROUTER).c_max_us);
    TEST_ASSERT_EQUAL_UINT32(2U, ozet(WCET_BUSROUTER).is_sayisi);
    /* aktif is yokken bitir bir sey yapmaz */
    TEST_ASSERT_EQUAL_UINT32(0U, wcet_c_bitir(s, US(9), NULL));
    TEST_ASSERT_EQUAL_UINT32(2U, ozet(WCET_BUSROUTER).is_sayisi);
}

/* Otomatik (kutuphane) gorev: is hazir olmasindan bloke olmasina kadar;
 * araya giren ust oncelikli gorev isi bitirmez, makrolar yok sayilir. */
static void test_otomatik_gorev(void)
{
    uint8_t const s = WCET_EMAC;
    wcet_sinif_ozet_t z;

    wcet_c_hazir(s, US(100));
    wcet_c_iceri(s, US(102));
    wcet_c_basla(s, US(103));           /* otomatikte etkisiz */
    wcet_c_disari(s, US(105), 0U);      /* hala hazir: is suruyor */
    wcet_c_hazir(s, US(106));           /* yok sayilir */
    wcet_c_iceri(s, US(110));
    wcet_c_disari(s, US(114), 1U);      /* bloke: is biter */
    z = ozet(WCET_EMAC);
    TEST_ASSERT_EQUAL_UINT32(1U, z.is_sayisi);
    TEST_ASSERT_EQUAL_UINT32(7U, z.c_max_us);   /* 3 + 4 */
    TEST_ASSERT_EQUAL_UINT32(14U, z.r_max_us);  /* 114 - 100 */

    /* hazir olayi kacirilsa da (ornek: ilk calisma) serbest = iceri */
    wcet_c_iceri(s, US(200));
    wcet_c_disari(s, US(201), 1U);
    z = ozet(WCET_EMAC);
    TEST_ASSERT_EQUAL_UINT32(2U, z.is_sayisi);
    TEST_ASSERT_EQUAL_UINT32(14U, z.r_max_us);
}

/* Butce asimi (C > C_butce) ve deadline kacirma (R > D) sayilir. */
static void test_butce_asimi_ve_kacirma(void)
{
    uint8_t const s = WCET_SAFETY;      /* butce 60 us, D 2000 us */
    wcet_sinif_ozet_t z;

    wcet_c_hazir(s, US(0));
    wcet_c_iceri(s, US(0));
    wcet_c_basla(s, US(0));
    TEST_ASSERT_EQUAL_UINT32(0U, wcet_c_bitir(s, US(60), NULL));       /* tam butce: asim degil */

    wcet_c_hazir(s, US(1000));
    wcet_c_iceri(s, US(1000));
    wcet_c_basla(s, US(1000));
    TEST_ASSERT_EQUAL_UINT32(WCET_OLAY_ASIM, wcet_c_bitir(s, US(1061), NULL));

    wcet_c_hazir(s, US(5000));
    wcet_c_iceri(s, US(7500));
    wcet_c_basla(s, US(7500));
    TEST_ASSERT_EQUAL_UINT32(WCET_OLAY_KACIRMA, wcet_c_bitir(s, US(7510), NULL));   /* R 2510 */

    z = ozet(WCET_SAFETY);
    TEST_ASSERT_EQUAL_UINT16(1U, z.asim);
    TEST_ASSERT_EQUAL_UINT16(1U, z.kacirma);
    TEST_ASSERT_EQUAL_UINT32(3U, z.is_sayisi);
    TEST_ASSERT_EQUAL_UINT32(61U, z.c_max_us);
    TEST_ASSERT_EQUAL_UINT32(2510U, z.r_max_us);
}

/* 16 robot tek satir: C_max / R_max en kotusu, sayaclar toplam. */
static void test_robot_satiri_toplanir(void)
{
    uint8_t k;
    wcet_sinif_ozet_t z;

    for (k = 0U; k < WCET_ROBOT_SAYISI; k++)
    {
        uint8_t const s = (uint8_t)(WCET_SLOT_ROBOT0 + k);

        wcet_c_hazir(s, US(0));
        wcet_c_iceri(s, US(k));
        wcet_c_basla(s, US(k));
        (void)wcet_c_bitir(s, US((2U * k) + 1U), NULL);     /* C = k + 1 us */
    }
    z = ozet(WCET_ROBOT);
    TEST_ASSERT_EQUAL_UINT32(16U, z.is_sayisi);
    TEST_ASSERT_EQUAL_UINT32(16U, z.c_max_us);
    TEST_ASSERT_EQUAL_UINT32(31U, z.r_max_us);
    TEST_ASSERT_EQUAL_UINT32(0U, ozet(WCET_WDGMGR).is_sayisi);
}

/* Kayitsiz slot olculmez; sifirlama suren isi bozmaz. */
static void test_kayitsiz_slot_ve_sifirlama(void)
{
    wcet_is_t is;

    wcet_c_baslat(MHZ);
    wcet_c_kaydet(WCET_NETTX);
    wcet_c_hazir(WCET_SLOT_LOGGER, US(0));
    wcet_c_basla(WCET_SLOT_LOGGER, US(0));
    TEST_ASSERT_EQUAL_UINT32(0U, wcet_c_bitir(WCET_SLOT_LOGGER, US(5000), NULL));
    TEST_ASSERT_EQUAL_UINT32(0U, ozet(WCET_LOGGER).is_sayisi);
    TEST_ASSERT_NULL(wcet_c_slot(WCET_SLOT_SAYISI));

    wcet_c_hazir(WCET_NETTX, US(0));
    wcet_c_iceri(WCET_NETTX, US(0));
    wcet_c_basla(WCET_NETTX, US(0));
    (void)wcet_c_bitir(WCET_NETTX, US(3), NULL);
    wcet_c_basla(WCET_NETTX, US(10));
    wcet_c_sifirla();
    TEST_ASSERT_EQUAL_UINT32(0U, ozet(WCET_NETTX).is_sayisi);
    (void)wcet_c_bitir(WCET_NETTX, US(12), &is);
    TEST_ASSERT_EQUAL_UINT32(2U, is.c_us);
    TEST_ASSERT_EQUAL_UINT32(1U, ozet(WCET_NETTX).is_sayisi);
    TEST_ASSERT_EQUAL_UINT32(2U, ozet(WCET_NETTX).c_max_us);
}

/* DWT CYCCNT tasarken (0xFFFFFFFF -> 0) farklar dogru kalir. */
static void test_sayac_tasmasi(void)
{
    uint8_t const s = WCET_MODBUS;
    uint32_t const bas = 0xFFFFFFFFU - US(3) + 1U;
    wcet_is_t is;

    wcet_c_hazir(s, bas);
    wcet_c_iceri(s, bas);
    wcet_c_basla(s, bas);
    (void)wcet_c_bitir(s, US(5), &is);
    TEST_ASSERT_EQUAL_UINT32(8U, is.c_us);
    TEST_ASSERT_EQUAL_UINT32(8U, is.r_us);
}

/* BFS olcumu: suren isin C'si iki okuma arasinda yalnizca gorevin kendi
 * calismasini sayar (ust oncelikli gorev girisimi haric). */
static void test_bfs_olcumu(void)
{
    wcet_ozet_t o;
    uint32_t c0;
    uint32_t c1;

    wcet_c_baslat(1U);
    wcet_c_kaydet(WCET_SLOT_ROBOT0);
    TEST_ASSERT_EQUAL_UINT32(0U, wcet_c_is_c(WCET_SLOT_ROBOT0, 50U));   /* is yok */
    wcet_c_basla(WCET_SLOT_ROBOT0, 100U);
    c0 = wcet_c_is_c(WCET_SLOT_ROBOT0, 130U);                           /* 30 */
    wcet_c_disari(WCET_SLOT_ROBOT0, 150U, 0U);                          /* kesildi */
    wcet_c_iceri(WCET_SLOT_ROBOT0, 400U);                               /* 250 baskasi */
    c1 = wcet_c_is_c(WCET_SLOT_ROBOT0, 420U);
    TEST_ASSERT_EQUAL_UINT32(30U, c0);
    TEST_ASSERT_EQUAL_UINT32(40U, c1 - c0);                             /* 20 + 20 */
    wcet_c_bfs(c1 - c0);
    wcet_c_bfs(15U);
    wcet_c_is_bfs(3U);
    wcet_c_is_bfs(2U);
    (void)memset(&o, 0, sizeof(o));
    wcet_c_ozet(&o);
    TEST_ASSERT_EQUAL_UINT32(40U, o.plan.bfs_max_us);
    TEST_ASSERT_EQUAL_UINT32(2U, o.plan.bfs_cagri);
    TEST_ASSERT_EQUAL_UINT16(3U, o.plan.is_bfs_max);
    wcet_c_sifirla();
    wcet_c_ozet(&o);
    TEST_ASSERT_EQUAL_UINT32(0U, o.plan.bfs_cagri);
    TEST_ASSERT_EQUAL_UINT16(0U, o.plan.is_bfs_max);
}

/* Suren iste kesinti (ust oncelikli girdi) ve bekleme ayri sayilir; yeni is
 * sayaclari sifirlar, is yokken 0. */
static void test_is_sayaclari(void)
{
    uint8_t const s = WCET_DISPATCHER;
    uint32_t k = 9U;
    uint32_t b = 9U;

    wcet_c_baslat(1U);
    wcet_c_kaydet(s);
    wcet_c_is_sayac(s, &k, &b);
    TEST_ASSERT_EQUAL_UINT32(0U, k);
    TEST_ASSERT_EQUAL_UINT32(0U, b);
    wcet_c_basla(s, 100U);
    wcet_c_disari(s, 110U, 0U);         /* kesildi */
    wcet_c_iceri(s, 120U);
    wcet_c_disari(s, 130U, 0U);         /* kesildi */
    wcet_c_iceri(s, 140U);
    wcet_c_disari(s, 150U, 1U);         /* kilit bekledi */
    wcet_c_iceri(s, 160U);
    wcet_c_is_sayac(s, &k, &b);
    TEST_ASSERT_EQUAL_UINT32(2U, k);
    TEST_ASSERT_EQUAL_UINT32(1U, b);
    TEST_ASSERT_EQUAL_UINT32(40U, wcet_c_is_c(s, 170U));   /* 10+10+10+10 */
    (void)wcet_c_bitir(s, 170U, NULL);
    wcet_c_basla(s, 200U);
    wcet_c_is_sayac(s, &k, NULL);
    TEST_ASSERT_EQUAL_UINT32(0U, k);
}

/* Zamanlama tablosu (1700-1819): satir s = 5s; 65 + 2s is sayisi; 91 + s
 * yigin; 108-119 yol planlama. */
static void test_tablo_kodlama(void)
{
    static uint16_t d[REG_IN_TIMING_TABLE_BOYU];
    wcet_ozet_t o;

    (void)memset(&o, 0, sizeof(o));
    o.sinif[WCET_ROBOT].c_max_us = 70000U;          /* doyar */
    o.sinif[WCET_ROBOT].r_max_us = 0x00012345U;
    o.sinif[WCET_ROBOT].kacirma = 3U;
    o.sinif[WCET_ROBOT].asim = 4U;
    o.sinif[WCET_ROBOT].is_sayisi = 0x000186A0U;    /* 100000 */
    o.sinif[WCET_ROBOT].en_az_yigin = 242U;
    o.sinif[WCET_SAFETY].c_max_us = 12U;
    o.sure_s = 70000U;
    o.cpu_max_binde = 171U;
    o.sifirlama = 2U;
    o.soguk = 1U;
    o.sinif[WCET_PLANLAYICI].c_max_us = 321U;
    o.plan.bfs_max_us = 180U;
    o.plan.is_bfs_max = 5U;
    o.plan.bfs_cagri = 0x00010002U;
    o.plan.sunulan = 0x00030004U;
    o.plan.bekleme_max_us = 90000U;                 /* doyar */
    o.plan.birikme_max = 16U;
    o.plan.bayat = 7U;
    o.plan.yolsuz = 8U;
    o.plan.gec = 9U;
    o.plan.t_ms = 2U;
    o.plan.parti = 3U;
    regmap_zamanlama_kodla(d, &o);

    TEST_ASSERT_EQUAL_UINT32(1700U, REG_IN_TIMING_TABLE);
    TEST_ASSERT_EQUAL_UINT32(120U, REG_IN_TIMING_TABLE_BOYU);
    TEST_ASSERT_EQUAL_UINT16(321U, d[(WCET_PLANLAYICI * REG_ZT_SATIR_BOYU) + REG_ZT_C_MAX]);
    TEST_ASSERT_EQUAL_UINT16(180U, d[REG_ZT_BFS_MAX]);
    TEST_ASSERT_EQUAL_UINT16(5U, d[REG_ZT_IS_BFS_MAX]);
    TEST_ASSERT_EQUAL_HEX16(0x0001U, d[REG_ZT_BFS_CAGRI]);
    TEST_ASSERT_EQUAL_HEX16(0x0002U, d[REG_ZT_BFS_CAGRI + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0x0003U, d[REG_ZT_PLAN_SUNULAN]);
    TEST_ASSERT_EQUAL_HEX16(0x0004U, d[REG_ZT_PLAN_SUNULAN + 1U]);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, d[REG_ZT_PLAN_BEKLEME_MAX]);
    TEST_ASSERT_EQUAL_UINT16(16U, d[REG_ZT_PLAN_BIRIKME_MAX]);
    TEST_ASSERT_EQUAL_UINT16(7U, d[REG_ZT_PLAN_BAYAT]);
    TEST_ASSERT_EQUAL_UINT16(8U, d[REG_ZT_PLAN_YOLSUZ]);
    TEST_ASSERT_EQUAL_UINT16(9U, d[REG_ZT_PLAN_GEC]);
    TEST_ASSERT_EQUAL_HEX16(0x0203U, d[REG_ZT_PLAN_PARAM]);
    TEST_ASSERT_EQUAL_UINT16(12U, d[0]);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, d[(8U * REG_ZT_SATIR_BOYU) + REG_ZT_C_MAX]);
    TEST_ASSERT_EQUAL_HEX16(0x0001U, d[(8U * REG_ZT_SATIR_BOYU) + REG_ZT_R_MAX]);
    TEST_ASSERT_EQUAL_HEX16(0x2345U, d[(8U * REG_ZT_SATIR_BOYU) + REG_ZT_R_MAX + 1U]);
    TEST_ASSERT_EQUAL_UINT16(3U, d[(8U * REG_ZT_SATIR_BOYU) + REG_ZT_KACIRMA]);
    TEST_ASSERT_EQUAL_UINT16(4U, d[(8U * REG_ZT_SATIR_BOYU) + REG_ZT_ASIM]);
    TEST_ASSERT_EQUAL_HEX16(0x0001U, d[REG_ZT_IS_SAYISI + 16U]);
    TEST_ASSERT_EQUAL_HEX16(0x86A0U, d[REG_ZT_IS_SAYISI + 17U]);
    TEST_ASSERT_EQUAL_UINT16(242U, d[REG_ZT_YIGIN + 8U]);
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, d[REG_ZT_SURE_S]);
    TEST_ASSERT_EQUAL_UINT16(171U, d[REG_ZT_CPU_MAX]);
    TEST_ASSERT_EQUAL_UINT16(2U, d[REG_ZT_SIFIRLAMA]);
    TEST_ASSERT_EQUAL_UINT16(1U, d[REG_ZT_SOGUK]);
    /* devir blogu (1600-1631) ile guvenli yanit (2000) arasinda */
    TEST_ASSERT_TRUE(REG_IN_TIMING_TABLE >= (REG_IN_DEVIR_TABAN + REG_IN_DEVIR_BOYU));
    TEST_ASSERT_TRUE((REG_IN_TIMING_TABLE + REG_IN_TIMING_TABLE_BOYU) <= REG_IN_SECURE_RESP);

    regmap_zamanlama_kodla(d, NULL);
    TEST_ASSERT_EQUAL_UINT16(0U, d[(8U * REG_ZT_SATIR_BOYU) + REG_ZT_KACIRMA]);
    TEST_ASSERT_EQUAL_UINT16(0U, d[REG_ZT_SOGUK]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_slot_siniflari);
    RUN_TEST(test_c_ve_r_ayri_olculur);
    RUN_TEST(test_bloke_olmadan_yeni_is);
    RUN_TEST(test_otomatik_gorev);
    RUN_TEST(test_butce_asimi_ve_kacirma);
    RUN_TEST(test_robot_satiri_toplanir);
    RUN_TEST(test_kayitsiz_slot_ve_sifirlama);
    RUN_TEST(test_sayac_tasmasi);
    RUN_TEST(test_bfs_olcumu);
    RUN_TEST(test_is_sayaclari);
    RUN_TEST(test_tablo_kodlama);
    return UNITY_END();
}
