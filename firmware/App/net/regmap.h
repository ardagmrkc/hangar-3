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
 *
 * F4 bloklari (siparis ozeti, siparis / urun / is tablolari) register
 * dizileri olarak goruntuye bir kez kodlanir (regmap_f4_kodla); okuma
 * yalnizca diziden kopyalar.
 */
#ifndef REGMAP_H
#define REGMAP_H

#include <stdint.h>
#include "hangar_types.h"
#include "robot.h"
#include "dispatcher.h"
#include "envanter.h"
#include "is_tablosu.h"
#include "fault_kayit.h"
#include "enjeksiyon.h"
#include "kripto.h"
#include "wcet_cekirdek.h"

#define REG_FW_SURUMU               0x0200U

/* ---- Coil'ler (FC01, FC05) ----------------------------------------------- */
#define REG_COIL_ESTOP_ENGAGE       0U  /* 1 yazilinca E-STOP; sifresiz (HNG-S-02) */
#define REG_COIL_TELEMETRY_ENABLE   1U  /* UDP 5001 akisi (F3)                    */
#define REG_COIL_LOG_STREAM_ENABLE  2U  /* UDP 5003 akisi (F5)                    */
#define REG_COIL_AUTO_RESTOCK       3U  /* stok bitince kapiya urun gelir (F4)    */
#define REG_COIL_SAYISI             4U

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

#define REG_IN_FAULT_RECORD         400U    /* 400-431 (F5), ofsetler FREG_* (fault_kayit.h) */
#define REG_IN_FAULT_RECORD_BOYU    FREG_BOYU

/* F5 guvenlik ve log blogu 440-471. 32 bit degerler ust kelime once. */
#define REG_IN_GUVENLIK_TABAN       440U
#define REG_IN_GUVENLIK_BOYU        32U
#define REG_GV_SON_KOMUT            0U  /* son SYS_KOMUT                       */
#define REG_GV_SON_SONUC            1U  /* SYS_SONUC_*                         */
#define REG_GV_KOMUT_SAYACI         2U  /* islenen sistem komutu               */
#define REG_GV_CAPS_RED             3U  /* NACK edilen CAPS_OVERRIDE           */
#define REG_GV_ESTOP_KAYNAK         4U  /* ESTOP_SRC_* (modlar.h)              */
#define REG_GV_ESTOP_SAYISI         5U
#define REG_GV_ARDISIK              6U  /* ardisik fault / IWDG reseti         */
#define REG_GV_GUVENLI_MOD          7U  /* 1: SAFE modda acildi                */
#define REG_GV_KORUNAN_KAYIT        8U  /* kara kutuda dokum bekleyen kayit    */
#define REG_GV_LOG_SEQ              9U  /* son log kaydinin seq'i              */
#define REG_GV_LOG_KAYIT            10U /* 10-11: yazilan log kaydi            */
#define REG_GV_LOG_DROPS            12U /* 12-13: LOG_DROPS (32 bit)           */
#define REG_GV_LOG_CERCEVE          14U /* gonderilen LOG_RECORD cercevesi     */
#define REG_GV_ENJEKSIYON           15U /* 1: FAULT_INJECT bu derlemede acik   */
#define REG_GV_CAPS_OVERRIDE        16U /* 16-31: robot k'nin caps_override'i  */
/* F8 zamanlama tablosu 1700-1819 (tek istekte okunur; ofsetler tablonun
 * basina gore). 0-64: 13 gorev sinifi x 5 register, satir s = 5s, sira
 * WCET_* (wcet_cekirdek.h: Safety, EMAC, IP-task, Tmr Svc, ModbusSrv,
 * BusRouter, NetTx, Dispatcher, Robot (16 robotun en kotusu), WdgMgr, Logger,
 * Monitor, Planlayici). 65-107 ek blok, 108-119 yol planlama. Sureler us;
 * son ZAMANLAMA_SIFIRLA'dan beri. (Ilk surum 500-599'daydi; 13. sinif
 * sigmadi, 600'de DSP blogu var.) */
