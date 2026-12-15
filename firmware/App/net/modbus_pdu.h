/*
 * modbus_pdu.h - Modbus TCP cerceveleme ve istek isleme
 *
 * Modbus Application Protocol v1.1b3 ve Modbus Messaging on TCP/IP v1.0b.
 * ADU = MBAP basligi (7 bayt) + PDU (en fazla 253 bayt):
 *   0-1 transaction id   istemci verir, cevapta aynen doner
 *   2-3 protocol id      0 olmak zorunda
 *   4-5 length           unit id + PDU bayt sayisi
 *   6   unit id          HANGAR-3: 1
 *   7   fonksiyon kodu
 *
 * Modul soket bilmez: TCP akisindan tam ADU'yu ayirir ve cevabi uretir.
 * Desteklenen fonksiyonlar (ICD): FC01, FC02, FC03, FC04, FC05, FC06, FC16.
 */
#ifndef MODBUS_PDU_H
#define MODBUS_PDU_H

#include <stdint.h>
#include <stddef.h>
#include "regmap.h"
#include "posta_kutusu.h"

#define MB_TCP_PORT             502U
#define MB_UNIT_ID              1U

#define MB_MBAP_BOYU            7U
#define MB_PDU_AZAMI            253U
#define MB_ADU_AZAMI            (MB_MBAP_BOYU + MB_PDU_AZAMI)   /* 260 */

#define MB_FC_READ_COILS        0x01U
#define MB_FC_READ_DISCRETE     0x02U
#define MB_FC_READ_HOLDING      0x03U
#define MB_FC_READ_INPUT        0x04U
#define MB_FC_WRITE_COIL        0x05U
#define MB_FC_WRITE_REGISTER    0x06U
#define MB_FC_WRITE_REGISTERS   0x10U

/* Spesifikasyondaki adet sinirlari */
#define MB_BIT_OKUMA_AZAMI      2000U
#define MB_REG_OKUMA_AZAMI      125U
#define MB_REG_YAZMA_AZAMI      123U

/* Exception kodlari */
#define MB_HATA_FONKSIYON       0x01U   /* ILLEGAL FUNCTION                 */
#define MB_HATA_ADRES           0x02U   /* ILLEGAL DATA ADDRESS             */
#define MB_HATA_DEGER           0x03U   /* ILLEGAL DATA VALUE               */
#define MB_HATA_MESGUL          0x06U   /* SLAVE DEVICE BUSY (hiz siniri)   */
#define MB_HATA_HEDEF_YOK       0x0BU   /* GATEWAY TARGET FAILED TO RESPOND */

typedef enum
{
    MB_ADU_EKSIK = 0,   /* daha fazla bayt gerekli          */
    MB_ADU_TAM,         /* tamponun basinda tam bir ADU var */
    MB_ADU_GECERSIZ     /* cerceve bozuk: baglanti kapatilmali */
} mb_adu_t;

typedef struct
{
    const regmap_goruntu_t *goruntu;
    regmap_ayarlar_t       *ayarlar;
    /* F7: HR 1000'den baslayan FC16 buraya gider (NULL: exception 02).
     * POSTA_BICIM / ETIKET / REPLAY / OTURUM_YOK exception 03 doner. */
    posta_kutusu_t         *posta;
} modbus_baglam_t;

/* TCP akisinin basinda tam bir ADU var mi? MB_ADU_TAM ise *adu_boyu
 * yazilir. Protocol id 0 degilse veya length 2..254 disindaysa gecersiz. */
mb_adu_t modbus_adu_bul(const uint8_t *tampon, size_t mevcut, size_t *adu_boyu);

/* modbus_adu_bul'un ayirdigi tam bir ADU'yu isler, cevabi 'cevap'a yazar
 * ve cevap boyunu dondurur (0: cevap yok, ADU gecersiz). mesgul != 0 ise
 * (giris hiz siniri asildi) istek islenmez, exception 06 doner. */
size_t modbus_isle(const uint8_t *istek, size_t istek_boyu, uint8_t cevap[MB_ADU_AZAMI],
                   const modbus_baglam_t *baglam, int mesgul);

#endif /* MODBUS_PDU_H */
