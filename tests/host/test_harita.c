/* harita.c testleri: F4 dunya modeli. Dugum hesabi, ozel hucreler, dis
 * duvar ve kapilar, ceplerin tek girisli olmasi, yer grafinin bagli
 * olmasi, her rafa yanasilabilmesi, raf seviyeleri. Metnin GUI ile ayni
 * oldugunu Hangar.Tests/HaritaTestleri denetler. */
#include "unity.h"
#include "harita.h"

#include <string.h>

void setUp(void)
{
    harita_baslat();
}
void tearDown(void) {}

static dugum_t H(int32_t sutun, int32_t satir)
{
    return harita_dugum(sutun, satir);
}

static uint32_t icerde(dugum_t d)
{
    int32_t const su = harita_sutun(d);
    int32_t const sa = harita_satir(d);

    return ((su >= 0) && (su < HRT_SUTUN) && (sa >= 0) && (sa < HRT_SATIR)) ? 1U : 0U;
}

static void test_dugum_hesabi(void)
{
    uint32_t d;

    TEST_ASSERT_EQUAL_HEX16(0U, H(-1, -1));
    TEST_ASSERT_EQUAL_HEX16(HRT_DUGUM_SAYISI - 1U, H(HRT_SUTUN, HRT_SATIR));
    TEST_ASSERT_EQUAL_HEX16(33U, H(0, 0));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, H(-2, 0));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, H(HRT_SUTUN + 1, 0));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, H(0, HRT_SATIR + 1));

    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        pos_t const m = harita_merkez((dugum_t)d);

        TEST_ASSERT_EQUAL_HEX16(d, H(harita_sutun((dugum_t)d), harita_satir((dugum_t)d)));
        TEST_ASSERT_EQUAL_HEX16(d, harita_konumdan(m));
        TEST_ASSERT_EQUAL_INT32(0, m.z_mm);
    }

    /* Hucre sinirlari ve dis halka (negatif koordinat tabana yuvarlanir). */
    {
        pos_t p = { 0, 0, 0 };

        TEST_ASSERT_EQUAL_HEX16(H(0, 0), harita_konumdan(p));
        p.x_mm = 2499;
        TEST_ASSERT_EQUAL_HEX16(H(0, 0), harita_konumdan(p));
        p.x_mm = 2500;
        TEST_ASSERT_EQUAL_HEX16(H(1, 0), harita_konumdan(p));
        p.x_mm = -1;
        TEST_ASSERT_EQUAL_HEX16(H(-1, 0), harita_konumdan(p));
        p.x_mm = -2500;
        TEST_ASSERT_EQUAL_HEX16(H(-1, 0), harita_konumdan(p));
        p.x_mm = -2501;
        TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_konumdan(p));
        p.x_mm = 1250;
        p.y_mm = (HRT_SATIR + 1) * HRT_HUCRE_MM;
        TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_konumdan(p));
    }
    TEST_ASSERT_EQUAL_INT32(0, harita_merkez((dugum_t)HRT_YOK).x_mm);
    TEST_ASSERT_EQUAL_INT32(1250, harita_merkez(H(0, 0)).x_mm);
    TEST_ASSERT_EQUAL_INT32(-1250, harita_merkez(harita_giris(0U)).x_mm);
}

