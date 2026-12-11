/*
 * yol.h - hucre grafi uzerinde BFS yol planlama
 *
 * Kaynak: tasarim dokumani "Hareket modeli": yol planlama hucre grafi
 * uzerinde BFS ile yapilir; grafta en fazla 3 x 36 hucre ve koridor
 * dugumleri vardir, bu yuzden en kotu durum suresi sinirlidir.
 *
 * Dugumler:
 *   0 .. 107    depo hucreleri: depo * 36 + satir * 6 + sutun
 *               merkez x = depo * 40000 + 2000 + sutun * 4000,
 *               merkez y = 2000 + satir * 4000
 *   108 .. 133  transfer koridoru (y = -4000): x = 2000 + i * 4000, i = 0..25
 * Kenarlar: depo icinde 4 komsu; her deponun 0. satiri ayni x'teki koridor
 * dugumune; koridor dugumleri kendi aralarinda zincir.
 *
 * Engeller (F4: rezervasyon tablosu, raflar) dugum basina bir baytla verilir;
 * F3'te engel yoktur (NULL).
 */
#ifndef YOL_H
#define YOL_H

#include <stdint.h>
#include "robot.h"

#define YOL_HUCRE_SAYISI        (HNG_DEPO_SAYISI * HNG_IZGARA_KENAR * HNG_IZGARA_KENAR)   /* 108 */
#define YOL_KORIDOR_SAYISI      26U
#define YOL_DUGUM_SAYISI        (YOL_HUCRE_SAYISI + YOL_KORIDOR_SAYISI)                  /* 134 */
#define YOL_GECERSIZ            0xFFU

/* Depo hucresinin dugum numarasi; gecersiz giriste YOL_GECERSIZ. */
uint8_t yol_hucre(uint8_t depo, uint8_t satir, uint8_t sutun);

/* Dugumun merkezi (z = 0). Gecersiz dugumde (0, 0, 0). */
pos_t yol_dugum_konumu(uint8_t dugum);

/* Konumun icinde bulundugu hucre ya da koridor dugumu (z dikkate alinmaz).
 * Depolarin ve koridorun disindaysa YOL_GECERSIZ. */
uint8_t yol_konumdan_dugum(pos_t p);

/* Dugumun deposu; koridor dugumu icin HNG_DEPO_SAYISI. */
uint8_t yol_dugum_deposu(uint8_t dugum);

/* bas'tan son'a en kisa yol (BFS). yol[0] = bas, yol[n-1] = son.
 * Dondurur: yoldaki dugum sayisi n (bas == son ise 1), yol yoksa 0.
 * engel: NULL ya da YOL_DUGUM_SAYISI baytlik dizi; engel[d] != 0 olan
 * dugumden gecilmez (bas haric). Komsu sirasi sabittir (+x, -x, +y, -y,
 * koridor), bu yuzden ayni girdiye her zaman ayni yol doner. */
uint8_t yol_bul(uint8_t bas, uint8_t son, const uint8_t *engel,
                uint8_t yol[YOL_DUGUM_SAYISI]);

#endif /* YOL_H */
