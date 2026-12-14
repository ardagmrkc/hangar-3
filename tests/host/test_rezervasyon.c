/* rezervasyon.c testleri: hucre rezervasyonu (carpisma onleme), iki
 * katman, yol boyunca sirali alma, bekleme kaydi, toplu birakma ve
 * ReservationMutex'in kilit sirasindaki yeri (2). */
#include "unity.h"
#include "rezervasyon.h"
#include "kilit.h"

#include <string.h>

#define R1  0x10U
#define R2  0x11U
#define R3  0x12U

void setUp(void)
{
    harita_baslat();
    kilit_baslat();
    rez_sifirla();
    (void)memset(&g_rez, 0, sizeof(g_rez));
}

void tearDown(void)
{
    /* Her fonksiyon kilidi kendisi alip birakir. */
    TEST_ASSERT_EQUAL_HEX32(0U, kilit_tutulan());
}

static dugum_t H(int32_t sutun, int32_t satir)
{
    return harita_dugum(sutun, satir);
}

static void test_tek_hucre(void)
{
    dugum_t const d = H(3, 1);

    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT8(R1, rez_sahibi(REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, d));      /* zaten onun */
    TEST_ASSERT_EQUAL_UINT32(0U, rez_al(R2, REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT32(1U, g_rez.engellenen);
    TEST_ASSERT_EQUAL_UINT8(R1, rez_sahibi(REZ_KATMAN_YER, d));

    rez_birak(R2, REZ_KATMAN_YER, d);                                   /* onun degil */
    TEST_ASSERT_EQUAL_UINT8(R1, rez_sahibi(REZ_KATMAN_YER, d));
    rez_birak(R1, REZ_KATMAN_YER, d);
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);
}

/* Drone hava katmaninda yer robotuyla carpismaz. */
static void test_katmanlar_bagimsiz(void)
{
    dugum_t const d = H(5, 1);

    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_HAVA, d));
    TEST_ASSERT_EQUAL_UINT8(R1, rez_sahibi(REZ_KATMAN_YER, d));
    TEST_ASSERT_EQUAL_UINT8(R2, rez_sahibi(REZ_KATMAN_HAVA, d));
    TEST_ASSERT_EQUAL_UINT32(0U, rez_al(R3, REZ_KATMAN_HAVA, d));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_robot_hucre_sayisi(R1, REZ_KATMAN_YER));
    TEST_ASSERT_EQUAL_UINT32(0U, rez_robot_hucre_sayisi(R1, REZ_KATMAN_HAVA));
}

/* Yol boyunca sirali alma: ilk alinamayanda durur. */
static void test_yol_boyunca_sirali(void)
{
    dugum_t yol[6];
    uint8_t eng = 0xEEU;
    int32_t i;

    for (i = 0; i < 6; i++)
    {
        yol[i] = H(i, 1);
    }
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, yol[0]));  /* bulundugu hucre */
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_YER, yol[4]));

    /* yol[1..5]: 1, 2, 3 alinir, 4 R2'nin. */
    TEST_ASSERT_EQUAL_UINT16(3U, rez_yol_al(R1, REZ_KATMAN_YER, yol, 0U, 5U, &eng));
    TEST_ASSERT_EQUAL_UINT8(R1, rez_sahibi(REZ_KATMAN_YER, yol[3]));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, yol[5]));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_bekledigi(R1));
    TEST_ASSERT_EQUAL_UINT32(4U, rez_robot_hucre_sayisi(R1, REZ_KATMAN_YER));

    /* Onundeki ilk hucre doluysa hic alinmaz ve bekledigi yazilir. */
    TEST_ASSERT_EQUAL_UINT16(0U, rez_yol_al(R1, REZ_KATMAN_YER, yol, 3U, 5U, &eng));
    TEST_ASSERT_EQUAL_UINT8(R2, eng);
    TEST_ASSERT_EQUAL_UINT8(R2, rez_bekledigi(R1));

    /* R2 gidince kalan alinir, bekleme kaydi silinir. */
    rez_robotu_birak(R2, REZ_KATMAN_YER, (dugum_t)HRT_YOK);
    TEST_ASSERT_EQUAL_UINT16(2U, rez_yol_al(R1, REZ_KATMAN_YER, yol, 3U, 5U, &eng));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_bekledigi(R1));

    /* Gecersiz girdiler. */
    TEST_ASSERT_EQUAL_UINT16(0U, rez_yol_al(R1, REZ_KATMAN_YER, NULL, 0U, 5U, &eng));
    TEST_ASSERT_EQUAL_UINT16(0U, rez_yol_al(R1, REZ_KATMAN_SAYISI, yol, 0U, 5U, &eng));
}