static void test_ozel_hucreler(void)
{
    uint8_t sayi[HRT_BLOK + 1U];
    uint32_t d;
    uint8_t i;

    (void)memset(sayi, 0, sizeof(sayi));
    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        uint8_t const t = harita_tur((dugum_t)d);

        TEST_ASSERT_TRUE(t <= HRT_BLOK);
        sayi[t]++;
    }
    TEST_ASSERT_EQUAL_UINT8(harita_raf_sayisi(), sayi[HRT_RAF]);
    TEST_ASSERT_TRUE(harita_raf_sayisi() <= HRT_RAF_AZAMI);
    TEST_ASSERT_TRUE(harita_raf_sayisi() >= 32U);       /* ENV_URUN_AZAMI kadar yer */
    TEST_ASSERT_EQUAL_UINT8(harita_park_sayisi(), sayi[HRT_PARK]);
    TEST_ASSERT_TRUE(harita_park_sayisi() >= 16U);      /* her robota bir park */
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_SAYISI * HRT_SARJ_DEPO_BASINA, sayi[HRT_SARJ]);
    TEST_ASSERT_EQUAL_UINT8(HRT_RAMPA_SAYISI, sayi[HRT_RAMPA]);
    TEST_ASSERT_EQUAL_UINT8(HRT_RAMPA_SAYISI, sayi[HRT_TESLIM]);
    TEST_ASSERT_EQUAL_UINT8(1U, sayi[HRT_KONTROL]);
    TEST_ASSERT_EQUAL_UINT8(1U, sayi[HRT_IADE]);
    TEST_ASSERT_EQUAL_UINT8(HRT_GIRIS_SAYISI, sayi[HRT_GIRIS]);
    TEST_ASSERT_EQUAL_UINT32(HRT_DUGUM_SAYISI - (HRT_SUTUN * HRT_SATIR) - HRT_GIRIS_SAYISI - HRT_RAMPA_SAYISI,
                             sayi[HRT_DIS]);

    /* Raf listesi ve indeks birbirinin tersi. */
    for (i = 0U; i < harita_raf_sayisi(); i++)
    {
        TEST_ASSERT_EQUAL_UINT8(HRT_RAF, harita_tur(harita_raf(i)));
        TEST_ASSERT_EQUAL_UINT8(i, harita_raf_indeksi(harita_raf(i)));
    }
    TEST_ASSERT_EQUAL_HEX8(0xFFU, harita_raf_indeksi(H(0, 1)));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_raf(harita_raf_sayisi()));

    /* Sarj istasyonlari kendi depolarinda. */
    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        TEST_ASSERT_EQUAL_UINT8(HRT_SARJ, harita_tur(harita_sarj(i, 0U)));
        TEST_ASSERT_EQUAL_UINT8(HRT_SARJ, harita_tur(harita_sarj(i, 1U)));
        TEST_ASSERT_EQUAL_UINT8(i, harita_depo(harita_sarj(i, 0U)));
        TEST_ASSERT_EQUAL_UINT8(i, harita_depo(harita_sarj(i, 1U)));
    }
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_sarj(HNG_DEPO_SAYISI, 0U));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_sarj(0U, HRT_SARJ_DEPO_BASINA));

    /* Kapilar ve istasyonlar (README "F4: dunya modeli"). */
    TEST_ASSERT_EQUAL_HEX16(H(-1, 2), harita_giris(0U));
    TEST_ASSERT_EQUAL_HEX16(H(-1, 5), harita_giris(1U));
    TEST_ASSERT_EQUAL_HEX16(H(-1, 8), harita_giris(2U));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_giris(HRT_GIRIS_SAYISI));
    for (i = 0U; i < HRT_GIRIS_SAYISI; i++)
    {
        TEST_ASSERT_EQUAL_UINT8(HRT_GIRIS, harita_tur(harita_giris(i)));
        TEST_ASSERT_EQUAL_UINT8(i, harita_giris_indeksi(harita_giris(i)));
        /* kapi A'nin sol duvarinda, iceri tek gecis */
        TEST_ASSERT_TRUE(harita_gecis_var(harita_giris(i), H(0, harita_satir(harita_giris(i)))));
    }
    TEST_ASSERT_EQUAL_HEX8(0xFFU, harita_giris_indeksi(H(-1, 4)));
    TEST_ASSERT_EQUAL_HEX8(0xFFU, harita_giris_indeksi((dugum_t)HRT_YOK));
    TEST_ASSERT_EQUAL_HEX16(H(24, 0), harita_rampa(0U));
    TEST_ASSERT_EQUAL_HEX16(H(25, 0), harita_rampa(1U));
    TEST_ASSERT_EQUAL_HEX16(H(24, -1), harita_teslim(0U));
    TEST_ASSERT_EQUAL_HEX16(H(25, -1), harita_teslim(1U));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_rampa(HRT_RAMPA_SAYISI));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_teslim(HRT_RAMPA_SAYISI));
    TEST_ASSERT_EQUAL_HEX16(H(15, 5), harita_kontrol());
    TEST_ASSERT_EQUAL_HEX16(H(17, 2), harita_iade());
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_B, harita_depo(harita_kontrol()));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_C, harita_depo(harita_rampa(0U)));
}

