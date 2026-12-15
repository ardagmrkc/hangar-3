/*
 * telemetri.h - TELEMETRY cercevesi (UDP 5001, 10 Hz)
 *
 * Tasarim dokumani: "16 robotun telemetrisi 416 bayt tutar ve tek bir UDP
 * paketine sigar (sinir 1472 bayt)"; TELEMETRY (0x02) robot basina 26 bayt.
 * Dokuman 26 baytin alanlarini vermez; duzen burada sabitlenir (docs/icd.md,
 * GUI Hangar.Core ve wireshark/hangar.lua ayni duzeni kullanir).
 *
 * Robot kaydi (26 bayt, big-endian):
 *   +0  1  id            +14 2  vx (int16, mm/s)
 *   +1  1  durum         +16 2  vy
 *   +2  4  x (int32, mm) +18 2  vz
 *   +6  4  y             +20 1  batarya %
 *   +10 4  z             +21 1  ariza kodu
 *                        +22 2  job_id
 *                        +24 2  job_epoch
 * Cerceve: TYPE 0x02, SRC 01 (STM32 cekirdek), DST 00 (PC), yuk =
 * robot_sayisi x 26 bayt, id sirasiyla. F7: FLAGS.AUTH = 1 ve CRC'den sonra
 * 16 bayt GMAC etiketi (oturum_tlm_imzala; kodlayici yeri sifirla ayirir).
 */
#ifndef TELEMETRI_H
#define TELEMETRI_H

#include <stddef.h>
#include <stdint.h>
#include "frame.h"
#include "robot.h"

#define TLM_ROBOT_BOYU      26U
#define TLM_CERCEVE_AZAMI   (HNG_BASLIK_BOYU + (HNG_AZAMI_ROBOT * TLM_ROBOT_BOYU) + HNG_CRC_BOYU + \
                             HNG_ETIKET_BOYU)   /* 446 */

void tlm_robot_kodla(const robot_t *r, uint8_t cikis[TLM_ROBOT_BOYU]);

/* Kodlanan alanlari r'ye yazar; kayitta olmayan alanlar (tip, depo, caps,
 * last_hb_us) degismez. */
void tlm_robot_coz(const uint8_t giris[TLM_ROBOT_BOYU], robot_t *r);

/* robotlar[0 .. adet-1] icin TELEMETRY cercevesi. adet 1..16. imzali != 0:
 * FLAGS.AUTH ve sonda 16 bayt sifir (etiket yeri; oturum_tlm_imzala doldurur). */
cerceve_sonuc_t tlm_cerceve_kodla(const robot_t *robotlar, uint8_t adet, uint16_t sira, uint8_t imzali,
                                  uint8_t *cikis, size_t cikis_boyu, size_t *yazilan);

#endif /* TELEMETRI_H */
