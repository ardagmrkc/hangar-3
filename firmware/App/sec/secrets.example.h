/*
 * secrets.example.h - ornek on paylasimli anahtar (F7)
 *
 * Gercek anahtar secrets.h'dedir; .gitignore'dadir ve repoya girmez.
 * Kurulum: bu dosyayi secrets.h adiyla kopyalayin ve HNG_PSK'yi rastgele
 * 16 baytla degistirin, ornegin:
 *   python -c "import secrets; print(', '.join(f'0x{b:02X}' for b in secrets.token_bytes(16)))"
 * GUI ve Python araclari anahtari ayni secrets.h'den okur.
 *
 * Bu ornek anahtar herkese aciktir: yalnizca secrets.h olmayan host
 * derlemesinde (CI) kullanilir; kart derlemesi secrets.h ister.
 *
 * Durust sinir (dokuman "Anahtar yonetimi"): RDP Level 0'da anahtar SWD
 * uzerinden okunabilir; gercek cozum secure element'tir (STSAFE, ATECC608).
 */
#ifndef HNG_SECRETS_H
#define HNG_SECRETS_H

#define HNG_PSK { 0x48, 0x41, 0x4E, 0x47, 0x41, 0x52, 0x2D, 0x33, \
                  0x2D, 0x4F, 0x52, 0x4E, 0x45, 0x4B, 0x2D, 0x31 }

#endif /* HNG_SECRETS_H */