#define REG_IN_TIMING_TABLE         1700U
#define REG_IN_TIMING_TABLE_BOYU    120U
#define REG_ZT_SATIR_BOYU           5U
#define REG_ZT_C_MAX                0U  /* C_olculen_max, us (0xFFFF'te doyar) */
#define REG_ZT_R_MAX                1U  /* 1-2: R_olculen_max, us (32 bit)     */
#define REG_ZT_KACIRMA              3U  /* R > D (doyar)                       */
#define REG_ZT_ASIM                 4U  /* C > C_butce, BUDGET_OVERRUN (doyar) */
#define REG_ZT_IS_SAYISI            65U /* 65-90: satir s: 65 + 2s, 32 bit     */
#define REG_ZT_YIGIN                91U /* 91-103: en az bos yigin, kelime     */
#define REG_ZT_SURE_S               104U /* sifirlamadan beri, s (doyar)       */
#define REG_ZT_CPU_MAX              105U /* sifirlamadan beri en yuksek CPU, binde */
#define REG_ZT_SIFIRLAMA            106U /* ZAMANLAMA_SIFIRLA sayaci           */
#define REG_ZT_SOGUK                107U /* 1: soguk cache (WCET derlemesi)    */
/* Yol planlama (wcet_plan_ozet_t): BFS olcumu ve planlayici sayaclari. */
#define REG_ZT_BFS_MAX              108U /* tek BFS en kotu, us (doyar)        */
#define REG_ZT_IS_BFS_MAX           109U /* bir isteki en cok BFS              */
#define REG_ZT_BFS_CAGRI            110U /* 110-111: BFS sayisi, 32 bit        */
#define REG_ZT_PLAN_SUNULAN         112U /* 112-113: planlanan istek, 32 bit   */
#define REG_ZT_PLAN_BEKLEME_MAX     114U /* istekten sonuca en uzun, us (doyar) */
#define REG_ZT_PLAN_BIRIKME_MAX     115U /* ayni anda bekleyen en cok istek    */
#define REG_ZT_PLAN_BAYAT           116U /* is degismis, sonuc atildi (doyar)  */
#define REG_ZT_PLAN_YOLSUZ          117U /* yol bulunamadi (doyar)             */
#define REG_ZT_PLAN_GEC             118U /* bekleme > sinir (doyar)            */
#define REG_ZT_PLAN_PARAM           119U /* ust bayt T_PLAN ms, alt bayt b; 0: yok */
/* F7 guvenli posta kutusu yaniti 2000-2071: 2000 cerceve boyu (bayt, 0 yok),
 * 2001-2070 cerceve baytlari (buyuk uclu paketli, 140 bayt), 2071 yedek. */
#define REG_IN_SECURE_RESP          2000U
#define REG_IN_SECURE_RESP_BOYU     72U
/* F7 guvenli oturum sayaclari 2080-2095. 32 bit degerler ust kelime once. */
#define REG_IN_SECURE_STAT          2080U
#define REG_IN_SECURE_STAT_BOYU     16U
#define REG_GS_SON_SAYAC            0U  /* 0-1: son kabul edilen istek sayaci  */
#define REG_GS_KABUL                2U  /* 2-3: kabul edilen istek             */
#define REG_GS_ETIKET_HATASI        4U  /* 4-5: SEC_TAG_FAIL                   */
#define REG_GS_REPLAY               6U  /* 6-7: SEC_REPLAY                     */
#define REG_GS_BICIM                8U  /* bicim hatasi (boy, VER, DIR)        */
#define REG_GS_SON_SONUC            9U  /* POSTA_* (posta_kutusu.h)            */
#define REG_GS_SON_TIP              10U /* son dogrulanan istegin HANGAR tipi  */
#define REG_GS_TLM_SAYAC            11U /* 11-12: sonraki telemetri sayaci     */
#define REG_GS_ARKA_UC              13U /* 0 yazilim GCM, 1 CRYP               */
                                        /* 14-15 yedek                         */
/* F7 kripto arka ucu ve acilis olcumu 2096-2127: CRYP oz testi ve iki arka
 * ucun is basina dongu sureleri. Ofsetler KO_* (kripto.h); acilista bir
 * kez dolar. */
