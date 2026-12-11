/*
 * regmap.h - Modbus register haritasi (ICD)
 *
 * Kaynak: tasarim dokumani "Arayuz kontrol dokumani (ICD)". Adresler
 * EasyModbus'in kullandigi gibi 0 tabanlidir. 32 bit degerler yuksek word
 * once (high-low) yazilir; C# tarafinda
 * ModbusClient.ConvertRegistersToInt(regs, RegisterOrder.HighLow).
 * Tam liste ve durum kodlari: docs/icd.md.
 *
 * Modul saf C'dir (donanim, FreeRTOS yok); PC'de test edilir. Iki veri
 * yapisi uzerinde calisir:
 *  - regmap_goruntu_t: salt okunur degerlerin anlik goruntusu. Sahibi
 *    (ModbusSrv) her istekten once doldurur; robot kayitlari kisa kritik
 *    bolumde kopyalanir (dokuman, "Robot tablosu okumasi").
 *  - regmap_ayarlar_t: Modbus'tan yazilan ayarlar (holding + coil). Tek
 *    sahibi ModbusSrv'dir.
 */
#ifndef REGMAP_H
#define REGMAP_H

#include <stdint.h>
#include "hangar_types.h"
#include "robot.h"

#define REG_FW_SURUMU               0x0200U

/* ---- Coil'ler (FC01, FC05) ----------------------------------------------- */
#define REG_COIL_ESTOP_ENGAGE       0U  /* 1 yazilinca E-STOP; sifresiz (HNG-S-02) */
#define REG_COIL_TELEMETRY_ENABLE   1U  /* UDP 5001 akisi (F3)                    */
#define REG_COIL_LOG_STREAM_ENABLE  2U  /* UDP 5003 akisi (F5)                    */
#define REG_COIL_SAYISI             3U

/* ---- Discrete input'lar (FC02) ------------------------------------------- */
#define REG_DI_ESTOP_ACTIVE         0U
#define REG_DI_ANY_FAULT            1U
#define REG_DI_SECURE_SESSION_READY 2U
#define REG_DI_LAST_BOOT_WAS_FAULT  3U
#define REG_DI_SAYISI               4U

/* Bit tablolarinin en buyugu: FC01/FC02 cevabi icin yerel tampon boyu. */
#define REG_BIT_AZAMI               8U

/* ---- Input register'lar (FC04, salt okunur) ------------------------------ */
#define REG_IN_FW_VERSION           0U
#define REG_IN_SYSTEM_STATE         1U
#define REG_IN_UPTIME_S             2U  /* 2-3, uint32                  */
#define REG_IN_ROBOT_COUNT          4U
#define REG_IN_DEPOT_MODE_A         5U  /* 5-7: A, B, C                 */
#define REG_IN_CPU_LOAD_PERMILLE    8U
#define REG_IN_ACTIVE_JOBS          9U
#define REG_IN_PENDING_JOBS         10U
#define REG_IN_LOG_DROPS            11U
#define REG_IN_NET_POLICED_DROPS    12U
#define REG_IN_MIN_FREE_NET_BUFFERS 13U
#define REG_IN_SESSION_ID           14U /* 14-17, 64 bit                */
#define REG_IN_LAST_RESET_CAUSE     18U
                                        /* 19 yedek (0)                 */
#define REG_IN_BUILD_HASH           20U /* 20-21, uint32                */
#define REG_IN_SISTEM_BOYU          22U /* 0-21: GUI tek istekte okur   */

#define REG_IN_ROBOT_TABAN          100U    /* robot k: 100 + 16k, k = 0..15 */
#define REG_ROBOT_BLOK_BOYU         16U
#define REG_IN_ROBOT_BOYU           (REG_ROBOT_BLOK_BOYU * HNG_AZAMI_ROBOT)  /* 256 */

#define REG_IN_FAULT_RECORD         400U    /* 400-431 (F5) */
#define REG_IN_FAULT_RECORD_BOYU    32U
#define REG_IN_TIMING_TABLE         500U    /* 500-559 (F8) */
#define REG_IN_TIMING_TABLE_BOYU    60U
#define REG_IN_SECURE_RESP          2000U   /* 2000-2071 (F7) */
#define REG_IN_SECURE_RESP_BOYU     72U

/* Robot blogu icindeki ofsetler */
#define REG_ROBOT_ID_TIP            0U  /* id (ust bayt), tip (alt bayt)     */
#define REG_ROBOT_DEPO_DURUM        1U  /* depo (ust bayt), durum (alt bayt) */
#define REG_ROBOT_CAPS              2U
#define REG_ROBOT_EFF_CAPS          3U
#define REG_ROBOT_X                 4U  /* 4-5 int32  */
#define REG_ROBOT_Y                 6U  /* 6-7 int32  */
#define REG_ROBOT_Z                 8U  /* 8-9 int32  */
#define REG_ROBOT_BATARYA_ARIZA     10U /* batarya % (ust), ariza kodu (alt) */
#define REG_ROBOT_JOB_ID            11U
#define REG_ROBOT_JOB_EPOCH         12U
#define REG_ROBOT_HB_YASI           13U /* heartbeat yasi, ms (doymali)  */
                                        /* 14-15 yedek (0)              */

