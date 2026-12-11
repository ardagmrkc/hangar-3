/*
 * frame.h - HANGAR-3 cercevesini kodlama / cozme
 *
 * Cerceve duzeni hangar_types.h'de. Kurallar (tasarim dokumani, kodlama
 * kurallari):
 *  - Kablo uzerindeki tamsayilar big-endian olarak tek tek yazilir; struct
 *    dogrudan sokete yazilmaz.
 *  - Dinamik bellek yok. Cozme sifir kopyadir: yuk ve etiket isaretcileri
 *    alinan tamponun icini gosterir, tampon yasadikca gecerlidir.
 *  - Her UDP datagrami tam bir cercevedir: cozulen tamponun boyu, basliktaki
 *    LEN ve AUTH bayragindan hesaplanan boya birebir esit olmalidir.
 */
#ifndef FRAME_H
#define FRAME_H

#include <stddef.h>
#include <stdint.h>
#include "hangar_types.h"

typedef enum
{
    CERCEVE_TAMAM = 0,
    CERCEVE_HATA_PARAMETRE,     /* NULL isaretci, AUTH var ama etiket yok */
    CERCEVE_HATA_KISA,          /* baslik + CRC'ye yetmeyen tampon */
    CERCEVE_HATA_SYNC,          /* ilk iki bayt A5 5A degil */
    CERCEVE_HATA_SURUM,         /* VER desteklenmiyor */
    CERCEVE_HATA_UZUNLUK,       /* LEN sinir disi ya da tampon boyuyla celisiyor */
    CERCEVE_HATA_CRC,           /* CRC tutmuyor */
    CERCEVE_HATA_YER            /* kodlama: cikis tamponu yetmiyor */
} cerceve_sonuc_t;

typedef struct
{
    uint8_t         tip;        /* TYPE, HNG_TIP_* */
    uint8_t         kaynak;     /* SRC */
    uint8_t         hedef;      /* DST */
    uint8_t         bayraklar;  /* FLAGS, HNG_BAYRAK_* */
    uint16_t        sira;       /* SEQ */
    uint16_t        yuk_boyu;   /* LEN, 0 .. HNG_AZAMI_YUK */
    const uint8_t  *yuk;        /* yuk_boyu bayt; yuk_boyu 0 ise NULL olabilir */
    const uint8_t  *etiket;     /* HNG_ETIKET_BOYU bayt; AUTH yoksa NULL */
} hng_cerceve_t;

/* Cercevenin kablodaki toplam boyu (SYNC'ten etiketin sonuna kadar). */
size_t cerceve_boyu(uint16_t yuk_boyu, uint8_t bayraklar);

/* c'yi cikis tamponuna yazar. Basarida *yazilan = cerceve boyu.
 * VER her zaman HNG_SURUM, RSV her zaman 0 yazilir; CRC burada hesaplanir.
 * AUTH bayragi varsa c->etiket'teki 16 bayt CRC'den sonra eklenir (etiketin
 * kendisi F7'de crypto katmaninda uretilir). */
cerceve_sonuc_t cerceve_kodla(const hng_cerceve_t *c,
                              uint8_t *cikis, size_t cikis_boyu,
                              size_t *yazilan);

/* Bir UDP datagramini cozer. Sirayla SYNC, VER, LEN ve CRC denetlenir;
 * ilk hatada durur ve *c'ye dokunmaz. */
cerceve_sonuc_t cerceve_coz(const uint8_t *tampon, size_t boy,
                            hng_cerceve_t *c);

/* ---- Big-endian yardimcilari (yuk kodlayicilari da kullanir) ----------- */
static inline void be16_yaz(uint8_t *p, uint16_t deger)
{
    p[0] = (uint8_t)(deger >> 8U);
    p[1] = (uint8_t)(deger & 0xFFU);
}

static inline uint16_t be16_oku(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8U) | (uint16_t)p[1]);
}

static inline void be32_yaz(uint8_t *p, uint32_t deger)
{
    p[0] = (uint8_t)(deger >> 24U);
    p[1] = (uint8_t)((deger >> 16U) & 0xFFU);
    p[2] = (uint8_t)((deger >> 8U) & 0xFFU);
    p[3] = (uint8_t)(deger & 0xFFU);
}

static inline uint32_t be32_oku(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24U) | ((uint32_t)p[1] << 16U) |
           ((uint32_t)p[2] << 8U)  |  (uint32_t)p[3];
}

#endif /* FRAME_H */