#define REG_IN_KRIPTO_OLCUM         2096U
#define REG_IN_KRIPTO_OLCUM_BOYU    KRIPTO_OLCUM_BOYU

/* ---- F4: siparisler ------------------------------------------------------ */
/* Ozet blogu 600-647. Sayaclar 16 bit, 0xFFFF'te doyar. */
#define REG_IN_DSP_TABAN            600U
#define REG_IN_DSP_BOYU             48U
#define REG_DSP_SIP_ALINAN          0U  /* ORDERS_RECEIVED                    */
#define REG_DSP_SIP_TESLIM          1U  /* ORDERS_DELIVERED                   */
#define REG_DSP_SIP_BASARISIZ       2U  /* ORDERS_FAILED                      */
#define REG_DSP_SIP_RED             3U  /* ORDERS_REJECTED (tablo dolu, gecersiz) */
#define REG_DSP_TESLIM_ARDA         4U  /* ArdaKargo (<= 50 km)               */
#define REG_DSP_TESLIM_BASKA        5U  /* diger kargo                        */
#define REG_DSP_AKTIF_SIPARIS       6U
#define REG_DSP_ATAMA               7U  /* TASK_ASSIGN (ilk gonderim)          */
#define REG_DSP_TEKRAR              8U  /* ACK gelmedi: yeniden gonderim       */
#define REG_DSP_GONDERIM_DUSEN      9U  /* BusQueue dolu                       */
#define REG_DSP_ALARM               10U /* 30 s'den uzun bekleyen is           */
#define REG_DSP_GIRIS_KOMUT         11U /* komutla gelen urun                  */
#define REG_DSP_GIRIS_OTO           12U /* otomatik gelen urun                 */
#define REG_DSP_EN_UZUN_BEKLEME_S   13U
#define REG_DSP_KOMUT_SAYACI        14U /* Dispatcher'in isledigi komut        */
#define REG_DSP_SON_SIPARIS         15U /* son kabul edilen siparisin id'si    */
#define REG_DSP_SON_SONUC           16U /* DSP_SONUC_*                         */
#define REG_DSP_OTOMATIK_STOK       17U
#define REG_DSP_KOMUT_DUSEN         18U /* CmdQueue dolu: komut atildi         */
#define REG_DSP_RAMPA_BOS           19U /* DockSem bos sayisi                  */
#define REG_DSP_SARJ_BOS_A          20U /* 20-22: ChargeSem A, B, C            */
#define REG_DSP_URUN_AKTIF          23U
#define REG_DSP_URUN_RAFTA          24U
#define REG_DSP_URUN_TASINAN        25U
#define REG_DSP_URUN_KONTROLDE      26U
#define REG_DSP_URUN_RAMPADA        27U
#define REG_DSP_URUN_GIRISTE        28U
#define REG_DSP_K_DOLU              29U /* kontrol tablasi: duran + ayrilan    */
#define REG_DSP_ENV_TUTARLI         30U /* 1: envanter tutarli                 */
#define REG_DSP_URUN_GELEN          31U /* baslangic + giris                   */
#define REG_DSP_URUN_IADE           32U
#define REG_DSP_BOZUK_BILDIRIM      33U
#define REG_DSP_KILIT_ZAMAN_ASIMI   34U
#define REG_DSP_KILIT_SIRA_IHLALI   35U
#define REG_DSP_KAYNAK_RED          36U /* semafor bos: alinamadi              */
#define REG_DSP_FENCING_RED         37U /* epoch uyusmadi: robot yazmasi reddedildi */
#define REG_DSP_REZ_ENGELLENEN      38U /* baskasinin hucresine takilan deneme */
#define REG_DSP_ASKIYA              39U /* askiya alinan is (preemption)       */
#define REG_DSP_STOK                40U /* 40-45: cesit basina siparise verilebilir urun */
#define REG_DSP_YASLANMA            46U /* yaslanmayla kazanilan oncelik kademesi */
#define REG_DSP_EN_UZUN_HAZMAT_S    47U /* HAZMAT isinin en uzun beklemesi, s  */

