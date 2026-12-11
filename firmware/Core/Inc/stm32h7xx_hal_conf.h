/* STM32H7 HAL yapilandirmasi (stm32h7xx_hal_conf.h)
 *
 * Bu projede HAL yalnizca FreeRTOS-Plus-TCP'nin STM32 Ethernet surucusu icin
 * kullanilir: ETH cevre birimi ve onun cagirdigi birkac RCC/CORTEX fonksiyonu.
 * Uygulamanin geri kalani (saat, PWM, GPIO, MPU, RNG) register seviyesindedir.
 *
 * Kaynak: ST stm32h7xx-hal-driver v1.11.7, Inc/stm32h7xx_hal_conf_template.h
 * (sadece gereken moduller acik birakildi, ayarlar ayni sirada). */
#ifndef STM32H7xx_HAL_CONF_H
#define STM32H7xx_HAL_CONF_H

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- */
/* Acik moduller                                                              */
/* ------------------------------------------------------------------------- */
#define HAL_MODULE_ENABLED
#define HAL_CORTEX_MODULE_ENABLED   /* HAL_NVIC_EnableIRQ (ETH surucusu)            */
#define HAL_RCC_MODULE_ENABLED      /* HAL_RCC_GetHCLKFreq (MDIO saat bolucusu)     */
#define HAL_GPIO_MODULE_ENABLED     /* yalnizca baslik: hal_rcc.c MCO kodu ister    */
#define HAL_FLASH_MODULE_ENABLED    /* yalnizca baslik: hal_rcc.c gecikme makrolari */
#define HAL_ETH_MODULE_ENABLED      /* Plus-TCP STM32 surucusu zorunlu kilar        */

/* ------------------------------------------------------------------------- */
/* Osilator degerleri (HAL_RCC_GetSysClockFreq hesabi icin)                   */
/* ------------------------------------------------------------------------- */
#if !defined(HSE_VALUE)
  #define HSE_VALUE              (5000000UL)   /* ST-LINK MCO HSE/5, bypass       */
#endif
#if !defined(HSE_STARTUP_TIMEOUT)
  #define HSE_STARTUP_TIMEOUT    (100UL)
#endif
#if !defined(CSI_VALUE)
  #define CSI_VALUE              (4000000UL)
#endif
#if !defined(HSI_VALUE)
  #define HSI_VALUE              (64000000UL)
#endif
#if !defined(LSE_VALUE)
  #define LSE_VALUE              (32768UL)
#endif
#if !defined(LSE_STARTUP_TIMEOUT)
  #define LSE_STARTUP_TIMEOUT    (5000UL)
#endif
#if !defined(LSI_VALUE)
  #define LSI_VALUE              (32000UL)
#endif
#if !defined(EXTERNAL_CLOCK_VALUE)
  #define EXTERNAL_CLOCK_VALUE   (12288000UL)
#endif

/* ------------------------------------------------------------------------- */
/* Sistem                                                                     */
/* ------------------------------------------------------------------------- */
#define VDD_VALUE                (3300UL)
/* HAL_Init()/HAL_InitTick() cagrilmaz: HAL'in zaman tabani FreeRTOS tick'idir
 * (bkz. eth_msp.c, HAL_GetTick). Deger yalnizca derleme icin gereklidir. */
#define TICK_INT_PRIORITY        (0x0FUL)
#define USE_RTOS                 0             /* H7 HAL'de desteklenmez, 0 kalmali */
#define USE_SD_TRANSCEIVER       0U
#define USE_SPI_CRC              0U
#define USE_FLASH_ECC            0U
#define USE_SDIO_TRANSCEIVER     0U
#define SDIO_MAX_IO_NUMBER       7U

/* Kayit edilebilir geri cagirmalar kapali: Plus-TCP surucusu
 * HAL_ETH_RxCpltCallback vb. fonksiyonlari dogrudan tanimlar (weak olanlari ezer). */
#define USE_HAL_ETH_REGISTER_CALLBACKS   0U

/* ------------------------------------------------------------------------- */
/* Ethernet                                                                   */
/* ------------------------------------------------------------------------- */
/* DMA tanimlayici sayilari. Tanimlayicilar SRAM3'un ilk 1 KB'ina yerlesir
 * (linker: ETH_DESC_region); 4 + 4 adet x 24 bayt = 192 bayt.
 * ETH_MAC_ADDRx kullanilmaz: MAC adresi ag.c'de cihaz UID'sinden uretilir. */
#define ETH_TX_DESC_CNT          4U
#define ETH_RX_DESC_CNT          4U

/* ------------------------------------------------------------------------- */
/* Modul basliklari                                                           */
/* ------------------------------------------------------------------------- */
#ifdef HAL_RCC_MODULE_ENABLED
  #include "stm32h7xx_hal_rcc.h"
#endif
#ifdef HAL_GPIO_MODULE_ENABLED
  #include "stm32h7xx_hal_gpio.h"
#endif
#ifdef HAL_FLASH_MODULE_ENABLED
  #include "stm32h7xx_hal_flash.h"
#endif
#ifdef HAL_ETH_MODULE_ENABLED
  /* FreeRTOS-Plus-TCP icindeki kopya:
   * source/portable/NetworkInterface/STM32/Drivers/H7/stm32h7xx_hal_eth.h */
  #include "stm32h7xx_hal_eth.h"
#endif
#ifdef HAL_CORTEX_MODULE_ENABLED
  #include "stm32h7xx_hal_cortex.h"
#endif

/* ------------------------------------------------------------------------- */
/* assert_param                                                               */
/* ------------------------------------------------------------------------- */
/* #define USE_FULL_ASSERT    1 */
#ifdef USE_FULL_ASSERT
  #define assert_param(expr) ((expr) ? (void)0U : assert_failed((uint8_t *)__FILE__, __LINE__))
  void assert_failed(uint8_t *file, uint32_t line);
#else
  #define assert_param(expr) ((void)0U)
#endif

#ifdef __cplusplus
}
#endif

#endif /* STM32H7xx_HAL_CONF_H */
