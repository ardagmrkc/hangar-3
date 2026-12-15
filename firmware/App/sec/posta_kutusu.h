/*
 * posta_kutusu.h - guvenli posta kutusu (F7, HNG-SEC-01/02)
 *
 * Cerceve (istek HR 1000-1070, yanit IN 2000-2071; register'larda buyuk
 * uclu paketli, ilk register bayt cinsinden boy):
 *
 *   VER(1)=01  DIR(1)  CTR(4, BE)  SIFRELI(N <= 118)  ETIKET(16)
 *
 * SIFRELI = AES-128-GCM(HANGAR TYPE + yuk). AAD = VER, DIR, CTR, Unit ID,
 * SESSION_ID (oturum.h). Istek DIR 01, yanit DIR 02 ve istegin sayaci.
 *
 * Isleme sirasi (dokuman: "Etiket dogrulanmadan duz metne gore hicbir islem
 * yapilmaz"):
 *  1. boy / VER / DIR denetimi                -> POSTA_BICIM
 *  2. etiket                                   -> POSTA_ETIKET (SEC_TAG_FAIL)
 *  3. CTR <= son kabul edilen sayac            -> POSTA_REPLAY (SEC_REPLAY)
 *  4. sayac kabul edilir; tip ve yuk cozulur, korumali register'lar
 *     regmap_guvenli_yaz ile yazilir (yurutme ModbusSrv'nin olagan yolu).
 *  5. yanit: ACK(80) + istek tipi + POSTA_* sonucu, istegin sayaciyla
 *     DIR 02 olarak muhurlenir.
 * 1-3'te dogrulanmis yanit uretilemez (sayac saldirganin elinde: yanit
 * nonce'u tekrar edebilirdi); FC16 exception 03 doner, yanit blogu
 * degismez. 4'te komut reddedilse de (tip, deger, izin) FC16 basarili
 * doner, NACK dogrulanmis yanittadir.
 *
 * Komutlar (istek duz metni, buyuk uclu):
 *   7F ESTOP          islem u8 (0 kaldir = ESTOP_RELEASE, 1 kur)
 *   40 MODE_SET       depo u8, mod u8
 *   41 CAPS_OVERRIDE  robot u8, maske u16
 *   10 ORDER_NEW      komut u8 (1 siparis, 2 urun getir), sku u8, km u16
 *   A0 SISTEM         komut u8 (1 BLACKBOX_DUMP, 5 FAULT_INJECT,
 *                     6 ROBOT_ARIZA), arg1 u16, arg2 u16
 *   A1 FILO_URET      tohum u32 (0: donanim RNG)
 * FAULT_INJECT (enjeksiyon_izinli), FILO_URET (filo_uretimi_izinli) ve
 * ROBOT_ARIZA (robot_ariza_izinli) yalnizca debug derlemesinde ve
 * simulatorde; degilse POSTA_IZIN.
 * MOVE_PKG (30) bu uygulamada robotun urun al / birak bildirimidir; GUI'nin
 * "urun getir" istegi ORDER_NEW komut 2 ile gider.
 */
#ifndef POSTA_KUTUSU_H
#define POSTA_KUTUSU_H

#include <stdint.h>

#include "oturum.h"
#include "regmap.h"

#define POSTA_BASLIK_BOYU       6U      /* VER, DIR, CTR */
#define POSTA_DUZ_AZAMI         118U
#define POSTA_CERCEVE_AZAMI     (POSTA_BASLIK_BOYU + POSTA_DUZ_AZAMI + KRIPTO_ETIKET_BOYU)  /* 140 */
#define POSTA_CERCEVE_ASGARI    (POSTA_BASLIK_BOYU + 1U + KRIPTO_ETIKET_BOYU)               /* 23  */
#define POSTA_YANIT_DUZ_BOYU    3U      /* ACK, istek tipi, sonuc */

/* Sonuc kodlari (yanitin ucuncu bayti ve REG_GS_SON_SONUC) */
typedef enum
{
    POSTA_TAMAM       = 0,  /* komut kabul edildi, yurutmeye verildi      */
    POSTA_TIP         = 1,  /* bilinmeyen / izin verilmeyen tip           */
    POSTA_DEGER       = 2,  /* yuk boyu ya da deger gecersiz              */
    POSTA_IZIN        = 3,  /* debug komutu bu derlemede kapali           */
    /* dogrulanmis yanit uretilmez, FC16 exception 03: */
    POSTA_BICIM       = 4,
    POSTA_ETIKET      = 5,
    POSTA_REPLAY      = 6,
    POSTA_OTURUM_YOK  = 7
} posta_sonuc_t;

typedef struct
{
    oturum_t oturum;
    uint32_t son_sayac;         /* son kabul edilen istek sayaci (0: yok) */
    uint32_t kabul;
    uint32_t etiket_hatasi;
    uint32_t replay;
    uint32_t bicim;
    uint8_t  son_sonuc;         /* posta_sonuc_t */
    uint8_t  son_tip;
    uint16_t yanit_boyu;        /* bayt; 0: henuz yanit yok */
    uint8_t  yanit[POSTA_CERCEVE_AZAMI];
    /* Cagiranin log'a yazacagi olay (EVT_SEC_TAG_FAIL / EVT_SEC_REPLAY);
     * yazinca 0 yapar. olay_sayac: reddedilen istegin sayaci. */
    uint16_t olay;
    uint32_t olay_sayac;
} posta_kutusu_t;

/* Sayaclar sifirlanir ve oturum acilir (oturum_ac). */
kripto_sonuc_t posta_baslat(posta_kutusu_t *p, const uint8_t oturum_id[OTURUM_ID_BOYU],
                            const uint8_t psk[OTURUM_PSK_BOYU]);

/* HR 1000'den baslayan FC16 yazimi: regs[0] boy, regs[1..] cerceve.
 * birim: istegin MBAP Unit ID'si (AAD). a: komutun yazilacagi ayarlar. */
posta_sonuc_t posta_isle(posta_kutusu_t *p, regmap_ayarlar_t *a, uint8_t birim,
                         const uint16_t *regs, uint16_t adet);

/* Yanit (2000-2071) ve sayac (2080-2095) bloklarini kodlar.
 * tlm_sayac: NetTx'in sonraki telemetri sayaci (SEQ'in ust kismini bulmak
 * icin; oturum.h madde 5); arka_uc: kripto_arka_uc(). */
void posta_kodla(const posta_kutusu_t *p, uint32_t tlm_sayac, uint16_t arka_uc,
                 uint16_t yanit[REG_IN_SECURE_RESP_BOYU], uint16_t sayac[REG_IN_SECURE_STAT_BOYU]);

#endif /* POSTA_KUTUSU_H */
