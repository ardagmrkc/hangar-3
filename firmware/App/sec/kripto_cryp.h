/*
 * kripto_cryp.h - kripto katmaninin platforma ozgu kancalari (F7)
 *
 * Kartta firmware/App/sec/kripto_cryp.c: H753 CRYP birimiyle register
 * seviyesinde AES-128-GCM, DWT CYCCNT dongu sayaci ve L1 onbellek
 * bosaltma. PC'de (host testleri, simulator) tests/host/kripto_cryp_host.c:
 * CRYP ve dongu sayaci yoktur, kripto.c yazilim arka ucunda kalir ve olcum
 * yapmaz. Yalnizca kripto.c kullanir; KILIT_KRIPTO cagirandadir.
 */
#ifndef KRIPTO_CRYP_H
#define KRIPTO_CRYP_H

#include <stdint.h>

#include "kripto.h"

/* CRYP biriminin saatini acar ve birimi resetler: 1 = birim var. */
uint32_t cryp_hazirla(void);

/* Islemci revizyonu (DBGMCU_IDCODE REV_ID; 0x1003 Y, 0x2003 V), PC'de 0. */
uint32_t cryp_revizyon(void);

/* Tek cagrida AES-128-GCM: sifrele = 1 sifreleme, 0 cozme. cikis[0..n-1]
 * yazilir (cozmede etiket denetlenmeden: denetim cagiranin isidir) ve
 * etiket hesaplanir. n <= KRIPTO_AZAMI_VERI, aad_n <= KRIPTO_AZAMI_AAD.
 * Birim yoksa ya da zaman asimi olursa KRIPTO_HATA. */
kripto_sonuc_t cryp_gcm(uint32_t sifrele, const uint8_t anahtar[KRIPTO_ANAHTAR_BOYU],
                        const uint8_t nonce[KRIPTO_NONCE_BOYU],
                        const uint8_t *aad, uint32_t aad_n,
                        const uint8_t *giris, uint32_t n,
                        uint8_t *cikis, uint8_t etiket[KRIPTO_ETIKET_BOYU]);

/* Dongu sayaci: dongu_ac 1 donerse dongu() islemci saati sayar, mhz o
 * saatin frekansidir. */
uint32_t kripto_dongu_ac(void);
uint32_t kripto_dongu(void);
uint32_t kripto_dongu_mhz(void);

/* Soguk olcum icin L1 veri (temizleyerek) ve komut onbelleklerini bosaltir. */
void kripto_onbellek_bosalt(void);

#endif /* KRIPTO_CRYP_H */
