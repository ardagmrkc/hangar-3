/*
 * hangar_types.h - HANGAR-3 protokol sabitleri
 *
 * Kaynak: HANGAR-3 sistem tasarim dokumani, "UDP cercevesi (surum 2,
 * big-endian)" ve "Mesaj tipleri" tablolari. Kablo uzerindeki tum degerler
 * burada tanimlidir; baska dosyada sihirli sayi kullanilmaz.
 */
#ifndef HANGAR_TYPES_H
#define HANGAR_TYPES_H

#include <stdint.h>

/* ---- Cerceve duzeni -----------------------------------------------------
 *  Ofset  Boyut  Alan
 *  0      2      SYNC     A5 5A
 *  2      1      VER      02
 *  3      1      TYPE     HNG_TIP_*
 *  4      1      SRC      HNG_DUGUM_*
 *  5      1      DST      HNG_DUGUM_* / HNG_HEDEF_*
 *  6      1      FLAGS    HNG_BAYRAK_*
 *  7      1      RSV      gonderirken 00, alirken yok sayilir
 *  8      2      SEQ
 *  10     2      LEN      yuk uzunlugu
 *  12     N      PAYLOAD
 *  12+N   2      CRC16    VER'den yukun sonuna kadar (crc16.h)
 *  14+N   16     TAG      yalnizca FLAGS.AUTH = 1 ise (GMAC, F7)
 */
#define HNG_SYNC0               0xA5U
#define HNG_SYNC1               0x5AU
#define HNG_SURUM               0x02U

#define HNG_OFS_SYNC            0U
#define HNG_OFS_VER             2U
#define HNG_OFS_TYPE            3U
#define HNG_OFS_SRC             4U
#define HNG_OFS_DST             5U
#define HNG_OFS_FLAGS           6U
#define HNG_OFS_RSV             7U
#define HNG_OFS_SEQ             8U
#define HNG_OFS_LEN             10U
#define HNG_OFS_YUK             12U

#define HNG_BASLIK_BOYU         12U     /* SYNC .. LEN */
#define HNG_CRC_BOYU            2U
#define HNG_ETIKET_BOYU         16U

/* Tek Ethernet cercevesine parcalanmadan sigan UDP yuku: 1500 - 20 - 8.
 * Plus-TCP parcali paketleri attigi icin bir cerceve bunu asamaz. */
#define HNG_UDP_AZAMI           1472U

/* Yuk siniri, etiketli cercevenin de 1472'ye sigacagi sekilde secildi:
 * 1472 - 12 - 2 - 16 = 1442. Etiketsiz cerceve de ayni sinira tabidir;
 * boylece bir yukun sigip sigmamasi AUTH bayragina bagli olmaz. */
#define HNG_AZAMI_YUK           (HNG_UDP_AZAMI - HNG_BASLIK_BOYU - HNG_CRC_BOYU - HNG_ETIKET_BOYU)

/* ---- TYPE: mesaj tipleri ----------------------------------------------- */
#define HNG_TIP_HEARTBEAT       0x01U
#define HNG_TIP_TELEMETRY       0x02U   /* robot basina 26 bayt */
#define HNG_TIP_ORDER_NEW       0x10U
#define HNG_TIP_ORDER_STATUS    0x11U
#define HNG_TIP_TASK_ASSIGN     0x20U   /* epoch ile */
#define HNG_TIP_TASK_ACK        0x21U
#define HNG_TIP_TASK_DONE       0x22U   /* TASK_DONE / TASK_FAIL */
#define HNG_TIP_PROGRESS        0x23U   /* checkpoint + lease */
#define HNG_TIP_MOVE_PKG        0x30U
#define HNG_TIP_MODE_SET        0x40U
#define HNG_TIP_CAPS_OVERRIDE   0x41U
#define HNG_TIP_HAZARD_REPORT   0x50U
#define HNG_TIP_FAULT_REPORT    0x51U
#define HNG_TIP_SERVIS          0x52U   /* F6: servis robotu <-> arizali robot */
#define HNG_TIP_INVENTORY       0x60U
#define HNG_TIP_ESTOP           0x7FU
#define HNG_TIP_ACK             0x80U   /* ACK / NACK */
#define HNG_TIP_LOG_RECORD      0x90U
/* F7 guvenli posta kutusu: dokumanin tablosunda kodu olmayan komutlar */
#define HNG_TIP_SISTEM          0xA0U   /* BLACKBOX_DUMP, FAULT_INJECT, ROBOT_ARIZA */
#define HNG_TIP_FILO_URET       0xA1U   /* filo yeniden uretimi (tohum, debug)      */
#define HNG_TIP_STATS           0xF0U

/* ---- SRC / DST: dugum adresleri ---------------------------------------- */
#define HNG_DUGUM_PC            0x00U
#define HNG_DUGUM_STM32         0x01U   /* STM32 cekirdek */
#define HNG_DUGUM_ROBOT_ILK     0x10U   /* robotlar 0x10 .. 0x1F */
#define HNG_DUGUM_ROBOT_SON     0x1FU
#define HNG_HEDEF_DEPO_A        0xFAU   /* depo gruplari */
#define HNG_HEDEF_DEPO_B        0xFBU
#define HNG_HEDEF_DEPO_C        0xFCU
#define HNG_HEDEF_HERKES        0xFFU

/* ---- FLAGS ------------------------------------------------------------- */
#define HNG_BAYRAK_AUTH         0x01U   /* bit0: cercevenin sonunda GMAC etiketi var */
#define HNG_BAYRAK_ACK_REQ      0x02U   /* bit1: alici ACK gondermeli */

