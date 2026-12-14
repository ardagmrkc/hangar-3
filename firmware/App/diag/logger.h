/*
 * logger.h - Logger gorevi, LogQueue ve kara kutu (F5, firmware)
 *
 * Kaynak: tasarim dokumani "Veri kaydi ve kara kutu". Kayit bicimi ve kara
 * kutu halkalari log_kayit.h'de (saf C, PC'de test edilir).
 *
 *  - log_olay() (log_kayit.h): kaydi doldurur, LogQueue'ya (128 x 32 B)
 *    timeout 0 ile yazar; kuyruk doluysa LOG_DROPS artar, cagiran asla
 *    bloklanmaz. Gorev ve kesme baglaminda cagrilabilir. seq her olayda
 *    artar (dusen kayitta da): PC'deki bosluk kaybi gosterir.
 *  - Logger gorevi (oncelik 2, 512 kelime): her 100 ms'de LogQueue'dan en
 *    fazla 128 kaydi alir, DTCM'deki silinmeyen kara kutu halkasina
 *    (256 kayit) yazar; LOG_STREAM_ENABLE aciksa her 40 kayitta bir
 *    LOG_RECORD (0x90) cercevesi kurup NetTx ile 192.168.10.1:5003'e yollar.
 *    Yarim kalan parti en gec 1 s sonra gonderilir.
 *  - Kara kutu: acilista gecerli halka (onceki calismanin son 256 kaydi)
 *    silinmez, KORUNAN olur; GUI BLACKBOX_DUMP isteyene kadar saklanir.
 *    Dokum REPLAY bayrakli cercevelerle gelir, son cercevede SON bayragi.
 *
 * Cerceve 1300 bayta kadar: TxQueue ogesine (128 B) sigmaz. Logger'in iki
 * cercevelik havuzu vardir; TxQueue'ya yalnizca havuz indeksi konur, NetTx
 * gonderince havuzu birakir.
 */
#ifndef LOGGER_H
#define LOGGER_H

#include <stddef.h>
#include <stdint.h>
#include "log_kayit.h"

#define LOG_KUYRUK_DERINLIGI    128U
#define LOG_TUR_MS              100U
#define LOG_TUR_KAYIT           128U
#define LOG_PARTI_YASI_MS       1000U
#define LOG_HAVUZ               2U
#define LOG_DOKUM_TUR_CERCEVE   2U      /* turda en fazla bu kadar dokum cercevesi */

typedef struct
{
    uint32_t yazilan;           /* kara kutuya yazilan kayit                */
    uint32_t kayip;             /* LOG_DROPS: LogQueue dolu                 */
    uint32_t cerceve;           /* gonderilen LOG_RECORD                    */
    uint32_t cerceve_dusen;     /* havuz / TxQueue dolu: cerceve atildi     */
    uint32_t dokum;             /* tamamlanan BLACKBOX_DUMP                 */
    uint32_t korunan;           /* acilista korunan kayit                   */
    uint32_t en_az_yigin;
    uint16_t seq;               /* bir sonraki kaydin seq'i                 */
} logger_durumu_t;

extern logger_durumu_t g_logger;

/* main'den, zamanlayicidan once: kuyruk, gorev, kara kutu acilisi.
 * acilis_sayisi: boot sayaci (halkanin acilis alani). */
void logger_init(uint32_t acilis_sayisi);

/* LOG_LEVEL (HNG_LOG_*) ve LOG_STREAM_ENABLE; ModbusSrv yazar. */
void logger_ayar(uint8_t seviye, uint8_t akis_acik);

/* BLACKBOX_DUMP: Logger bir sonraki turlarda dokumu gonderir (KORUNAN
 * halka; yoksa AKTIF halka, birakilmadan). */
void logger_dokum_iste(void);

/* Kara kutuda dokum bekleyen (KORUNAN) kayit sayisi; GUI gostergesi. */
uint32_t logger_korunan(void);

/* NetTx: havuzdaki cerceve ve boyu; bos ise NULL. */
const uint8_t *logger_cerceve(uint8_t indeks, size_t *boy);

/* NetTx: cerceve gonderildi (ya da gonderilemedi), havuz bosaldi. */
void logger_cerceve_birak(uint8_t indeks);

#endif /* LOGGER_H */
