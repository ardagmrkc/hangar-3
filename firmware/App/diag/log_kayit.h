/*
 * log_kayit.h - Olay kayitlari ve kara kutu (F5)
 *
 * Kaynak: tasarim dokumani "Veri kaydi ve kara kutu". Butun olaylar 32
 * baytlik ikili kayitlardir. Bicimleme (metin, birim) PC'de yapilir; MCU
 * yalnizca sayi kopyalar. Kayitlar uc yere gider:
 *  - DTCM'deki 256 kayitlik kara kutu halkasi (.noinit, resetten sonra kalir),
 *  - UDP 5003 (LOG_RECORD cercevesi, 40 kayitta bir) -> PC'deki SQLite,
 *  - (SD kart: istege bagli, yapilmadi).
 *
 * Bu modul saf C'dir; PC'de test edilir. log_olay() ise baglama gore
 * baglanir: firmware'de logger.c (LogQueue, bloklamaz), PC'de log_host.c.
 *
 * Kara kutu iki halkadir. Acilista son calismanin halkasi gecerliyse
 * silinmez, KORUNAN olur ve GUI BLACKBOX_DUMP isteyene kadar saklanir; yeni
 * kayitlar oteki halkaya yazilir. Boylece fault'tan onceki son saniyeler,
 * acilistan sonraki POS kayitlari arasinda kaybolmaz.
 */
#ifndef LOG_KAYIT_H
#define LOG_KAYIT_H

#include <stdint.h>
#include <stddef.h>

/* ---- Kayit -------------------------------------------------------------
 * Dokumandaki yapi; alanlar dogal hizada oldugu icin paketleme gerekmez.
 * Kablo uzerinde (LOG_RECORD yuku) bellekteki gibi, little-endian gider. */
#define LOG_ARG_BOYU            20U

typedef struct
{
    uint32_t ts_us;             /* TIM2, 1 MHz (PC'de: calisma suresi)     */
    uint16_t seq;               /* bosluk = kayip kayit                    */
    uint8_t  src;               /* LOG_SRC_* ya da robot id (0x10..0x1F)   */
    uint8_t  level;             /* HNG_LOG_* (ERR WARN INFO DBG)           */
    uint16_t event;             /* EVT_*                                   */
    uint8_t  args[LOG_ARG_BOYU];
    uint16_t crc16;             /* ilk 30 bayt, CRC-16/CCITT-FALSE         */
} log_rec_t;

_Static_assert(sizeof(log_rec_t) == 32U, "log_rec_t dokumandaki gibi 32 bayt");
_Static_assert(offsetof(log_rec_t, crc16) == 30U, "crc16 son alan");

/* ---- Kaynaklar (src) ---------------------------------------------------
 * Robotlar kendi id'leriyle (0x10..0x1F). */
#define LOG_SRC_SISTEM          0x01U
#define LOG_SRC_SAFETY          0x02U
#define LOG_SRC_MODBUS          0x03U
#define LOG_SRC_BUS             0x04U
#define LOG_SRC_NETTX           0x05U
#define LOG_SRC_DISPATCHER      0x06U
#define LOG_SRC_WDG             0x07U
#define LOG_SRC_LOGGER          0x08U
#define LOG_SRC_MONITOR         0x09U
#define LOG_SRC_ISR             0x0AU

/* ---- Olay katalogu (dokuman "Olay katalogu", F5 sayisal degerleri) ------
 * args bicimi docs/icd.md'de; burada kisaca. */
/* Sistem */
#define EVT_BOOT                0x0001U /* reset nedeni u8, fault tipi u8, ardisik u8, guvenli mod u8, BUILD_HASH u32 */
#define EVT_LINK_UP             0x0002U
#define EVT_LINK_DOWN           0x0003U
#define EVT_MODE_CHANGE         0x0004U /* depo u8, eski mod u8, yeni mod u8   */
#define EVT_ESTOP               0x0005U /* kaynak u8 (ESTOP_SRC_*)             */
#define EVT_ESTOP_RELEASE       0x0006U
#define EVT_SAFE_MODE           0x0007U /* ardisik u8                          */
#define EVT_CAPS_OVERRIDE       0x0008U /* robot u8, rsv, maske u16            */
#define EVT_CAPS_NACK           0x0009U /* robot u8, rsv, maske u16            */
#define EVT_FAULT_RECORD        0x000AU /* tip u8, rsv[3], pc u32, lr u32, cfsr u32, satir u32 */
#define EVT_WDG_STUCK           0x000BU /* maske u32                           */
#define EVT_FAULT_INJECT        0x000CU /* tur u8                              */
#define EVT_BLACKBOX_DUMP       0x000DU /* gonderilen kayit u16                */
/* Is */
#define EVT_ORDER_NEW           0x0010U /* siparis u16, sku u8, rsv, km u16    */
#define EVT_ORDER_DONE          0x0011U /* siparis u16, durum u8, neden u8, sure_s u16 */
#define EVT_JOB_ASSIGN          0x0012U /* is u16, epoch u16, robot u8, tur u8, oncelik u8 */
#define EVT_JOB_DONE            0x0013U /* is u16, epoch u16, robot u8, sonuc u8 */
#define EVT_JOB_FAIL            0x0014U /* is u16, epoch u16, robot u8, sonuc u8 */
#define EVT_PREEMPT             0x0015U /* is u16, lehine u16, robot u8        */
/* Robot */
#define EVT_ROBOT_FAULT         0x0020U /* robot u8, tespit u8, kod u8, rsv, hb_yasi u16, is u16 (F6) */
#define EVT_FAILOVER            0x0021U /* is u16, epoch u16, eski u8, yeni u8, sure_ms u16, tur u8, devir u8 */
#define EVT_STALE_EPOCH         0x0022U /* is u16, epoch u16, robot u8         */
#define EVT_POS                 0x0023U /* x i32, y i32, z i32, durum u8, batarya u8, is u16 */
#define EVT_ROBOT_ARIZA         0x0024U /* kod u8, durum u8, is u16, epoch u16, urun u16, onaran u8 (robot; F6) */
#define EVT_SERVIS              0x0025U /* islem u8, robot u8, kod u8, rsv, sure_ds u16 (0.1 s, talepten beri), dugum u16 (servis robotu; F6) */
/* Zamanlama */
#define EVT_BUDGET_OVERRUN      0x0030U
#define EVT_LOCK_TIMEOUT        0x0031U /* kilit u8                            */
#define EVT_QUEUE_FULL          0x0032U /* kuyruk u8                           */
/* Guvenlik */
#define EVT_SEC_TAG_FAIL        0x0040U
#define EVT_SEC_REPLAY          0x0041U
#define EVT_NET_POLICED         0x0042U