/* Siparis tablosu 650-761: slot i = 650 + 7i, i = 0..15 (tek istek). */
#define REG_IN_SIPARIS_TABAN        650U
#define REG_SIPARIS_BLOK_BOYU       7U
#define REG_IN_SIPARIS_BOYU         (REG_SIPARIS_BLOK_BOYU * SIP_AZAMI)  /* 112 */
#define REG_SIPARIS_ID              0U  /* 0: bos slot                         */
#define REG_SIPARIS_SKU_DURUM       1U  /* sku (ust bayt), durum (alt bayt)    */
#define REG_SIPARIS_ADIM_NEDEN      2U  /* adim (ust), basarisizlik nedeni (alt) */
#define REG_SIPARIS_KM              3U
#define REG_SIPARIS_URUN            4U  /* ayrilan urun (0 yok)                */
#define REG_SIPARIS_KARGO_HASAR     5U  /* kargo (ust), bozuk cikan urun (alt) */
#define REG_SIPARIS_SURE_S          6U  /* alindigindan beri / toplam sure, s  */

/* Urun tablosu 800-1199: slot i = 800 + 4i, i = 0..99 (dort istek, 4 x 100). */
#define REG_IN_URUN_TABAN           800U
#define REG_URUN_BLOK_BOYU          4U
#define REG_IN_URUN_BOYU            (REG_URUN_BLOK_BOYU * ENV_URUN_AZAMI)  /* 400 */
#define REG_URUN_ID                 0U  /* 0: bos slot                         */
#define REG_URUN_SKU_DURUM          1U  /* sku (ust), URUN_* (alt)             */
#define REG_URUN_DUGUM              2U  /* hucre; tasinirken 0xFFFF            */
#define REG_URUN_BAYRAK_TUTAN       3U  /* gorunur bayraklar (ust), tasiyan robot (alt) */
/* Urunun gercek bozuklugu (ENV_B_BOZUK) arayuze gitmez: yalnizca robotun
 * bildirdigi ya da kontrol istasyonunun buldugu (ENV_B_BOZUK_BILINEN). */
#define REG_URUN_GORUNUR_BAYRAK     (ENV_B_BOZUK_BILINEN | ENV_B_PAKETLI)

/* Is tablosu 1200-1584: 1200 = listelenen is sayisi, ardindan bos olmayan
 * isler tablodaki sirayla, is j = 1201 + 6j (j = 0..63). */
#define REG_IN_IS_TABAN             1200U
#define REG_IS_BLOK_BOYU            6U
#define REG_IN_IS_BOYU              (1U + (REG_IS_BLOK_BOYU * IS_AZAMI))  /* 385 */

/* ---- F6: ariza devri 1600-1631 -------------------------------------------- */
/* Sayaclar 16 bit, 0xFFFF'te doyar. Robot k'nin Dispatcher gorusu: 1616 + k
 * (tespit ust bayt DSP_TESPIT_*, kod alt bayt HNG_ARIZA_*). */