/* ---- Holding register'lar (FC03, FC06, FC16) ----------------------------- */
#define REG_HR_TELEM_PERIOD_MS      0U  /* 50-1000 */
#define REG_HR_LOG_LEVEL            1U  /* HNG_LOG_* */
#define REG_HR_RNG_SEED             2U  /* 2-3, uint32; 0 = donanim RNG */
#define REG_HR_SAYISI               4U
/* 1000-1070 SECURE_REQ (F7'de eklenecek; o zamana kadar gecersiz adres) */

#define REG_TELEM_PERIYOT_ASGARI    50U
#define REG_TELEM_PERIYOT_AZAMI     1000U
#define REG_TELEM_PERIYOT_VARSAYILAN 100U   /* 10 Hz (HNG-F-02) */

/* Sonuc kodlari Modbus exception kodlariyla aynidir. */
typedef enum
{
    REG_TAMAM       = 0,
    REG_HATA_ADRES  = 2,    /* ILLEGAL DATA ADDRESS */
    REG_HATA_DEGER  = 3     /* ILLEGAL DATA VALUE   */
} reg_sonuc_t;

typedef struct
{
    uint16_t sistem_durumu;             /* HNG_SISTEM_*                     */
    uint32_t calisma_s;                 /* UPTIME_S                         */
    uint16_t depo_modu[HNG_DEPO_SAYISI];/* HNG_MOD_*                        */
    uint16_t cpu_yuku_binde;
    uint16_t aktif_is;
    uint16_t bekleyen_is;
    uint16_t log_kaybi;
    uint16_t polis_kaybi;               /* NET_POLICED_DROPS                */
    uint16_t min_bos_tampon;            /* MIN_FREE_NET_BUFFERS             */
    uint16_t oturum[4];                 /* SESSION_ID, yuksek word once     */
    uint16_t son_reset;                 /* HNG_RESET_*                      */
    uint32_t surum_ozeti;               /* BUILD_HASH                       */
    uint8_t  guvenli_oturum_hazir;      /* SECURE_SESSION_READY (F7)        */
    uint8_t  son_acilis_fault;          /* LAST_BOOT_WAS_FAULT (F5)         */
    uint8_t  robot_sayisi;
    robot_t  robotlar[HNG_AZAMI_ROBOT];
    uint16_t etkin_yetenek[HNG_AZAMI_ROBOT];    /* eff_caps               */
    uint16_t hb_yasi_ms[HNG_AZAMI_ROBOT];
} regmap_goruntu_t;

typedef struct
{
    uint16_t telem_periyot_ms;
    uint16_t log_seviyesi;
    uint32_t rng_tohumu;
    uint8_t  estop_istendi;     /* coil 0: bir kez 1 olunca Modbus'tan 0 yapilamaz */
    uint8_t  telemetri_acik;    /* coil 1 */
    uint8_t  log_akisi_acik;    /* coil 2 */
} regmap_ayarlar_t;

/* Acilis degerleri: TELEM 100 ms, LOG INFO, tohum 0, TELEMETRY_ENABLE 1,
 * diger coil'ler 0. */
void regmap_ayarlar_varsayilan(regmap_ayarlar_t *a);

/* Okumalar: [adres, adres+adet) tamamen tanimli tek bir blogun icinde
 * olmali, aksi halde REG_HATA_ADRES ve cikisa dokunulmaz. adet > 0. */
reg_sonuc_t regmap_input_oku(const regmap_goruntu_t *g, uint16_t adres, uint16_t adet,
                             uint16_t *cikis);
reg_sonuc_t regmap_holding_oku(const regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               uint16_t *cikis);
/* Bit okumalari: cikis[i] 0 veya 1; en fazla REG_BIT_AZAMI eleman yazilir. */
reg_sonuc_t regmap_coil_oku(const regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                            uint8_t *cikis);
reg_sonuc_t regmap_discrete_oku(const regmap_goruntu_t *g, uint16_t adres, uint16_t adet,
                                uint8_t *cikis);

/* Yazmalar atomiktir: once butun adresler ve degerler denetlenir, biri
 * gecersizse hicbiri yazilmaz. */
reg_sonuc_t regmap_holding_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris);
/* deger: 0 veya 1. E-STOP coil'ine 1 yazmak kilitlenir; 0 yazmak (E-STOP
 * kaldirma) kimlik dogrulama ister (HNG-S-02, F7: guvenli posta kutusu),
 * bu yuzden E-STOP etkinken REG_HATA_DEGER doner. */
reg_sonuc_t regmap_coil_yaz(regmap_ayarlar_t *a, uint16_t adres, uint8_t deger);

/* Bir robot kaydini 16 register'lik bloga kodlar (PC'deki cozucuyle
 * karsilastirmak icin ayrica disari acik). */
void regmap_robot_kodla(const robot_t *r, uint16_t etkin_yetenek, uint16_t hb_yasi_ms,
                        uint16_t blok[REG_ROBOT_BLOK_BOYU]);

#endif /* REGMAP_H */
