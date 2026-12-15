/* rezervasyon.c testleri: durulan yerlerin rezervasyonu (park, sarj), iki
 * katman, toplu birakma, robot kayitlari ve ReservationMutex'in kilit
 * sirasindaki yeri (2). */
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

static void test_robotu_birak(void)
{
    int32_t i;

    for (i = 0; i < 4; i++)
    {
        TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R1, REZ_KATMAN_YER, H(i, 1)));
    }
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_YER, H(10, 1)));
    TEST_ASSERT_EQUAL_UINT32(1U, rez_al(R2, REZ_KATMAN_HAVA, H(11, 1)));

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
    TEST_ASSERT_EQUAL_HEX16(HRT_YOK, rez_konum(0x40U));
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
        RUN_TEST(test_robotu_birak);
    RUN_TEST(test_hedef_ve_konum_kayitlari);
    RUN_TEST(test_gecersiz_girdiler);
    RUN_TEST(test_kilit_sirasi);
    return UNITY_END();
}