#define REG_IN_DEVIR_TABAN          1600U
#define REG_IN_DEVIR_BOYU           32U
#define REG_DV_ROBOT_ARIZA          0U  /* tespit edilen robot arizasi        */
#define REG_DV_KIRA_DOLDU           1U  /* kirasi dolan is                    */
#define REG_DV_DEVIR                2U  /* yeni robota atanan devir (FAILOVER) */
#define REG_DV_KURTARMA             3U  /* urun robottaydi: RESCUE            */
#define REG_DV_DEVIR_TAMAM          4U  /* urun hedefteydi: is tamam sayildi  */
#define REG_DV_DEVIR_BASARISIZ      5U  /* 3 devir: is FAILED                 */
#define REG_DV_ROBOT_DONEN          6U  /* onarilip yeniden aday              */
#define REG_DV_SON_DEVIR_MS         7U  /* tespitten atamaya, son devir       */
#define REG_DV_EN_UZUN_DEVIR_MS     8U
#define REG_DV_ARIZALI_MASKE        9U  /* bit k: Dispatcher robot k'yi arizali sayiyor */
#define REG_DV_STALE                10U /* eski epoch'la reddedilen yazma (16 bit) */
#define REG_DV_ARIZA_IZINLI         11U /* 1: SYS_KOMUT_ROBOT_ARIZA kabul edilir */
#define REG_DV_KENDI_TOPARLAMA      12U /* COMM / TAKILI robot kendini toparladi */
#define REG_DV_SERVIS_USTLENME      13U /* servis robotu talebi ustlendi      */
#define REG_DV_SERVIS_ONARIM        14U /* servis robotu onardi (SERVIS BITTI) */
#define REG_DV_EN_UZUN_SERVIS_DS    15U /* talepten onarima en uzun, 0.1 s    */
#define REG_DV_ROBOT                16U /* 16-31: robot k tespit/kod          */
#define REG_IS_ID                   0U
#define REG_IS_TUR_DURUM            1U  /* tur (ust), IS_* durum (alt)         */
#define REG_IS_SAHIP_ONCELIK        2U  /* sahip robot (ust, 0 yok), oncelik (alt) */
/* Oncelik bayti: ust 4 bit temel, alt 4 bit etkin (yaslanmayla yukselir). */
#define REG_IS_ONCELIK_KAYMA        4U
#define REG_IS_ONCELIK_MASKE        0x0FU
#define REG_IS_SIPARIS              3U
#define REG_IS_URUN                 4U
#define REG_IS_YAS_S                5U  /* olusturuldugundan beri, s           */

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
#define REG_ROBOT_URUN              14U /* tasinan urun (0 yok), F4      */
#define REG_ROBOT_HEDEF             15U /* gidilen hucre (0xFFFF yok), F4 */

/* ---- Holding register'lar (FC03, FC06, FC16) ----------------------------- */
#define REG_HR_TELEM_PERIOD_MS      0U  /* 2-1000 */
#define REG_HR_LOG_LEVEL            1U  /* HNG_LOG_* */
#define REG_HR_RNG_SEED             2U  /* 2-3, uint32; 0 = donanim RNG */
#define REG_HR_SAYISI               4U
/* F4 siparis komutu 10-12: FC16 ile tek istekte yazilir. COMMAND'a 1 / 2
 * yazmak komutu bir kez Dispatcher'a gonderir; COMMAND her zaman 0 okunur. */
#define REG_HR_ORDER_SKU            10U /* 0..5                         */
#define REG_HR_ORDER_KM             11U /* 1..2000                      */
#define REG_HR_COMMAND              12U /* DSP_KOMUT_SIPARIS 1, DSP_KOMUT_URUN_GETIR 2 */
#define REG_HR_SIPARIS_SAYISI       3U

/* F5 sistem komutu 20-22; SYS_KOMUT her zaman 0 okunur. Mod, CAPS ve
 * E-STOP kaldirma SafetyQueue uzerinden Safety gorevine gider; sonuc
 * guvenlik blogunda (REG_GV_SON_SONUC).
 * F7: RNG_SEED (2-3), siparis komutu (10-12) ve sistem komutu (20-22) duz
 * Modbus'tan yazilamaz (exception 02); yalnizca guvenli posta kutusu
 * (posta_kutusu.c, regmap_guvenli_yaz) yazar. Okuma serbesttir. */
#define REG_HR_SYS_KOMUT            20U
#define REG_HR_SYS_ARG1             21U
#define REG_HR_SYS_ARG2             22U
#define REG_HR_SYS_SAYISI           3U

