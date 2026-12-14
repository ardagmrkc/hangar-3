/* log_kayit.c testleri: 32 baytlik kayit ve CRC, kara kutu halkalari
 * (acilista koruma, dokum sonrasi birakma), LOG_RECORD yuku; log_host ile
 * LogQueue dolulugu (LOG_DROPS) ve seq boslugu. */
#include "unity.h"
#include "log_kayit.h"
#include "log_host.h"
#include "hangar_types.h"

#include <string.h>

static kara_kutu_t kk;

void setUp(void)
{
    (void)memset(&kk, 0x77, sizeof(kk));    /* guc acilisi: rastgele RAM */
    log_host_sifirla();
}

void tearDown(void) {}

static log_rec_t kayit(uint16_t seq)
{
    log_rec_t k;
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    log_arg32(a, 0U, 0x11223344UL + seq);
    log_kayit_doldur(&k, 1000U * seq, seq, LOG_SRC_SISTEM, HNG_LOG_INFO, EVT_BOOT, a, 4U);
    return k;
}

static void test_kayit_ve_crc(void)
{
    log_rec_t k;
    uint8_t a[24];
    uint8_t const *const b = (const uint8_t *)&k;

    (void)memset(a, 0xEE, sizeof(a));
    log_kayit_doldur(&k, 0x01020304UL, 0x0506U, 0x10U, HNG_LOG_WARN, EVT_ESTOP, a, 24U);
    TEST_ASSERT_EQUAL_UINT32(32U, (uint32_t)sizeof(k));
    TEST_ASSERT_EQUAL_HEX8(0x04U, b[0]);                /* little-endian, bellekteki gibi */
    TEST_ASSERT_EQUAL_HEX8(0x06U, b[4]);
    TEST_ASSERT_EQUAL_HEX8(0x10U, b[6]);
    TEST_ASSERT_EQUAL_HEX8((uint8_t)EVT_ESTOP, b[8]);
    TEST_ASSERT_EQUAL_HEX8(0xEEU, k.args[LOG_ARG_BOYU - 1U]);   /* 20'de kesildi */
    TEST_ASSERT_EQUAL_UINT32(1U, log_kayit_gecerli(&k));
    k.args[3] ^= 0x01U;
    TEST_ASSERT_EQUAL_UINT32(0U, log_kayit_gecerli(&k));
    TEST_ASSERT_EQUAL_UINT32(0U, log_kayit_gecerli(NULL));

    log_kayit_doldur(&k, 0U, 0U, 0U, 0U, 0U, NULL, 5U);
    TEST_ASSERT_EQUAL_HEX8(0U, k.args[0]);
}

static void test_arg_paketleme(void)
{
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    log_arg16(a, 0U, 0xABCDU);
    log_arg32(a, 2U, 0x11223344UL);
    log_arg32(a, 18U, 0xFFFFFFFFUL);                    /* tasar: yazilmaz */
    TEST_ASSERT_EQUAL_HEX8(0xCDU, a[0]);
    TEST_ASSERT_EQUAL_HEX8(0xABU, a[1]);
    TEST_ASSERT_EQUAL_HEX8(0x44U, a[2]);
    TEST_ASSERT_EQUAL_HEX8(0x11U, a[5]);
    TEST_ASSERT_EQUAL_HEX8(0U, a[18]);
}

static void test_ilk_acilis_ve_halka(void)
{
    uint32_t i;
    uint32_t h;

    TEST_ASSERT_EQUAL_UINT32(0U, bb_acilis(&kk, 1U));
    TEST_ASSERT_EQUAL_UINT32(BB_HALKA, bb_bul(&kk, BB_KORUNAN));
    h = bb_bul(&kk, BB_AKTIF);
    TEST_ASSERT_LESS_THAN_UINT32(BB_HALKA, h);

    for (i = 0U; i < (BB_KAYIT + 10U); i++)
    {
        log_rec_t const k = kayit((uint16_t)i);

        bb_ekle(&kk, &k);
    }
    TEST_ASSERT_EQUAL_UINT32(BB_KAYIT, kk.halka[h].adet);
    TEST_ASSERT_EQUAL_UINT16(10U, bb_kayit(&kk, h, 0U)->seq);             /* en eski */
    TEST_ASSERT_EQUAL_UINT16(BB_KAYIT + 9U, bb_kayit(&kk, h, BB_KAYIT - 1U)->seq);
    TEST_ASSERT_NULL(bb_kayit(&kk, h, BB_KAYIT));
}