static void test_robotu_birak_ve_engeller(void)
{
    static uint8_t engel[HRT_DUGUM_SAYISI];
    int32_t i;
    uint32_t say = 0U;
    uint32_t d;

    for (i = 0; i < 4; i++)
    {
        TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, H(i, 1)));
    }
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_YER, H(10, 1)));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_HAVA, H(11, 1)));

    /* Baskalarinin yer katmanindaki hucreleri engel; kendi hucreleri degil. */
    rez_engeller(R1, REZ_KATMAN_YER, engel);
    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        say += engel[d];
    }
    TEST_ASSERT_EQUAL_UINT32(1U, say);
    TEST_ASSERT_EQUAL_UINT8(1U, engel[H(10, 1)]);
    TEST_ASSERT_EQUAL_UINT8(0U, engel[H(11, 1)]);
    TEST_ASSERT_EQUAL_UINT8(0U, engel[H(0, 1)]);

    /* Bulundugu hucre haric hepsini birakir. */
    rez_robotu_birak(R1, REZ_KATMAN_YER, H(2, 1));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_robot_hucre_sayisi(R1, REZ_KATMAN_YER));
    TEST_ASSERT_EQUAL_UINT8(R1, rez_sahibi(REZ_KATMAN_YER, H(2, 1)));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, H(0, 1)));
    rez_robotu_birak(R1, REZ_KATMAN_YER, (dugum_t)HRT_YOK);
    TEST_ASSERT_EQUAL_UINT32(0U, rez_robot_hucre_sayisi(R1, REZ_KATMAN_YER));
    /* Baska robotun ve baska katmanin hucrelerine dokunulmaz. */
    TEST_ASSERT_EQUAL_UINT8(R2, rez_sahibi(REZ_KATMAN_YER, H(10, 1)));
    TEST_ASSERT_EQUAL_UINT8(R2, rez_sahibi(REZ_KATMAN_HAVA, H(11, 1)));

    rez_sifirla();
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, H(10, 1)));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_HAVA, H(11, 1)));
}

/* F6: arizali robot iki hucre tutar (bulundugu ve onundeki); hucreleri
 * yalnizca o hareketsizken kalici engeldir. */
static void test_hareketsiz_robot(void)
{
    static uint8_t engel[HRT_DUGUM_SAYISI];
    int32_t i;
    uint32_t say = 0U;
    uint32_t d;

    for (i = 0; i < 4; i++)
    {
        TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, H(i, 1)));
    }
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_YER, H(10, 1)));
    rez_robotu_birak_iki(R1, REZ_KATMAN_YER, H(1, 1), H(2, 1));
    TEST_ASSERT_EQUAL_UINT32(2U, rez_robot_hucre_sayisi(R1, REZ_KATMAN_YER));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, H(0, 1)));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, H(3, 1)));

    rez_hareketsiz_engeller(R2, REZ_KATMAN_YER, engel);
    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        say += engel[d];
    }
    TEST_ASSERT_EQUAL_UINT32(0U, say);      /* kimse arizali degil */

    rez_hareketsiz_yaz(R1, 1U);
    TEST_ASSERT_EQUAL_UINT8(1U, rez_hareketsiz(R1));
    TEST_ASSERT_EQUAL_UINT8(0U, rez_hareketsiz(R2));
    rez_hareketsiz_engeller(R2, REZ_KATMAN_YER, engel);
    for (d = 0U; d < HRT_DUGUM_SAYISI; d++)
    {
        say += engel[d];
    }
    TEST_ASSERT_EQUAL_UINT32(2U, say);
    TEST_ASSERT_EQUAL_UINT8(1U, engel[H(1, 1)]);
    TEST_ASSERT_EQUAL_UINT8(1U, engel[H(2, 1)]);
    rez_hareketsiz_engeller(R1, REZ_KATMAN_YER, engel);     /* kendi hucreleri degil */
    TEST_ASSERT_EQUAL_UINT8(0U, engel[H(1, 1)]);
    TEST_ASSERT_EQUAL_UINT8(0U, engel[H(10, 1)]);           /* R2 hareketli */

    rez_hareketsiz_yaz(R1, 0U);
    rez_hareketsiz_engeller(R2, REZ_KATMAN_YER, engel);
    TEST_ASSERT_EQUAL_UINT8(0U, engel[H(1, 1)]);
    rez_hareketsiz_yaz(R1, 1U);
    rez_sifirla();
    TEST_ASSERT_EQUAL_UINT8(0U, rez_hareketsiz(R1));
    rez_hareketsiz_yaz(0x05U, 1U);                          /* gecersiz kimlik */
    TEST_ASSERT_EQUAL_UINT8(0U, rez_hareketsiz(0x05U));
}

