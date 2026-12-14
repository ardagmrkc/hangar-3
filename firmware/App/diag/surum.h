/*
 * surum.h - BUILD_HASH (F5)
 *
 * HNG_BUILD_HASH, IAR'in derleme oncesi adiminin urettigi build_info.h'den
 * gelir (git rev-parse --short=8 HEAD). Dosya yoksa (PC testleri, ilk
 * derleme) 0. Input register 20-21'de yayinlanir; GUI ayni degeri ELF'teki
 * hng_build_hash sembolunden okuyup karsilastirir (yanlis ELF uyarisi).
 */
#ifndef SURUM_H
#define SURUM_H

#if defined(__has_include)
#if __has_include("build_info.h")
#include "build_info.h"
#endif
#endif

#ifndef HNG_BUILD_HASH
#define HNG_BUILD_HASH  0UL
#endif

#endif /* SURUM_H */
