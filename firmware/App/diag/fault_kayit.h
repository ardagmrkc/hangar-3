/*
 * fault_kayit.h - Fault kaydi: yapi, CRC ve Modbus kodlamasi (F5)
 *
 * Kaynak: tasarim dokumani "Fault yakalama ve satir tespiti". Fault, assert,
 * yigin tasmasi ve IWDG reseti ayni kayda duser. Kayit DTCM'deki
 * silinmeyen (.noinit_dtcm) bolumdedir: reset onu sifirlamaz, DTCM
 * onbelleksiz oldugu icin yazilanlar resetten once kesin RAM'e ulasir.
 *
 * Bu modul saf C'dir (donanim yok), PC'de test edilir. Kaydi dolduran
 * isleyiciler firmware'e ozgudur (fault.c, fault_isleyiciler.s).
 *
 * Acilis: magic ve CRC tutuyorsa kayit FAULT_RECORD register'larina
 * (400-431) kopyalanir, LAST_BOOT_WAS_FAULT = 1 olur, kara kutuya yazilir
 * ve magic silinir.
 */
#ifndef FAULT_KAYIT_H
#define FAULT_KAYIT_H

#include <stdint.h>
#include <stddef.h>

#define FAULT_MAGIC             0xFA017EADUL

/* Fault tipi (dokuman: HARD MEM BUS USAGE ASSERT STACK_OVF IWDG). Isleyici
 * numaralari dokumandaki gibi: HardFault 1, MemManage 2, BusFault 3,
 * UsageFault 4. */
#define FAULT_YOK               0U
#define FAULT_HARD              1U
#define FAULT_MEM               2U
#define FAULT_BUS               3U
#define FAULT_USAGE             4U
#define FAULT_ASSERT            5U
#define FAULT_STACK_OVF         6U
#define FAULT_IWDG              7U
#define FAULT_TIP_SAYISI        8U

#define FAULT_GOREV_ADI         16U     /* configMAX_TASK_NAME_LEN */

/* Dokumandaki kayit; wdg_maske eklendi (IWDG: check-in yapmayan slotlar,
 * wdg.h). file flash'taki __FILE__'dir: ayni firmware'de gecerlidir. */
typedef struct
{
    uint32_t magic;
    uint32_t type;              /* FAULT_*                                   */
    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;
    uint32_t cfsr, hfsr, mmfar, bfar, exc_return;
    uint32_t tick;              /* ms                                        */
    char     task[FAULT_GOREV_ADI];
    const char *file;
    uint32_t line;
    uint32_t boot_fail_count;   /* ardisik fault / IWDG reseti               */
    uint32_t wdg_maske;
    uint32_t crc;
} fault_record_t;

/* ---- FAULT_RECORD register'lari (input 400-431), ofsetler -------------
 * 32 bit degerler ust kelime once. Gorev adi 2 karakter / register, ilk
 * karakter ust baytta, sonu 0 ile doldurulur. */
#define FREG_TIP                0U
#define FREG_ARDISIK            1U      /* boot_fail_count (doymali)       */
#define FREG_PC                 2U      /* 2-3   */
#define FREG_LR                 4U      /* 4-5   */
#define FREG_CFSR               6U      /* 6-7   */
#define FREG_HFSR               8U      /* 8-9   */
#define FREG_MMFAR              10U     /* 10-11 */
#define FREG_BFAR               12U     /* 12-13 */
#define FREG_WDG_MASKE          14U     /* 14-15 */
#define FREG_TICK               16U     /* 16-17, ms */
#define FREG_SATIR              18U     /* 18-19, assert satiri */
#define FREG_GOREV              20U     /* 20-27, 16 karakter */
#define FREG_XPSR               28U     /* 28-29 */
#define FREG_EXC_RETURN         30U     /* 30-31 */
#define FREG_BOYU               32U

/* CRC-32 (IEEE 802.3, yansitilmis 0xEDB88320, baslangic ve son XOR
 * 0xFFFFFFFF). "123456789" -> 0xCBF43926. Fault yolunda tablo yok: kod
 * kucuk kalsin, flash'tan okunan tabloya guvenmek gerekmesin. */
uint32_t crc32_hesapla(const void *veri, size_t boy);

/* magic'i yazar, crc'yi crc alanina kadar hesaplar. */
void fault_muhurle(fault_record_t *f);

/* 1: magic ve CRC tutuyor. */
uint32_t fault_gecerli(const fault_record_t *f);

/* Gorev adini kayda kopyalar (en fazla 15 karakter + 0). ad NULL ise "?". */
void fault_gorev_adi_yaz(fault_record_t *f, const char *ad);

/* Kaydi 32 register'a kodlar. f NULL ya da tipi YOK ise hepsi 0. */
void fault_regmap_kodla(const fault_record_t *f, uint16_t r[FREG_BOYU]);

#endif /* FAULT_KAYIT_H */
