/*
 * anahtar.h - on paylasimli anahtarin (PSK) kaynagi (F7)
 *
 * Kart ve yerel host derlemesi secrets.h'yi (.gitignore) kullanir. secrets.h
 * olmayan host derlemesi (CI) HNG_ORNEK_ANAHTAR ile herkese acik ornek
 * anahtari alir (tests/host/CMakeLists.txt uyarir). Kart derlemesinde
 * secrets.h yoksa derleme durur: gercek anahtar olmadan kart yazilimi
 * uretilmez.
 */
#ifndef ANAHTAR_H
#define ANAHTAR_H

#if defined(HNG_ORNEK_ANAHTAR)
#include "secrets.example.h"
#else
#include "secrets.h"
#endif

#endif /* ANAHTAR_H */
