/*
 * dispatcher_gorevi.h - Dispatcher gorevi (oncelik 5, yigin 768 kelime)
 *
 * Tasarim dokumani "Gorev tasarimi": Dispatcher 50 ms periyotla calisir,
 * komutlari CmdQueue'dan (16 x 64 B) alir. Her periyotta filonun anlik
 * kopyasiyla dispatcher_adim() cagrilir (karar agaci, atama, is takibi;
 * bkz. dispatcher.h). Komut gelirse periyot beklenmeden islenir; periyot
 * kaymaz (bir sonraki 50 ms sinirina kalan sure beklenir).
 *
 * Komutlar ModbusSrv'den gelir (ORDER_NEW, kabloya cikmaz):
 *   yuk: komut (DSP_KOMUT_*), sku, km (16 bit, big-endian).
 * Sonuc dispatcher ozetinde gorunur (LAST_CMD_RESULT, CMD_COUNT).
 *
 * Filo yeniden uretilirken (RNG_SEED) gorev bir sonraki periyot basinda
 * durakta bekler (filo.h, filo_durakta_mi); dunya sifirlandiktan sonra
 * kendi durumunu (sayaclar) yeni tohumla bastan kurar.
 */
#ifndef DISPATCHER_GOREVI_H
#define DISPATCHER_GOREVI_H

#include <stdint.h>

#define DSP_KOMUT_KUYRUK_DERINLIGI  16U

/* Debugger'da (Live Watch) izlemek icin. Yalnizca Dispatcher gorevi yazar. */
typedef struct
{
    uint32_t tur;           /* dispatcher_adim cagrisi             */
    uint32_t komut;         /* CmdQueue'dan alinan komut           */
    uint32_t gecikme;       /* periyot siniri kacirildi            */
    uint32_t durak;         /* filo yenilenirken beklenen periyot  */
    uint32_t en_uzun_tur_ms;    /* tek turun en uzun suresi (tick = 1 ms) */
    uint32_t en_az_yigin;   /* kelime                              */
} dsp_gorev_sayac_t;

extern dsp_gorev_sayac_t g_dsp_gorev;

/* CmdQueue'yu ve gorevi statik olusturur; main'den, filo_baslat'tan
 * sonra, zamanlayicidan once. */
void dispatcher_gorevi_init(void);

/* ModbusSrv: komutu CmdQueue'ya koyar (bloklamaz).
 * Dondurur: 1 kondu, 0 kuyruk dolu. */
uint32_t dispatcher_komut_gonder(uint8_t komut, uint8_t sku, uint16_t km);

#endif /* DISPATCHER_GOREVI_H */
