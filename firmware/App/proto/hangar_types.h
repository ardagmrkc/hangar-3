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
#define HNG_TIP_INVENTORY       0x60U
#define HNG_TIP_ESTOP           0x7FU
#define HNG_TIP_ACK             0x80U   /* ACK / NACK */
#define HNG_TIP_LOG_RECORD      0x90U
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

#endif /* HANGAR_TYPES_H */