/* ---- Durum kodlari (ICD) -------------------------------------------------
 * Dokuman bu alanlarin adlarini verir ama sayisal degerlerini vermez;
 * degerler burada sabitlenir ve docs/icd.md ile GUI (Hangar.Core) ayni
 * degerleri kullanir. Modbus register'larinda ve UDP yukunde boyle gecer. */

/* Robot tipleri (robot_t.type) - dokuman "Robot tipleri" tablosu */
#define HNG_ROBOT_GEZGIN        0U
#define HNG_ROBOT_TASIYICI      1U
#define HNG_ROBOT_AGIR          2U      /* AGIR TASIYICI */
#define HNG_ROBOT_HAZMAT        3U
#define HNG_ROBOT_SAYIM         4U      /* drone */
#define HNG_ROBOT_KONTROL       5U      /* sabit */
#define HNG_ROBOT_YUKLEYICI     6U      /* rampada */
#define HNG_ROBOT_SERVIS        7U      /* F6: arizali robotu onarir (dokuman disi) */
#define HNG_ROBOT_TIP_SAYISI    8U

/* Yetenek bitleri (caps, caps_override, eff_caps, req_caps) */
#define HNG_CAP_MOVE            0x0001U
#define HNG_CAP_SCAN            0x0002U
#define HNG_CAP_DETECT          0x0004U
#define HNG_CAP_CARRY           0x0008U
#define HNG_CAP_HEAVY           0x0010U
#define HNG_CAP_HAZMAT          0x0020U
#define HNG_CAP_COUNT           0x0040U
#define HNG_CAP_INSPECT         0x0080U
#define HNG_CAP_LOAD            0x0100U
#define HNG_CAP_SERVIS          0x0200U /* F6: robot onarimi (yalnizca SERVIS) */
#define HNG_CAP_HEPSI           0xFFFFU /* caps_override varsayilani */

/* Robot durumu (robot_t.state) */
#define HNG_RDURUM_IDLE         0U
#define HNG_RDURUM_MOVING       1U
#define HNG_RDURUM_WORKING      2U
#define HNG_RDURUM_CHARGING     3U
#define HNG_RDURUM_FAULT        4U
#define HNG_RDURUM_STOPPED      5U

/* Robot ariza kodu (robot_t.fault_code, HEARTBEAT ve FAULT_REPORT; F6) */
#define HNG_ARIZA_YOK           0U
#define HNG_ARIZA_MOTOR         1U      /* hareket edemez, heartbeat surer, bildirir */
#define HNG_ARIZA_BATARYA       2U      /* batarya aniden %0, bildirir          */
#define HNG_ARIZA_COMM          3U      /* iletisim yok: heartbeat ve mesaj kesilir */
#define HNG_ARIZA_TAKILI        4U      /* is programi takildi: heartbeat surer,
                                         * bildirim yok (kira ile yakalanir)   */
#define HNG_ARIZA_SAYISI        5U
/* F6: enjeksiyonda koda eklenen bayrak (Modbus ROBOT_ARIZA arg2): ariza
 * kalicidir, COMM / TAKILI robot kendini toparlayamaz, servis gerekir. */
#define HNG_ARIZA_KALICI        0x40U

/* F6 SERVIS mesaji (0x52) islemleri */
#define HNG_SERVIS_USTLEN       1U      /* servis robotu arizali robotu ustlendi */
#define HNG_SERVIS_BASLA        2U      /* yanina vardi, onarima basladi         */
#define HNG_SERVIS_BITTI        3U      /* onarildi                              */
#define HNG_SERVIS_BIRAK        4U      /* vazgecti (robot kendini toparladi ...) */

/* F6 onarimi yapan (EVT_ROBOT_ARIZA, onarimda) */
#define HNG_ONARIM_ELLE         0U      /* Modbus ROBOT_ARIZA kod 0 (GUI, betik) */
#define HNG_ONARIM_KENDI        1U      /* COMM / TAKILI: robot kendini toparladi */
#define HNG_ONARIM_SERVIS       2U      /* servis robotu onardi                  */

/* Depolar (robot_t.depot) ve depo modlari (DEPOT_MODE_A/B/C) */
#define HNG_DEPO_A              0U
#define HNG_DEPO_B              1U
#define HNG_DEPO_C              2U
#define HNG_DEPO_SAYISI         3U
#define HNG_MOD_NORMAL          0U
#define HNG_MOD_YANGIN          1U
#define HNG_MOD_SIZINTI         2U
#define HNG_MOD_BAKIM           3U

/* Sistem durumu (SYSTEM_STATE) */
#define HNG_SISTEM_INIT         0U
#define HNG_SISTEM_RUN          1U
#define HNG_SISTEM_ESTOP        2U
#define HNG_SISTEM_SAFE         3U

/* Son reset nedeni (LAST_RESET_CAUSE) */
#define HNG_RESET_POR           0U      /* guc acilisi / brown-out          */
#define HNG_RESET_PIN           1U      /* NRST (kart RESET dugmesi)        */
#define HNG_RESET_IWDG          2U      /* bagimsiz watchdog                */
#define HNG_RESET_SW            3U      /* NVIC_SystemReset / debugger      */
#define HNG_RESET_FAULT         4U      /* fault kaydiyla reset (F5)        */

/* Log seviyesi (LOG_LEVEL) */
#define HNG_LOG_ERROR           0U
#define HNG_LOG_WARN            1U
#define HNG_LOG_INFO            2U
#define HNG_LOG_DEBUG           3U

#endif /* HANGAR_TYPES_H */
