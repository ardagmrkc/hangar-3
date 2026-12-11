/*
 * test_crc16.c - CRC-16/CCITT-FALSE birim testleri (proto modulu)
 *
 * Dokumandaki kabul kriteri: "123456789" -> 0x29B1.
 */
#include <string.h>

#include "unity.h"
#include "crc16.h"

static const uint8_t kontrol_verisi[9] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };

void setUp(void) {}
void tearDown(void) {}

/* Tablosuz, bit bit referans hesap: tablonun dogrulugunu bundan bagimsiz
 * olarak denetlemek icin. */
static uint16_t crc16_bit_bit(const uint8_t *veri, size_t uzunluk)
{
    uint16_t crc = 0xFFFFU;
    size_t i;
    unsigned int b;

    for (i = 0U; i < uzunluk; i++)
    {
        crc = (uint16_t)(crc ^ (uint16_t)((uint16_t)veri[i] << 8U));
        for (b = 0U; b < 8U; b++)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = (uint16_t)((uint16_t)(crc << 1U) ^ 0x1021U);
            }
            else
            {
                crc = (uint16_t)(crc << 1U);
            }
        }
    }
    return crc;
}

static void test_kontrol_degeri_29B1(void)
{
    TEST_ASSERT_EQUAL_HEX16(0x29B1U, crc16_ccitt(kontrol_verisi, sizeof(kontrol_verisi)));
}

static void test_bos_veri_baslangic_degerini_dondurur(void)
{
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, crc16_ccitt(kontrol_verisi, 0U));
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, crc16_ccitt(NULL, 0U));
}

static void test_null_veri_crc_degistirmez(void)
{
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, crc16_ccitt(NULL, 5U));
    TEST_ASSERT_EQUAL_HEX16(0x1234U, crc16_ccitt_devam(0x1234U, NULL, 5U));
}

static void test_parcali_hesap_tek_parcayla_ayni(void)
{
    size_t bolme;

    for (bolme = 0U; bolme <= sizeof(kontrol_verisi); bolme++)
    {
        uint16_t crc = crc16_ccitt_devam((uint16_t)CRC16_BASLANGIC, kontrol_verisi, bolme);
        crc = crc16_ccitt_devam(crc, &kontrol_verisi[bolme], sizeof(kontrol_verisi) - bolme);
        TEST_ASSERT_EQUAL_HEX16(0x29B1U, crc);
    }
}

/* Tasarim dokumani: "Ornek otobus E-STOP'u (SEQ 42, payload 00 = global,
 * CRC hesaplanmis): A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34".
 * CRC, VER'den yukun sonuna kadar hesaplanir. */
static void test_dokumandaki_ornek_cercevenin_crc_si(void)
{
    static const uint8_t ver_den_yuke[] =
    {
        0x02U, 0x7FU, 0x01U, 0xFFU, 0x00U, 0x00U, 0x00U, 0x2AU, 0x00U, 0x01U, 0x00U
    };

    TEST_ASSERT_EQUAL_HEX16(0xEE34U, crc16_ccitt(ver_den_yuke, sizeof(ver_den_yuke)));
}

static void test_tablo_bit_bit_hesapla_ayni(void)
{
    uint8_t veri[300];
    uint32_t tohum = 12345U;
    size_t i;

    /* 256 tek baytlik girdinin her biri tablonun bir satirini dener. */
    for (i = 0U; i < 256U; i++)
    {
        uint8_t bayt = (uint8_t)i;
        TEST_ASSERT_EQUAL_HEX16(crc16_bit_bit(&bayt, 1U), crc16_ccitt(&bayt, 1U));
    }

    /* Sozde rastgele uzun veri (LCG, her calismada ayni). */
    for (i = 0U; i < sizeof(veri); i++)
    {
        tohum = (tohum * 1664525U) + 1013904223U;
        veri[i] = (uint8_t)(tohum >> 24U);
    }
    TEST_ASSERT_EQUAL_HEX16(crc16_bit_bit(veri, sizeof(veri)), crc16_ccitt(veri, sizeof(veri)));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_kontrol_degeri_29B1);
    RUN_TEST(test_bos_veri_baslangic_degerini_dondurur);
    RUN_TEST(test_null_veri_crc_degistirmez);
    RUN_TEST(test_parcali_hesap_tek_parcayla_ayni);
    RUN_TEST(test_dokumandaki_ornek_cercevenin_crc_si);
    RUN_TEST(test_tablo_bit_bit_hesapla_ayni);
    return UNITY_END();
}