#define SYS_KOMUT_YOK               0U
#define SYS_KOMUT_KARA_KUTU         1U  /* BLACKBOX_DUMP                       */
#define SYS_KOMUT_ESTOP_KALDIR      2U  /* ESTOP_RELEASE                       */
#define SYS_KOMUT_MOD               3U  /* MODE_SET: arg1 depo, arg2 mod       */
#define SYS_KOMUT_CAPS              4U  /* CAPS_OVERRIDE: arg1 robot k, arg2 maske */
#define SYS_KOMUT_ENJEKSIYON        5U  /* FAULT_INJECT: arg1 ENJ_* (debug)    */
#define SYS_KOMUT_ROBOT_ARIZA       6U  /* F6: arg1 robot k, arg2 HNG_ARIZA_* | HNG_ARIZA_KALICI (0 onar; debug, simulator) */
#define SYS_KOMUT_ZAMANLAMA_SIFIRLA 7U  /* F8: zamanlama tablosunu (1700-1819) sifirla */
#define SYS_KOMUT_SAYISI            8U

#define SYS_SONUC_YOK               0U
#define SYS_SONUC_TAMAM             1U
#define SYS_SONUC_RED               2U  /* NACK (gecersiz maske ...)           */
#define SYS_SONUC_DEGISMEDI         3U  /* zaten oyleydi                       */
#define SYS_SONUC_DOLU              4U  /* SafetyQueue dolu: tekrar deneyin    */
#define REG_KM_VARSAYILAN           10U
/* F7 guvenli posta kutusu istegi 1000-1070: 1000 cerceve boyu (bayt),
 * 1001-1070 cerceve baytlari (buyuk uclu paketli). Tek FC16 ile 1000'den
 * baslayarak tam yazilir; modbus_pdu.c posta_kutusu.c'ye verir. 0 okunur. */
#define REG_HR_SECURE_REQ           1000U
#define REG_HR_SECURE_REQ_BOYU      71U

/* Dokuman (HNG-F-02) 10 Hz der; robot adimi 2 ms oldugundan telemetri de
 * varsayilan 500 Hz'dir (kullanici karari 15.12.2026): harita her robot
 * adimini gorur. 16 robotta 446 B (12 + 416 + 2 + 16 etiket) x 500
 * = ~223 kB/s. */
#define REG_TELEM_PERIYOT_ASGARI    2U
#define REG_TELEM_PERIYOT_AZAMI     1000U
#define REG_TELEM_PERIYOT_VARSAYILAN 2U     /* 500 Hz */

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
    /* F4: regmap_f4_kodla doldurur */
    uint16_t dsp[REG_IN_DSP_BOYU];
    uint16_t siparis[REG_IN_SIPARIS_BOYU];
    uint16_t urun[REG_IN_URUN_BOYU];
    uint16_t isler[REG_IN_IS_BOYU];
    /* F5: sahibi kodlar (fault_regmap_kodla, guvenlik blogu) */
    uint16_t fault[REG_IN_FAULT_RECORD_BOYU];
    uint16_t guvenlik[REG_IN_GUVENLIK_BOYU];
    /* F6: regmap_f4_kodla doldurur */
    uint16_t devir[REG_IN_DEVIR_BOYU];
    /* F7: posta_kodla doldurur */
    uint16_t guvenli_yanit[REG_IN_SECURE_RESP_BOYU];
    uint16_t guvenli_sayac[REG_IN_SECURE_STAT_BOYU];
    uint16_t kripto_olcum[REG_IN_KRIPTO_OLCUM_BOYU];  /* kripto_olcum_kodla */
    uint16_t zamanlama[REG_IN_TIMING_TABLE_BOYU];     /* regmap_zamanlama_kodla (F8) */
} regmap_goruntu_t;

/* F4 ozetinin dispatcher / envanter disindaki kaynaklari. */
typedef struct
{
    uint32_t rampa_bos;
    uint32_t sarj_bos[HNG_DEPO_SAYISI];
    uint32_t kilit_zaman_asimi;
    uint32_t kilit_sira_ihlali;
    uint32_t kaynak_red;
    uint32_t fencing_red;
    uint32_t rez_engellenen;
    uint32_t komut_dusen;
    uint32_t askiya;            /* is tablosu: robotun askiya aldigi is */
    uint8_t  robot_ariza_izinli;/* F6: SYS_KOMUT_ROBOT_ARIZA acik        */
    uint32_t kendi_toparlama;   /* F6: robot sayaclarinin toplami        */
    uint32_t servis_ustlenme;
    uint32_t servis_onarim;
    uint32_t en_uzun_servis_ms;
} regmap_f4_ek_t;