static void test_fault_sonrasi_koruma_ve_dokum(void)
{
    uint32_t i;
    uint32_t korunan;
    uint32_t aktif;

    (void)bb_acilis(&kk, 1U);
    for (i = 0U; i < 50U; i++)
    {
        log_rec_t const k = kayit((uint16_t)i);

        bb_ekle(&kk, &k);
    }

    /* Fault -> reset: .noinit RAM korunur */
    TEST_ASSERT_EQUAL_UINT32(50U, bb_acilis(&kk, 2U));
    korunan = bb_bul(&kk, BB_KORUNAN);
    aktif = bb_bul(&kk, BB_AKTIF);
    TEST_ASSERT_LESS_THAN_UINT32(BB_HALKA, korunan);
    TEST_ASSERT_LESS_THAN_UINT32(BB_HALKA, aktif);
    TEST_ASSERT_NOT_EQUAL(korunan, aktif);
    TEST_ASSERT_EQUAL_UINT32(0U, kk.halka[aktif].adet);
    TEST_ASSERT_EQUAL_UINT32(1U, kk.halka[korunan].acilis);
    TEST_ASSERT_EQUAL_UINT16(49U, bb_kayit(&kk, korunan, 49U)->seq);      /* son kayitlar */

    /* Yeni calisma kayit yazar; korunan dokune kadar kalir (bir reset daha
     * olsa bile yeni calismanin kayitlari bossa korunan degismez) */
    TEST_ASSERT_EQUAL_UINT32(50U, bb_acilis(&kk, 3U));
    TEST_ASSERT_EQUAL_UINT32(korunan, bb_bul(&kk, BB_KORUNAN));

    {
        log_rec_t const k = kayit(500U);

        bb_ekle(&kk, &k);
    }
    /* Bir fault daha: en yeni calisma korunur, eskisi gider */
    TEST_ASSERT_EQUAL_UINT32(1U, bb_acilis(&kk, 4U));
    TEST_ASSERT_EQUAL_UINT16(500U, bb_kayit(&kk, bb_bul(&kk, BB_KORUNAN), 0U)->seq);

    bb_korunani_birak(&kk);                     /* GUI BLACKBOX_DUMP */
    TEST_ASSERT_EQUAL_UINT32(BB_HALKA, bb_bul(&kk, BB_KORUNAN));
    TEST_ASSERT_LESS_THAN_UINT32(BB_HALKA, bb_bul(&kk, BB_AKTIF));
}

static void test_bozuk_baslik(void)
{
    uint32_t h;
    log_rec_t const k = kayit(1U);

    (void)bb_acilis(&kk, 1U);
    bb_ekle(&kk, &k);
    h = bb_bul(&kk, BB_AKTIF);
    kk.halka[h].bas = 9999U;                    /* CRC tutmaz */
    TEST_ASSERT_EQUAL_UINT32(0U, bb_acilis(&kk, 2U));
    TEST_ASSERT_EQUAL_UINT32(BB_HALKA, bb_bul(&kk, BB_KORUNAN));
}

static void test_log_record_yuku(void)
{
    log_rec_t k[LOG_CERCEVE_KAYIT + 1U];
    uint8_t yuk[LOG_YUK_AZAMI + 32U];
    uint32_t i;

    for (i = 0U; i < (LOG_CERCEVE_KAYIT + 1U); i++)
    {
        k[i] = kayit((uint16_t)i);
    }
    TEST_ASSERT_EQUAL_UINT32(1282U, LOG_YUK_AZAMI);
    TEST_ASSERT_EQUAL_UINT32(2U + 64U, (uint32_t)log_yuk_kodla(LOG_BAYRAK_REPLAY, k, 2U, yuk, sizeof(yuk)));
    TEST_ASSERT_EQUAL_HEX8(LOG_BAYRAK_REPLAY, yuk[0]);
    TEST_ASSERT_EQUAL_UINT8(2U, yuk[1]);
    TEST_ASSERT_EQUAL_MEMORY(&k[1], &yuk[2U + 32U], 32U);
    TEST_ASSERT_EQUAL_UINT32(LOG_YUK_AZAMI,
                             (uint32_t)log_yuk_kodla(0U, k, LOG_CERCEVE_KAYIT, yuk, sizeof(yuk)));
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)log_yuk_kodla(0U, k, LOG_CERCEVE_KAYIT + 1U, yuk, sizeof(yuk)));
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)log_yuk_kodla(0U, k, 0U, yuk, sizeof(yuk)));
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)log_yuk_kodla(0U, k, 2U, yuk, 10U));
}

/* LogQueue 128: sel durumunda yazan bloklanmaz, LOG_DROPS artar, seq
 * boslugu PC'de kaybi gosterir. */
static void test_sel_kayip_ve_seq(void)
{
    log_rec_t al[128];
    uint32_t i;

    log_host_kapasite(128U);
    for (i = 0U; i < 600U; i++)
    {
        log_olay(LOG_SRC_DISPATCHER, HNG_LOG_ERROR, EVT_QUEUE_FULL, NULL, 0U);
    }
    TEST_ASSERT_EQUAL_UINT32(128U, log_host_yazilan());
    TEST_ASSERT_EQUAL_UINT32(472U, log_host_kayip());
    TEST_ASSERT_EQUAL_UINT16(600U, log_host_seq());

    TEST_ASSERT_EQUAL_UINT32(128U, log_host_al(al, 128U));
    log_olay(LOG_SRC_SISTEM, HNG_LOG_INFO, EVT_BOOT, NULL, 0U);
    TEST_ASSERT_EQUAL_UINT32(1U, log_host_al(al, 1U));
    TEST_ASSERT_EQUAL_UINT16(600U, al[0].seq);              /* 128..599 kayip: bosluk */

    log_host_seviye(HNG_LOG_WARN);                          /* LOG_LEVEL filtresi */
    log_olay(LOG_SRC_SISTEM, HNG_LOG_INFO, EVT_BOOT, NULL, 0U);
    TEST_ASSERT_EQUAL_UINT32(0U, log_host_bekleyen());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_kayit_ve_crc);
    RUN_TEST(test_arg_paketleme);
    RUN_TEST(test_ilk_acilis_ve_halka);
    RUN_TEST(test_fault_sonrasi_koruma_ve_dokum);
    RUN_TEST(test_bozuk_baslik);
    RUN_TEST(test_log_record_yuku);
    RUN_TEST(test_sel_kayip_ve_seq);
    return UNITY_END();
}
