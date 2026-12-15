/*
 * hng_kripto_config.h - TF-PSA-Crypto yapilandirmasi (F7)
 *
 * Kutuphane degistirilmez; derleyiciye
 *   TF_PSA_CRYPTO_CONFIG_FILE="hng_kripto_config.h"
 * verilir ve bu dosya psa/crypto_config.h yerine okunur. Kart ve host
 * (testler, simulator) ayni dosyayi kullanir.
 *
 * Gerekenler (dokuman "Kriptolu haberlesme"):
 *  - AES-128-GCM: guvenli posta kutusu, telemetri GMAC,
 *  - HMAC-SHA-256: oturum anahtari icin HKDF (kripto.c, RFC 5869; PSA'nin
 *    kendi HKDF'si girdileri calloc ile kopyalar, kullanilmaz).
 *
 * Rastgele sayi: PSA cekirdeginin entropi toplayicisi her zaman calloc
 * ister. Bu projede PSA'dan rastgele sayi istenmez (nonce sayactan,
 * SESSION_ID dogrudan RNG'den), cekirdek yalnizca baslarken bir kez ister.
 * Bu yuzden MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG: kartta RNG birimi
 * (kripto_rng.c), host'ta isletim sistemi (tests/host/kripto_host.c).
 *
 * Bellek: anahtar yuvalari statik (MBEDTLS_PSA_STATIC_KEY_SLOTS), AES
 * tablolari flash'ta. Dokuman "scheduler basladiktan sonra malloc yok":
 * kutuphanenin calloc'u kripto_calloc'a baglidir; o da hic bellek vermez
 * ve sayar (g_kripto.calloc_red). Sayac sifir kalmali (testler denetler).
 */
#ifndef HNG_KRIPTO_CONFIG_H
#define HNG_KRIPTO_CONFIG_H

#define TF_PSA_CRYPTO_CONFIG_VERSION 0x01000000

/* ---- Algoritmalar ve anahtar tipleri */
#define PSA_WANT_ALG_GCM                        1
#define PSA_WANT_ALG_HMAC                       1
#define PSA_WANT_ALG_SHA_256                    1
#define PSA_WANT_KEY_TYPE_AES                   1
#define PSA_WANT_KEY_TYPE_HMAC                  1

/* ---- PSA cekirdegi */
#define MBEDTLS_PSA_CRYPTO_C
#define MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG
#define MBEDTLS_PSA_STATIC_KEY_SLOTS
#define MBEDTLS_PSA_KEY_SLOT_COUNT              4
#define MBEDTLS_PSA_ASSUME_EXCLUSIVE_BUFFERS

/* ---- Platform: calloc / free kripto.c'deki kancalara */
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_CALLOC_MACRO           kripto_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO             kripto_free

#include <stddef.h>
void *kripto_calloc(size_t adet, size_t boyut);
void kripto_free(void *p);

/* ---- Boyut / hiz */
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_BLOCK_CIPHER_NO_DECRYPT     /* GCM yalnizca AES sifreleme yonunu kullanir */

/* ---- IAR uyarilari (kutuphane degistirilmeden 0 uyari)
 *  - Pe1215: kutuphane __STDC_WANT_LIB_EXT1__ tanimli degilse 1 yapar; IAR
 *    DLib o zaman memset / memcpy'yi "deprecated" isaretler. Proje
 *    __STDC_WANT_LIB_EXT1__=0 tanimlar (IAR varsayilani; memset_s IAR'da
 *    kutuphanece zaten kullanilmaz, platform_util.c).
 *  - Pa217 [TPB-3967]: bit alani ile yanindaki uye ayni kapta; ayni
 *    yapiya iki gorevden es zamanli yazma olursa bilgi notu. PSA islem
 *    yapilari yigindadir ve KILIT_KRIPTO altinda kullanilir. Bu baslik
 *    yalnizca PSA'yi iceren dosyalara girer (kutuphane, kripto*.c).
 *  - Pe111: aes.c mbedtls_aes_get_implementation(), yazilim AES secilince
 *    son "return" erisilemez. */
#if defined(__IAR_SYSTEMS_ICC__)
#pragma diag_suppress=Pa217,Pe111
#endif

#endif /* HNG_KRIPTO_CONFIG_H */
