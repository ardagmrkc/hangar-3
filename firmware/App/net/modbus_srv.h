/*
 * modbus_srv.h - ModbusSrv gorevi: Modbus TCP sunucusu (port 502)
 *
 * ICD: Unit ID 1, en fazla 2 istemci (GUI ve test betigi), saniyede en
 * fazla 100 istek (fazlasina exception 06, HNG-T-04). Gorev tablosunda
 * oncelik 8, yigin 1024 kelime; tetik TCP soketi (FreeRTOS_select).
 * Istek isleme modbus_pdu.c / regmap.c'de (PC'de test edilir); bu dosya
 * yalnizca soketleri ve register goruntusunu yonetir.
 */
#ifndef MODBUS_SRV_H
#define MODBUS_SRV_H

#include <stdint.h>
#include "fault.h"
#include "oturum.h"

#define MODBUS_ISTEMCI_AZAMI    2U
#define MODBUS_ORAN_HZ          100U    /* uzun vadede istek/s          */
#define MODBUS_PATLAMA          20U     /* ust uste gecebilecek istek   */

/* Debugger'da (Live Watch) izlemek icin. Yalnizca ModbusSrv yazar. */
typedef struct
{
    uint32_t baglanti;          /* kabul edilen baglanti                    */
    uint32_t aktif_istemci;     /* su an bagli istemci (0..2)               */
    uint32_t istek;             /* islenen ADU                              */
    uint32_t istisna;           /* exception ile cevaplanan                 */
    uint32_t polis_dusurulen;   /* hiz siniri nedeniyle exception 06        */
    uint32_t gecersiz_cerceve;  /* bozuk MBAP: baglanti kapatildi           */
    uint32_t gonderme_hatasi;
    uint32_t sistem_durumu;     /* HNG_SISTEM_*                             */
    uint32_t en_az_bos_heap;    /* FreeRTOS heap (64 KB) en dusuk bos, bayt */
    uint32_t filo_uretimi;      /* RNG_SEED yazilip filo yeniden uretildi   */
    uint32_t filo_uretim_hatasi;/* gorevler durakta durmadi: uretilmedi     */
    uint32_t komut;             /* CmdQueue'ya konan siparis komutu (F4)    */
} modbus_durumu_t;

extern modbus_durumu_t g_modbus;

/* Gorevi statik olusturur ve oturum kimligini (SESSION_ID) donanim RNG'den
 * uretir. main'den, ag_init() ve filo_baslat()'tan sonra, zamanlayicidan
 * once cagrilir.
 * a: acilis bilgisi (reset nedeni, fault kaydi var mi, SAFE mod, ardisik
 * fault sayisi; fault.h). Fault kaydi fault_son_kayit()'tan kopyalanir. */
void modbus_srv_init(const acilis_bilgisi_t *a);

/* Ag hazir oldugunda ag.c'den (IP gorevi) cagrilir. */
void modbus_srv_ag_hazir(void);

/* NetTx icin: TELEMETRY_ENABLE coil'i (0/1) ve TELEM_PERIOD_MS (50-1000). */
void modbus_srv_telemetri_ayari(uint8_t *acik, uint16_t *periyot_ms);

/* NetTx icin (F7 telemetri GMAC): guvenli oturum. modbus_srv_init'te bir kez
 * kurulur, sonra yalnizca okunur. Anahtar kripto katmanindadir. */
const oturum_t *modbus_srv_oturum(void);

#endif /* MODBUS_SRV_H */
