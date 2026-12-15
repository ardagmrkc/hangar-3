/*
 * oturum.h - guvenli oturum: SESSION_ID, oturum anahtari, nonce ve AAD (F7)
 *
 * Dokuman "Oturum ve nonce":
 *  1. Acilista MCU donanim RNG'den 64 bit SESSION_ID uretir (input 14-17,
 *     yuksek word once; bayt sirasi da buyuk uclu: id[0] = IN14'un ust
 *     bayti) ve SECURE_SESSION_READY'yi 1 yapar.
 *  2. Oturum anahtari = HKDF-SHA-256(IKM = PSK, tuz = SESSION_ID,
 *     bilgi = "HANGAR-3 oturum v1", 16 bayt). PSK trafikte dogrudan
 *     kullanilmaz; her acilista anahtar degisir.
 *  3. Nonce (12) = SESSION_ID'nin ilk 7 bayti + yon + 32 bit sayac (BE).
 *     Yon: 01 GUI->MCU, 02 MCU->GUI, 03 telemetri. Ayni anahtarla nonce
 *     tekrari GCM'yi kirar; yon bayti iki tarafin ayni sayacta ayni
 *     nonce'u uretmesini engeller.
 *  4. AAD = VER, DIR, CTR (4, BE), Unit ID, SESSION_ID (8): 15 bayt.
 *     Reboot yeni SESSION_ID uretir; eski yakalanmis mesajlarin etiketi
 *     tutmaz (HNG-SEC-02).
 *  5. Telemetri yalnizca dogrulanir (GMAC: duz metinsiz GCM): Wireshark'ta
 *     okunur kalir ama degistirilemez. Nonce = id[0..6] + 03 + telemetri
 *     sayaci (32 bit; cercevenin SEQ'i bu sayacin alt 16 biti, ust kismi
 *     alici tarafindan IN 2091-2092'den bulunur). AAD = cercevenin SYNC'ten
 *     CRC'nin sonuna kadarki butun baytlari (FLAGS.AUTH dahil); etiket
 *     cercevenin son 16 bayti (frame.h TAG alani).
 */
#ifndef OTURUM_H
#define OTURUM_H

#include <stdint.h>

#include "kripto.h"

#define OTURUM_ID_BOYU          8U
#define OTURUM_PSK_BOYU         16U
#define OTURUM_AAD_BOYU         15U
#define OTURUM_BILGI            "HANGAR-3 oturum v1"

#define OTURUM_VER              0x01U
#define OTURUM_YON_ISTEK        0x01U   /* GUI -> MCU (posta kutusu istegi) */
#define OTURUM_YON_YANIT        0x02U   /* MCU -> GUI (posta kutusu yaniti) */
#define OTURUM_YON_TELEMETRI    0x03U   /* MCU -> GUI (telemetri GMAC)      */

typedef struct
{
    uint8_t id[OTURUM_ID_BOYU];
    uint8_t hazir;                      /* SECURE_SESSION_READY */
} oturum_t;

/* Oturum anahtarini turetir ve kripto katmanina yukler (kripto_baslat
 * cagrilmis olmali). Basarisizsa hazir = 0 kalir. */
kripto_sonuc_t oturum_ac(oturum_t *o, const uint8_t id[OTURUM_ID_BOYU],
                         const uint8_t psk[OTURUM_PSK_BOYU]);

/* id[8] <-> input register 14-17 */
void oturum_id_reg(const uint8_t id[OTURUM_ID_BOYU], uint16_t reg[4]);

void oturum_nonce(const oturum_t *o, uint8_t yon, uint32_t sayac, uint8_t nonce[KRIPTO_NONCE_BOYU]);

void oturum_aad(const oturum_t *o, uint8_t yon, uint32_t sayac, uint8_t birim,
                uint8_t aad[OTURUM_AAD_BOYU]);

/* Telemetri GMAC: cerceve[0 .. boy-17] dogrulanir, etiket cerceve[boy-16 ..]
 * alanina yazilir. boy etiket dahil; 17 .. KRIPTO_AZAMI_AAD + 16. Oturum
 * hazir degilse KRIPTO_HATA (etiket alanina dokunulmaz). */
kripto_sonuc_t oturum_tlm_imzala(const oturum_t *o, uint32_t sayac, uint8_t *cerceve, uint32_t boy);

/* Ayni kuralla dogrular (testler; GUI ve Python ayni hesabi yapar). */
kripto_sonuc_t oturum_tlm_dogrula(const oturum_t *o, uint32_t sayac, const uint8_t *cerceve,
                                  uint32_t boy);

#endif /* OTURUM_H */
