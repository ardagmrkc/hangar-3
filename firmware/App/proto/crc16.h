/*
 * crc16.h - HANGAR-3 cercevelerinin CRC'si
 *
 * CRC-16/CCITT-FALSE: polinom 0x1021, baslangic 0xFFFF, giris/cikis
 * yansitma yok, son XOR yok. Kontrol degeri: "123456789" -> 0x29B1.
 * Cercevede VER'den yukun sonuna kadar hesaplanir ve big-endian yazilir
 * (bkz. frame.h).
 *
 * Donanimdan bagimsizdir; ayni kod hem kartta hem PC'deki host testlerinde
 * derlenir. Tablo flash'ta durur (512 bayt), bayt basina sabit sure.
 */
#ifndef CRC16_H
#define CRC16_H

#include <stddef.h>
#include <stdint.h>

#define CRC16_BASLANGIC     0xFFFFU

/* Tek parca veri icin CRC. uzunluk 0 ise veri NULL olabilir. */
uint16_t crc16_ccitt(const uint8_t *veri, size_t uzunluk);

/* Parca parca hesap: ilk cagrida crc = CRC16_BASLANGIC verilir, her cagri
 * oncekinin sonucuyla devam eder. Sonuc tek parca hesapla aynidir. */
uint16_t crc16_ccitt_devam(uint16_t crc, const uint8_t *veri, size_t uzunluk);

#endif /* CRC16_H */
