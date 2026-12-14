/*
 * log_kayit.c - Olay kayitlari ve kara kutu (bkz. log_kayit.h)
 */
#include "log_kayit.h"
#include "crc16.h"
#include "fault_kayit.h"

#include <string.h>

#define KAYIT_CRC_BOYU      ((size_t)offsetof(log_rec_t, crc16))
#define BASLIK_CRC_BOYU     ((size_t)offsetof(bb_halka_t, baslik_crc))

void log_arg16(uint8_t *a, uint32_t ofs, uint16_t deger)
{
    if ((a != NULL) && ((ofs + 2U) <= LOG_ARG_BOYU))
    {
        a[ofs] = (uint8_t)(deger & 0xFFU);
        a[ofs + 1U] = (uint8_t)(deger >> 8U);
    }
}

void log_arg32(uint8_t *a, uint32_t ofs, uint32_t deger)
{
    if ((a != NULL) && ((ofs + 4U) <= LOG_ARG_BOYU))
    {
        log_arg16(a, ofs, (uint16_t)(deger & 0xFFFFU));
        log_arg16(a, ofs + 2U, (uint16_t)(deger >> 16U));
    }
}

void log_kayit_doldur(log_rec_t *k, uint32_t ts_us, uint16_t seq, uint8_t src,
                      uint8_t level, uint16_t event, const void *arg, uint32_t arg_boy)
{
    if (k != NULL)
    {
        uint32_t const boy = (arg_boy > LOG_ARG_BOYU) ? LOG_ARG_BOYU : arg_boy;

        (void)memset(k, 0, sizeof(*k));
        k->ts_us = ts_us;
        k->seq = seq;
        k->src = src;
        k->level = level;
        k->event = event;
        if ((arg != NULL) && (boy > 0U))
        {
            (void)memcpy(k->args, arg, boy);
        }
        k->crc16 = crc16_ccitt((const uint8_t *)k, KAYIT_CRC_BOYU);
    }
}

uint32_t log_kayit_gecerli(const log_rec_t *k)
{
    return ((k != NULL) && (k->crc16 == crc16_ccitt((const uint8_t *)k, KAYIT_CRC_BOYU))) ? 1U : 0U;
}

static uint32_t baslik_crc(const bb_halka_t *h)
{
    return crc32_hesapla(h, BASLIK_CRC_BOYU);
}

static void baslik_muhurle(bb_halka_t *h)
{
    h->magic = BB_MAGIC;
    h->baslik_crc = baslik_crc(h);
}

static uint32_t halka_gecerli(const bb_halka_t *h)
{
    return ((h->magic == BB_MAGIC) && (h->baslik_crc == baslik_crc(h)) &&
            (h->bas < BB_KAYIT) && (h->adet <= BB_KAYIT) &&
            ((h->durum == BB_AKTIF) || (h->durum == BB_KORUNAN))) ? 1U : 0U;
}

static void halka_sifirla(bb_halka_t *h, uint32_t durum, uint32_t acilis)
{
    h->durum = durum;
    h->bas = 0U;
    h->adet = 0U;
    h->acilis = acilis;
    baslik_muhurle(h);
}

uint32_t bb_acilis(kara_kutu_t *kk, uint32_t acilis_sayisi)
{
    uint32_t aktif = BB_HALKA;
    uint32_t korunan = BB_HALKA;
    uint32_t i;
    uint32_t korunan_adet = 0U;

    for (i = 0U; i < BB_HALKA; i++)
    {
        bb_halka_t *const h = &kk->halka[i];

        if (halka_gecerli(h) == 0U)
        {
            h->magic = 0U;
            h->durum = BB_BOS;
        }
        else if ((h->durum == BB_AKTIF) && (aktif == BB_HALKA))
        {
            aktif = i;
        }
        else if ((h->durum == BB_KORUNAN) && (korunan == BB_HALKA))
        {
            korunan = i;
        }
        else
        {
            h->magic = 0U;          /* ikinci AKTIF / KORUNAN: tutarsiz */
            h->durum = BB_BOS;
        }
    }

    /* Son calismanin kayitlari (bos degilse) korunur; daha eski korunan gider. */
    if ((aktif != BB_HALKA) && (kk->halka[aktif].adet > 0U))
    {
        if (korunan != BB_HALKA)
        {
            kk->halka[korunan].magic = 0U;
            kk->halka[korunan].durum = BB_BOS;
        }
        kk->halka[aktif].durum = BB_KORUNAN;
        baslik_muhurle(&kk->halka[aktif]);
        korunan = aktif;
    }

    /* Korunan olmayan ilk halka yeni AKTIF. */
    for (i = 0U; i < BB_HALKA; i++)
    {
        if (i != korunan)
        {
            halka_sifirla(&kk->halka[i], BB_AKTIF, acilis_sayisi);
            break;
        }
    }

    if (korunan != BB_HALKA)
    {
        korunan_adet = kk->halka[korunan].adet;
    }
    return korunan_adet;
}

uint32_t bb_bul(const kara_kutu_t *kk, uint32_t durum)
{
    uint32_t bulunan = BB_HALKA;
    uint32_t i;

    for (i = 0U; (i < BB_HALKA) && (bulunan == BB_HALKA); i++)
    {
        if ((kk->halka[i].magic == BB_MAGIC) && (kk->halka[i].durum == durum))
        {
            bulunan = i;
        }
    }
    return bulunan;
}

void bb_ekle(kara_kutu_t *kk, const log_rec_t *k)
{
    uint32_t const i = bb_bul(kk, BB_AKTIF);

    if ((i < BB_HALKA) && (k != NULL))
    {
        bb_halka_t *const h = &kk->halka[i];

        h->kayit[h->bas] = *k;
        h->bas = (h->bas + 1U) % BB_KAYIT;
        if (h->adet < BB_KAYIT)
        {
            h->adet++;
        }
        baslik_muhurle(h);
    }
}

const log_rec_t *bb_kayit(const kara_kutu_t *kk, uint32_t halka, uint32_t i)
{
    const log_rec_t *k = NULL;

    if ((halka < BB_HALKA) && (i < kk->halka[halka].adet))
    {
        const bb_halka_t *const h = &kk->halka[halka];
        uint32_t const en_eski = (h->bas + BB_KAYIT - h->adet) % BB_KAYIT;

        k = &h->kayit[(en_eski + i) % BB_KAYIT];
    }
    return k;
}

void bb_korunani_birak(kara_kutu_t *kk)
{
    uint32_t const i = bb_bul(kk, BB_KORUNAN);

    if (i < BB_HALKA)
    {
        kk->halka[i].magic = 0U;
        kk->halka[i].durum = BB_BOS;
    }
}

size_t log_yuk_kodla(uint8_t bayrak, const log_rec_t *kayitlar, uint32_t adet,
                     uint8_t *yuk, size_t yuk_boyu)
{
    size_t const gereken = LOG_YUK_BASLIK + ((size_t)adet * sizeof(log_rec_t));
    size_t yazilan = 0U;

    if ((kayitlar != NULL) && (yuk != NULL) && (adet > 0U) && (adet <= LOG_CERCEVE_KAYIT) &&
        (yuk_boyu >= gereken))
    {
        yuk[0] = bayrak;
        yuk[1] = (uint8_t)adet;
        (void)memcpy(&yuk[LOG_YUK_BASLIK], kayitlar, (size_t)adet * sizeof(log_rec_t));
        yazilan = gereken;
    }
    return yazilan;
}
