#ifndef MPU_CONFIG_H
#define MPU_CONFIG_H

/* HANGAR-3 bellek haritasi ve MPU bolgeleri (tasarim dokumani "Bellek haritasi").
 * Adresler linker dosyasiyla ayni olmalidir: EWARM/stm32h753zi_flash.icf.
 *
 *   Adres       Boyut   Bellek        Kullanim                          Onbellek
 *   0x00000000   64 KB  ITCM          .textrw, F8 kontrol/planlama kodu  yok (TCM)
 *                       ilk 1 KB      NULL korumasi (MPU: erisim yok)
 *   0x08000000    2 MB  Flash         kod, sabitler, vektor tablosu      I + D
 *   0x20000000  128 KB  DTCM          degiskenler, statik gorev          yok (TCM)
 *                                     yiginlari, CSTACK, robot baglami
 *                                     ve planlayici yuvalari (F8)
 *   0x24000000  512 KB  AXI SRAM      FreeRTOS heap (.axi_sram), tablolar WB-WA
 *                                     servis yiginlari (.axi_bss, F8)
 *   0x30000000  128 KB  SRAM1 (D2)    DMA bolgesi (MPU: onbelleksiz)
 *                       ilk 1 KB      ETH DMA tanimlayicilari (MPU: Device)
 *                       sonrasi       ETH paket tamponlari, .dma_buffer
 *   0x30020000  160 KB  SRAM2 + SRAM3 genel (.sram)                       WB-WA
 *   0x38000000   64 KB  SRAM4 (D3)    genel (.sram)                       WB-WA
 *   0x38800000    4 KB  Backup SRAM   .backup_sram (kullanilmiyor)        WB-WA
 *
 * Ethernet DMA (D2 alani) DTCM'e erisemez; bu yuzden DMA'nin dokundugu her
 * sey SRAM1'dedir. Ethernet ~38 KB kullanir; SRAM1'in kalani ileride baska
 * DMA tamponlari (.dma_buffer) icindir. SRAM2/3 onbellekli kalir: hepsini
 * onbelleksiz yapmak oraya konacak CPU verisini yavaslatirdi. */

/* ITCM'in basi: NULL isaretci erisimlerini yakalamak icin bos birakilir. */
#define MPU_NULL_KORUMA_BOYUT   0x400UL         /* 1 KB                      */

/* DMA bolgesi: SRAM1 tamami. MPU bolge tabani boyutuna hizali olmalidir. */
#define DMA_SRAM_TABAN          0x30000000UL
#define DMA_SRAM_BOYUT          0x20000UL       /* 128 KB                    */

/* ETH DMA tanimlayicilari: DMA bolgesinin ilk 1 KB'i. */
#define ETH_DESC_TABAN          DMA_SRAM_TABAN
#define ETH_DESC_BOYUT          0x400UL         /* 1 KB                      */

/* Cortex-M7 cache satiri: DMA tamponlari buna hizali ve katlari olmali. */
#define CACHE_SATIRI            32UL

/* MPU bolge numaralari. Cakisan adreslerde numarasi buyuk olan gecerlidir.
 * STM32H7'deki Cortex-M7 MPU'sunda 16 bolge var (0..15). */
#define MPU_BOLGE_ARKAPLAN      0U   /* 4 GB, 0x60000000-0xDFFFFFFF erisim yok  */
#define MPU_BOLGE_NULL          1U   /* 0x00000000, 1 KB, erisim yok            */
#define MPU_BOLGE_DMA           2U   /* SRAM1 128 KB, Normal onbelleksiz        */
#define MPU_BOLGE_ETH_DESC      3U   /* SRAM1 ilk 1 KB, Device paylasilan       */
/* 4..14 bos. 15 (en yuksek oncelik) ileride gorev yigini korumasina ayrildi
 * (dokuman "Ileri seviye: donanim stack korumasi"). */

/* MPU'yu ayarlar ve acar. SCB_EnableICache/DCache'ten ONCE cagrilmalidir:
 * cache acikken bir bolgenin ozniteligini degistirmek, o bolgeye ait kirli
 * cache satirlarini belirsiz durumda birakir. */
void mpu_config(void);

/* Linker yerlesimini ve MPU bolgelerini denetler; yanlissa configASSERT ile
 * durur:
 *   - .RxDescripSection / .TxDescripSection  -> ETH_DESC bolgesinde
 *   - .EthBuffersSection                     -> DMA bolgesinde, tanimlayicilardan
 *                                               sonra, 32 bayta hizali
 *   - MPU acik ve her bolgenin RBAR/RASR'si (ENABLE biti dahil) donanimdan
 *     geri okundugunda tablodaki degere esit */
void mpu_yerlesimi_dogrula(void);

#endif /* MPU_CONFIG_H */