static void test_hedef_ve_konum_kayitlari(void)
{
    rez_hedef_yaz(R1, H(7, 7));
    rez_konum_yaz(R1, H(0, 1));
    TEST_ASSERT_EQUAL_HEX16(H(7, 7), rez_hedef(R1));
    TEST_ASSERT_EQUAL_HEX16(H(0, 1), rez_konum(R1));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, rez_hedef(R2));
    rez_sifirla();
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, rez_hedef(R1));
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, rez_konum(R1));
    /* Gecersiz robot kimligi. */
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, rez_hedef(0x05U));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_bekledigi(0x40U));
}

static void test_gecersiz_girdiler(void)
{
    TEST_ASSERT_EQUAL_UINT32(0U, rez_al(R1, REZ_KATMAN_YER, (dugum_t)HRT_YOK));
    TEST_ASSERT_EQUAL_UINT32(0U, rez_al(R1, REZ_KATMAN_SAYISI, H(0, 1)));
    TEST_ASSERT_EQUAL_UINT32(0U, rez_al(REZ_BOS, REZ_KATMAN_YER, H(0, 1)));
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, (dugum_t)HRT_YOK));
    rez_birak(R1, REZ_KATMAN_YER, (dugum_t)HRT_YOK);
}

/* Kilit sirasi: JobTable (1) tutarken rezervasyon (2) alinabilir;
 * Inventory (3) tutarken alinamaz, islem basarisiz ve sayilir. */
static void test_kilit_sirasi(void)
{
    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_IS_TABLOSU));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, H(0, 1)));
    kilit_birak(KILIT_IS_TABLOSU);
    TEST_ASSERT_EQUAL_UINT32(0U, g_kilit.sira_ihlali);

    TEST_ASSERT_EQUAL_UINT32(1U, kilit_al(KILIT_ENVANTER));
    TEST_ASSERT_EQUAL_UINT32(0U, rez_al(R1, REZ_KATMAN_YER, H(1, 1)));
    kilit_birak(KILIT_ENVANTER);
    TEST_ASSERT_EQUAL_UINT32(1U, g_kilit.sira_ihlali);
    TEST_ASSERT_EQUAL_UINT32(1U, g_rez.kilit_hatasi);
    TEST_ASSERT_EQUAL_UINT8(REZ_BOS, rez_sahibi(REZ_KATMAN_YER, H(1, 1)));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_tek_hucre);
    RUN_TEST(test_katmanlar_bagimsiz);
    RUN_TEST(test_yol_boyunca_sirali);
    RUN_TEST(test_robotu_birak_ve_engeller);
    RUN_TEST(test_hareketsiz_robot);
    RUN_TEST(test_hedef_ve_konum_kayitlari);
    RUN_TEST(test_gecersiz_girdiler);
    RUN_TEST(test_kilit_sirasi);
    return UNITY_END();
}
