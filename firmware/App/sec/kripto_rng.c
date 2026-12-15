/*
 * kripto_rng.c - TF-PSA-Crypto rastgele sayi kaynagi, kart (F7)
 *
 * hng_kripto_config.h: MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG. PSA cekirdegi
 * rastgele sayiyi yalnizca psa_generate_random / anahtar uretiminde ister;
 * bu projede bunlar kullanilmaz, kaynak yine de dogru olmalidir. Donanim
 * RNG'si (ag.c, HSI48; tohum / saat hatasi denetimiyle) 32 bitlik
 * sayilar verir. Host karsiligi tests/host/kripto_host.c.
 */
#include <string.h>

#include "FreeRTOS.h"
#include "FreeRTOS_IP.h"
#include "psa/crypto.h"

#define RNG_DENEME_SINIRI   8U      /* her 32 bit icin; hata temizlenip yeniden */

psa_status_t mbedtls_psa_external_get_random(mbedtls_psa_external_random_context_t *context,
                                             uint8_t *output, size_t output_size,
                                             size_t *output_length)
{
    psa_status_t sonuc = PSA_SUCCESS;
    size_t i = 0U;

    (void)context;
    while ((i < output_size) && (sonuc == PSA_SUCCESS))
    {
        uint32_t sayi = 0U;
        uint32_t deneme = 0U;
        BaseType_t tamam = pdFALSE;

        while ((tamam == pdFALSE) && (deneme < RNG_DENEME_SINIRI))
        {
            tamam = xApplicationGetRandomNumber(&sayi);
            deneme++;
        }
        if (tamam == pdFALSE)
        {
            sonuc = PSA_ERROR_INSUFFICIENT_ENTROPY;
        }
        else
        {
            size_t const n = ((output_size - i) < sizeof(sayi)) ? (output_size - i) : sizeof(sayi);

            (void)memcpy(&output[i], &sayi, n);
            i += n;
        }
    }
    *output_length = (sonuc == PSA_SUCCESS) ? output_size : 0U;
    return sonuc;
}