typedef struct
{
    uint16_t telem_periyot_ms;
    uint16_t log_seviyesi;
    uint32_t rng_tohumu;
    uint8_t  estop_istendi;     /* coil 0: bir kez 1 olunca Modbus'tan 0 yapilamaz */
    uint8_t  telemetri_acik;    /* coil 1 */
    uint8_t  log_akisi_acik;    /* coil 2 */
    uint8_t  otomatik_stok;     /* coil 3 */
    uint8_t  siparis_sku;       /* HR 10 */
    uint16_t siparis_km;        /* HR 11 */
    uint8_t  komut;             /* HR 12: 0 yok; sahibi gonderip sifirlar */
    uint8_t  sys_komut;         /* HR 20: 0 yok; sahibi isleyip sifirlar  */
    uint16_t sys_arg1;          /* HR 21 */
    uint16_t sys_arg2;          /* HR 22 */
    uint8_t  enjeksiyon_izinli; /* 1: FAULT_INJECT kabul edilir (debug)   */
    uint8_t  robot_ariza_izinli;/* F6: 1: ROBOT_ARIZA kabul edilir (debug, simulator) */
    uint8_t  filo_uretimi_izinli;/* F7: 1: FILO_URET (RNG_SEED) kabul edilir (debug, simulator) */
} regmap_ayarlar_t;

/* Acilis degerleri: TELEM 100 ms, LOG INFO, tohum 0, TELEMETRY_ENABLE 1,
 * LOG_STREAM_ENABLE 1 (F5), AUTO_RESTOCK 1, ESTOP 0; siparis SKU 0, km 10,
 * komut yok; sistem komutu yok, enjeksiyon kapali (sahibi acar). */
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
 * gecersizse hicbiri yazilmaz. Duz Modbus yolu: korumali register'lar
 * (RNG_SEED, siparis ve sistem komutu) ve posta kutusu REG_HATA_ADRES. */
reg_sonuc_t regmap_holding_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris);
/* Kimligi dogrulanmis yol (yalnizca posta_kutusu.c): korumali register'lar
 * da yazilir. RNG_SEED (filo yeniden uretimi) yalnizca filo_uretimi_izinli
 * iken (debug derlemesi, simulator). */
reg_sonuc_t regmap_guvenli_yaz(regmap_ayarlar_t *a, uint16_t adres, uint16_t adet,
                               const uint16_t *giris);
/* deger: 0 veya 1. E-STOP coil'ine 1 yazmak kilitlenir; 0 yazmak (E-STOP
 * kaldirma) kimlik dogrulama ister (HNG-S-02, F7: guvenli posta kutusu),
 * bu yuzden E-STOP etkinken REG_HATA_DEGER doner. */
reg_sonuc_t regmap_coil_yaz(regmap_ayarlar_t *a, uint16_t adres, uint8_t deger);

/* F4 bloklarini goruntuye kodlar. t / urunler / e NULL ise ilgili blok
 * sifirlanir (kopya alinamadi). simdi_ms: siparis ve is surelerinin
 * hesaplandigi an. */
/* F8 zamanlama tablosu (1700-1819); o NULL ise sifirlar. */
void regmap_zamanlama_kodla(uint16_t d[REG_IN_TIMING_TABLE_BOYU], const wcet_ozet_t *o);

void regmap_f4_kodla(regmap_goruntu_t *g, const dsp_ozet_t *o, const is_tablosu_t *t,
                     const urun_t urunler[ENV_URUN_AZAMI], const env_ozet_t *e,
                     const regmap_f4_ek_t *ek, uint32_t simdi_ms);

/* Bir robot kaydini 16 register'lik bloga kodlar (PC'deki cozucuyle
 * karsilastirmak icin ayrica disari acik). */
void regmap_robot_kodla(const robot_t *r, uint16_t etkin_yetenek, uint16_t hb_yasi_ms,
                        uint16_t blok[REG_ROBOT_BLOK_BOYU]);

#endif /* REGMAP_H */