static void test_depo_ve_uzaklik(void)
{
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_A, harita_depo(H(0, 0)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_A, harita_depo(H(9, 9)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_B, harita_depo(H(10, 0)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_B, harita_depo(H(19, 9)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_C, harita_depo(H(20, 0)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_C, harita_depo(H(29, 9)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_A, harita_depo(harita_giris(0U)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_A, harita_depo(harita_giris(2U)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_C, harita_depo(harita_teslim(1U)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_SAYISI, harita_depo(H(-1, 0)));
    TEST_ASSERT_EQUAL_UINT8(HNG_DEPO_SAYISI, harita_depo((dugum_t)HRT_YOK));

    TEST_ASSERT_EQUAL_INT32(0, harita_uzaklik_mm(H(3, 3), H(3, 3)));
    TEST_ASSERT_EQUAL_INT32(5 * HRT_HUCRE_MM, harita_uzaklik_mm(H(0, 0), H(2, 3)));
    TEST_ASSERT_EQUAL_INT32(5 * HRT_HUCRE_MM, harita_uzaklik_mm(H(2, 3), H(0, 0)));
    TEST_ASSERT_EQUAL_INT32(0x7FFFFFFF, harita_uzaklik_mm(H(0, 0), (dugum_t)HRT_YOK));
}

/* Dis halkadan depoya yalnizca GIRIS ve TESLIM kapilarindan girilir;
 * dis halka icinde gecis yoktur. Depo icinde dikey gecis hep vardir. */
static void test_dis_duvar_ve_kapilar(void)
{
    uint32_t d;

    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        dugum_t komsu[4];
        uint8_t const t = harita_tur((dugum_t)d);
        int32_t const su = harita_sutun((dugum_t)d);
        int32_t const sa = harita_satir((dugum_t)d);

        if (icerde((dugum_t)d) == 0U)
        {
            uint8_t const kapi = ((t == HRT_GIRIS) || (t == HRT_TESLIM)) ? 1U : 0U;
            uint8_t yon;

            TEST_ASSERT_TRUE((t == HRT_DIS) || (kapi != 0U));
            TEST_ASSERT_EQUAL_UINT8(0U, harita_gecilir((dugum_t)d, 1U));    /* drone cikmaz */
            for (yon = 0U; yon < 4U; yon++)
            {
                static const int8_t dsu[4] = { 1, -1, 0, 0 };
                static const int8_t dsa[4] = { 0, 0, 1, -1 };
                dugum_t const n = H(su + dsu[yon], sa + dsa[yon]);

                if ((n != (dugum_t)HRT_YOK) && (icerde(n) != 0U))
                {
                    TEST_ASSERT_EQUAL_UINT8(kapi, harita_gecis_var((dugum_t)d, n));
                    TEST_ASSERT_EQUAL_UINT8(kapi, harita_gecis_var(n, (dugum_t)d));
                }
                else if (n != (dugum_t)HRT_YOK)
                {
                    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecis_var((dugum_t)d, n));
                }
                else
                {
                    /* haritanin disi */
                }
            }
        }
        else
        {
            TEST_ASSERT_EQUAL_UINT8(1U, harita_gecilir((dugum_t)d, 1U));    /* drone her yerde */
            if (sa > 0)
            {
                TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var((dugum_t)d, H(su, sa - 1)));
            }
        }
        /* harita_komsular yalnizca gecisi olan ve gecilebilen hucreleri verir. */
        {
            uint8_t const n = harita_komsular((dugum_t)d, 0U, komsu);
            uint8_t k;

            TEST_ASSERT_TRUE(n <= 4U);
            for (k = 0U; k < n; k++)
            {
                TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var((dugum_t)d, komsu[k]));
                TEST_ASSERT_EQUAL_UINT8(1U, harita_gecilir(komsu[k], 0U));
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecis_var(H(0, 0), H(1, 1)));       /* capraz */
    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecis_var(H(0, 0), H(2, 0)));       /* komsu degil */
    TEST_ASSERT_EQUAL_UINT8(0U, harita_gecis_var(H(0, 0), (dugum_t)HRT_YOK));
}

/* Park ve sarj yerleri cep: tek girisli, bekleyen robot yol kesmez. */
static void test_park_ve_sarj_cep(void)
{
    uint32_t d;

    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        uint8_t const t = harita_tur((dugum_t)d);

        if ((t == HRT_PARK) || (t == HRT_SARJ))
        {
            dugum_t komsu[4];

            TEST_ASSERT_EQUAL_UINT8(1U, harita_komsular((dugum_t)d, 0U, komsu));
            TEST_ASSERT_EQUAL_UINT8(HRT_KORIDOR, harita_tur(komsu[0]));
        }
    }
}

/* Yer robotunun gecebildigi her hucreye giristen ulasilir. */
static void test_yer_grafi_bagli(void)
{
    static uint8_t goruldu[HRT_DUGUM_SAYISI];
    static dugum_t kuyruk[HRT_DUGUM_SAYISI];
    uint32_t bas = 0U;
    uint32_t son = 0U;
    uint32_t d;

    (void)memset(goruldu, 0, sizeof(goruldu));
    kuyruk[son++] = harita_giris(1U);
    goruldu[harita_giris(1U)] = 1U;
    while (bas < son)
    {
        dugum_t komsu[4];
        uint8_t const n = harita_komsular(kuyruk[bas++], 0U, komsu);
        uint8_t k;

        for (k = 0U; k < n; k++)
        {
            if (goruldu[komsu[k]] == 0U)
            {
                goruldu[komsu[k]] = 1U;
                kuyruk[son++] = komsu[k];
            }
        }
    }
    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        TEST_ASSERT_EQUAL_UINT8(harita_gecilir((dugum_t)d, 0U), goruldu[d]);
    }
}

/* Gecilemeyen is hucrelerine (raf, kontrol, iade, teslim) bitisik bir
 * gecilebilir hucreden yanasilir; koridor varsa o secilir. */
static void yanasma_denetle(dugum_t d)
{
    dugum_t const e = harita_erisim(d);

    TEST_ASSERT_TRUE(e != (dugum_t)HRT_YOK);
    TEST_ASSERT_EQUAL_UINT8(1U, harita_gecis_var(d, e));
    TEST_ASSERT_EQUAL_UINT8(1U, harita_gecilir(e, 0U));
}

static void test_her_is_hucresine_yanasilir(void)
{
    uint8_t i;

    for (i = 0U; i < harita_raf_sayisi(); i++)
    {
        yanasma_denetle(harita_raf(i));
        TEST_ASSERT_EQUAL_UINT8(HRT_KORIDOR, harita_tur(harita_erisim(harita_raf(i))));
    }
    yanasma_denetle(harita_kontrol());
    yanasma_denetle(harita_iade());
    yanasma_denetle(harita_teslim(0U));
    yanasma_denetle(harita_teslim(1U));
    /* Teslim yuvasinin yanasma yeri ustundeki rampa. */
    TEST_ASSERT_EQUAL_HEX16(harita_rampa(0U), harita_erisim(harita_teslim(0U)));
    TEST_ASSERT_EQUAL_HEX16(harita_rampa(1U), harita_erisim(harita_teslim(1U)));
    /* Gecilebilir hucre kendisi; blok ve dis duvar yanasilmaz. */
    TEST_ASSERT_EQUAL_HEX16(H(0, 1), harita_erisim(H(0, 1)));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, harita_erisim((dugum_t)HRT_YOK));
}

static void test_raf_seviyeleri(void)
{
    uint8_t seviye[4] = { 0U, 0U, 0U, 0U };
    uint8_t i;

    for (i = 0U; i < harita_raf_sayisi(); i++)
    {
        dugum_t const r = harita_raf(i);
        int32_t const z = harita_raf_z(r);
        dugum_t const sag = H(harita_sutun(r) + 1, harita_satir(r));
        dugum_t const ust = H(harita_sutun(r), harita_satir(r) + 1);

        TEST_ASSERT_TRUE((z == 0) || (z == 1500) || (z == 3000) || (z == 4500));
        seviye[z / 1500]++;
        /* Komsu raflar farkli yukseklikte. */
        if (harita_tur(sag) == HRT_RAF)
        {
            TEST_ASSERT_TRUE(harita_raf_z(sag) != z);
        }
        if (harita_tur(ust) == HRT_RAF)
        {
            TEST_ASSERT_TRUE(harita_raf_z(ust) != z);
        }
    }
    for (i = 0U; i < 4U; i++)
    {
        TEST_ASSERT_TRUE(seviye[i] > 0U);
    }
    TEST_ASSERT_EQUAL_INT32(0, harita_raf_z(H(0, 1)));
    TEST_ASSERT_EQUAL_INT32(0, harita_raf_z((dugum_t)HRT_YOK));
}

/* F8: tablodan okunan komsular tanimla (gecis var ve hucre gecilir) ayni,
 * sira +x, -x, +y, -y; her dugum, yer robotu ve drone. */
static void test_komsu_tablosu_tanimla_ayni(void)
{
    static const int32_t dsu[4] = { 1, -1, 0, 0 };
    static const int32_t dsa[4] = { 0, 0, 1, -1 };
    uint32_t d;
    uint8_t ucan;
    uint32_t toplam = 0U;

    for (ucan = 0U; ucan < 2U; ucan++)
    {
        for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
        {
            dugum_t beklenen[4];
            dugum_t komsu[4];
            uint8_t adet = 0U;
            uint8_t i;
            int32_t const su = harita_sutun((dugum_t)d);
            int32_t const sa = harita_satir((dugum_t)d);

            for (i = 0U; i < 4U; i++)
            {
                dugum_t const n = harita_dugum(su + dsu[i], sa + dsa[i]);

                if ((n != (dugum_t)HRT_YOK) && (harita_gecis_var((dugum_t)d, n) != 0U) &&
                    (harita_gecilir(n, ucan) != 0U))
                {
                    beklenen[adet] = n;
                    adet++;
                }
            }
            TEST_ASSERT_EQUAL_UINT8(adet, harita_komsular((dugum_t)d, ucan, komsu));
            if (adet > 0U)
            {
                TEST_ASSERT_EQUAL_HEX16_ARRAY(beklenen, komsu, adet);
            }
            toplam += adet;
        }
    }
    TEST_ASSERT_TRUE(toplam > 1000U);
    TEST_ASSERT_EQUAL_UINT8(0U, harita_komsular((dugum_t)HRT_DUGUM_SAYISI, 0U, NULL));
}

static void test_baslat_tekrarlanabilir(void)
{
    dugum_t ilk[HRT_RAF_AZAMI];
    uint8_t const n = harita_raf_sayisi();
    uint8_t i;

    for (i = 0U; i < n; i++)
    {
        ilk[i] = harita_raf(i);
    }
    harita_baslat();
    TEST_ASSERT_EQUAL_UINT8(n, harita_raf_sayisi());
    for (i = 0U; i < n; i++)
    {
        TEST_ASSERT_EQUAL_HEX16(ilk[i], harita_raf(i));
    }
}

/* F6: deponun servis park yeri son park hucresi (GUI Harita.ServisParki ile
 * ayni: 330, 335, 347); baska hucre servis parki degil. */
static void test_servis_parklari(void)
{
    static const dugum_t beklenen[HNG_DEPO_SAYISI] = { 330U, 335U, 347U };
    uint8_t depo;
    uint32_t say = 0U;
    uint32_t d;

    for (depo = 0U; depo < HNG_DEPO_SAYISI; depo++)
    {
        dugum_t const p = harita_servis_parki(depo);

        TEST_ASSERT_EQUAL_UINT16(beklenen[depo], p);
        TEST_ASSERT_EQUAL_UINT8(HRT_PARK, harita_tur(p));
        TEST_ASSERT_EQUAL_UINT8(depo, harita_depo(p));
    }
    TEST_ASSERT_EQUAL_UINT16(HRT_YOK, harita_servis_parki(HNG_DEPO_SAYISI));
    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        say += harita_servis_parki_mi((dugum_t)d);
    }
    TEST_ASSERT_EQUAL_UINT32(HNG_DEPO_SAYISI, say);
    TEST_ASSERT_EQUAL_UINT8(0U, harita_servis_parki_mi((dugum_t)HRT_YOK));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dugum_hesabi);
    RUN_TEST(test_ozel_hucreler);
    RUN_TEST(test_depo_ve_uzaklik);
    RUN_TEST(test_dis_duvar_ve_kapilar);
    RUN_TEST(test_park_ve_sarj_cep);
    RUN_TEST(test_yer_grafi_bagli);
    RUN_TEST(test_her_is_hucresine_yanasilir);
    RUN_TEST(test_raf_seviyeleri);
    RUN_TEST(test_baslat_tekrarlanabilir);
    RUN_TEST(test_komsu_tablosu_tanimla_ayni);
    RUN_TEST(test_servis_parklari);
    return UNITY_END();
}