/* ---- LOG_RECORD (0x90) yuku --------------------------------------------
 *  0  1  bayrak (LOG_BAYRAK_*)
 *  1  1  kayit adedi N (1..40)
 *  2  32N kayitlar */
#define LOG_CERCEVE_KAYIT       40U
#define LOG_YUK_BASLIK          2U
#define LOG_YUK_AZAMI           (LOG_YUK_BASLIK + (LOG_CERCEVE_KAYIT * 32U))   /* 1282 */
#define LOG_BAYRAK_REPLAY       0x01U   /* kara kutudan (BLACKBOX_DUMP)        */
#define LOG_BAYRAK_SON          0x02U   /* dokumun son cercevesi               */

/* ---- Kara kutu ------------------------------------------------------- */
#define BB_KAYIT                256U
#define BB_MAGIC                0xB1AC0B0CUL
#define BB_HALKA                2U

#define BB_BOS                  0U
#define BB_AKTIF                1U      /* yazilan halka                       */
#define BB_KORUNAN              2U      /* onceki calismanin, dokum bekliyor   */

typedef struct
{
    uint32_t  magic;
    uint32_t  durum;            /* BB_*                                    */
    uint32_t  bas;              /* head: bir sonraki yazilacak yuva        */
    uint32_t  adet;             /* gecerli kayit (en cok BB_KAYIT)         */
    uint32_t  acilis;           /* bu halkanin yazildigi acilis sayisi     */
    uint32_t  baslik_crc;       /* ilk 5 alanin CRC-32'si                  */
    log_rec_t kayit[BB_KAYIT];
} bb_halka_t;

typedef struct
{
    bb_halka_t halka[BB_HALKA];
} kara_kutu_t;

/* Kaydi doldurur ve crc16'yi hesaplar. arg_boy > 20 ise 20'de kesilir,
 * kalan args 0. */
void log_kayit_doldur(log_rec_t *k, uint32_t ts_us, uint16_t seq, uint8_t src,
                      uint8_t level, uint16_t event, const void *arg, uint32_t arg_boy);

/* 1: crc16 tutuyor. */
uint32_t log_kayit_gecerli(const log_rec_t *k);

/* Acilista. Gecerli AKTIF halka KORUNAN olur (eski KORUNAN biraksa
 * bile en yenisi saklanir); gecersiz halkalar BOS sayilir. Bos bir halka
 * AKTIF olarak sifirlanir. Dondurur: korunan halkadaki kayit sayisi (0 yok). */
uint32_t bb_acilis(kara_kutu_t *kk, uint32_t acilis_sayisi);

/* AKTIF halkaya ekler (dolunca en eskinin uzerine yazar). */
void bb_ekle(kara_kutu_t *kk, const log_rec_t *k);

/* Halka index'i: AKTIF ya da KORUNAN; yoksa BB_HALKA. */
uint32_t bb_bul(const kara_kutu_t *kk, uint32_t durum);

/* Halkadaki i. kayit (0 = en eski); i >= adet ise NULL. */
const log_rec_t *bb_kayit(const kara_kutu_t *kk, uint32_t halka, uint32_t i);

/* KORUNAN halkayi birakir (dokumden sonra). */
void bb_korunani_birak(kara_kutu_t *kk);

/* LOG_RECORD yukunu yazar. Dondurur: yuk boyu (adet 0 ya da > 40 ise 0). */
size_t log_yuk_kodla(uint8_t bayrak, const log_rec_t *kayitlar, uint32_t adet,
                     uint8_t *yuk, size_t yuk_boyu);

/* ---- Olay yazma: baglama gore baglanir (logger.c / log_host.c) ---------
 * Bloklamaz; kuyruk doluysa LOG_DROPS artar. seviye LOG_LEVEL'dan
 * ayrintiliysa (sayisal olarak buyukse) yazilmaz. */
void log_olay(uint8_t src, uint8_t level, uint16_t event, const void *arg, uint32_t arg_boy);

/* Arguman paketleme yardimcilari (little-endian, kayitla ayni) */
void log_arg16(uint8_t *a, uint32_t ofs, uint16_t deger);
void log_arg32(uint8_t *a, uint32_t ofs, uint32_t deger);

#endif /* LOG_KAYIT_H */
