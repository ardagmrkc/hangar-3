/* Ethernet alt seviye (MSP) ayarlari ve HAL zaman tabani.
 *
 * HAL_ETH_Init() (Plus-TCP surucusu, IP gorevinin icinden) once bu dosyadaki
 * HAL_ETH_MspInit()'i cagirir: saatler, RMII pinleri ve kesme burada acilir.
 * HAL GPIO kullanilmaz; register seviyesinde yazildi.
 *
 * NUCLEO-H753ZI (MB1364) RMII baglantilari, PHY: LAN8742A (MDIO adresi 0).
 * PHY 50 MHz REF_CLK'yi kendisi uretir ve PA1'e verir. Hepsi AF11:
 *   PA1  REF_CLK    PA2  MDIO     PA7  CRS_DV
 *   PC1  MDC        PC4  RXD0     PC5  RXD1
 *   PG11 TX_EN      PG13 TXD0     PB13 TXD1 */
#include "stm32h7xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"

#if (configTICK_RATE_HZ != 1000)
#error "HAL_GetTick 1 ms adim varsayar: configTICK_RATE_HZ 1000 olmali"
#endif

#define ETH_AF          11U
#define GPIO_HIZ_YUKSEK 2U      /* OSPEEDR: 50 MHz RMII icin yeterli */

static void eth_pin_ayarla(GPIO_TypeDef *port, uint32_t pin)
{
    uint32_t const k2 = pin * 2U;
    uint32_t const af_reg = pin >> 3U;
    uint32_t const af_kay = (pin & 7U) * 4U;

    port->AFR[af_reg] = (port->AFR[af_reg] & ~(0xFUL << af_kay)) | (ETH_AF << af_kay);
    port->OSPEEDR = (port->OSPEEDR & ~(3UL << k2)) | (GPIO_HIZ_YUKSEK << k2);
    port->OTYPER &= ~(1UL << pin);                  /* push-pull   */
    port->PUPDR &= ~(3UL << k2);                    /* pull yok    */
    port->MODER = (port->MODER & ~(3UL << k2)) | (2UL << k2);   /* AF modu */
}

void HAL_ETH_MspInit(ETH_HandleTypeDef *heth)
{
    if (heth->Instance == ETH)
    {
        RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN |
                        RCC_AHB4ENR_GPIOCEN | RCC_AHB4ENR_GPIOGEN;
        (void)RCC->AHB4ENR;

        eth_pin_ayarla(GPIOA, 1U);     /* REF_CLK */
        eth_pin_ayarla(GPIOA, 2U);     /* MDIO    */
        eth_pin_ayarla(GPIOA, 7U);     /* CRS_DV  */
        eth_pin_ayarla(GPIOC, 1U);     /* MDC     */
        eth_pin_ayarla(GPIOC, 4U);     /* RXD0    */
        eth_pin_ayarla(GPIOC, 5U);     /* RXD1    */
        eth_pin_ayarla(GPIOG, 11U);    /* TX_EN   */
        eth_pin_ayarla(GPIOG, 13U);    /* TXD0    */
        eth_pin_ayarla(GPIOB, 13U);    /* TXD1    */

        /* MAC, TX ve RX saatleri (AHB1, D2 alani). RMII secimini
         * (SYSCFG_PMCR.EPIS) HAL_ETH_Init bu fonksiyondan sonra yapar. */
        RCC->AHB1ENR |= RCC_AHB1ENR_ETH1MACEN | RCC_AHB1ENR_ETH1TXEN | RCC_AHB1ENR_ETH1RXEN;
        (void)RCC->AHB1ENR;

        /* ETH kesmesi FreeRTOS API'si cagirir (portYIELD_FROM_ISR, bildirim):
         * onceligi configMAX_SYSCALL (5) veya daha dusuk (sayica >= 5) olmali.
         * TIM3 (oncelik 1) bundan etkilenmez. */
        NVIC_SetPriority(ETH_IRQn, configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY);
        NVIC_EnableIRQ(ETH_IRQn);
    }
}

/* HAL'in zaman tabani: FreeRTOS tick sayaci (1 kHz = 1 ms).
 * stm32h7xx_hal.c'deki __weak HAL_GetTick() yerine bu kullanilir; boylece
 * HAL_InitTick()/SysTick'e gerek kalmaz (SysTick FreeRTOS'undur).
 * Not: zamanlayici baslamadan once 0 doner; HAL zaman asimli fonksiyonlari
 * (HAL_ETH_Init vb.) yalnizca gorevlerden cagrilir. */
uint32_t HAL_GetTick(void)
{
    uint32_t tik;

    if (__get_IPSR() != 0U)
    {
        tik = (uint32_t)xTaskGetTickCountFromISR();
    }
    else
    {
        tik = (uint32_t)xTaskGetTickCount();
    }

    return tik;
}
