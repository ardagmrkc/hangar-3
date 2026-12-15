/*
 * kripto_host.c - TF-PSA-Crypto rastgele sayi kaynagi, PC (host testleri
 *                 ve simulator). Kartta firmware/App/sec/kripto_rng.c (RNG
 *                 birimi). Bkz. hng_kripto_config.h
 *                 (MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG).
 *
 * Windows'ta rand_s (isletim sisteminin CSPRNG'si), digerlerinde
 * /dev/urandom.
 */
#if defined(_WIN32)
#define _CRT_RAND_S
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psa/crypto.h"

psa_status_t mbedtls_psa_external_get_random(mbedtls_psa_external_random_context_t *context,
                                             uint8_t *output, size_t output_size,
                                             size_t *output_length)
{
    psa_status_t sonuc = PSA_SUCCESS;

    (void)context;
#if defined(_WIN32)
    {
        size_t i = 0U;

        while ((i < output_size) && (sonuc == PSA_SUCCESS))
        {
            unsigned int sayi = 0U;
            size_t const n = ((output_size - i) < sizeof(sayi)) ? (output_size - i) : sizeof(sayi);

            if (rand_s(&sayi) != 0)
            {
                sonuc = PSA_ERROR_INSUFFICIENT_ENTROPY;
            }
            else
            {
                (void)memcpy(&output[i], &sayi, n);
                i += n;
            }
        }
    }
#else
    {
        FILE *f = fopen("/dev/urandom", "rb");

        if ((f == NULL) || (fread(output, 1U, output_size, f) != output_size))
        {
            sonuc = PSA_ERROR_INSUFFICIENT_ENTROPY;
        }
        if (f != NULL)
        {
            (void)fclose(f);
        }
    }
#endif
    *output_length = (sonuc == PSA_SUCCESS) ? output_size : 0U;
    return sonuc;
}
