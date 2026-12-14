/*
 * zaman.c - TIM2: 1 MHz serbest sayac (bkz. zaman.h)
 */
#include "stm32h7xx.h"
#include "zaman.h"

#if ((ZAMAN_APB1_TIM_HZ / ZAMAN_HZ) - 1UL) > 0xFFFFUL
#error "TIM2 PSC 16 bite sigmiyor"
#endif

void zaman_baslat(void)
{
    if ((RCC->APB1LENR & RCC_APB1LENR_TIM2EN) == 0U)
    {
        RCC->APB1LENR |= RCC_APB1LENR_TIM2EN;
        (void)RCC->APB1LENR;                    /* saat etkinlesme gecikmesi */
        TIM2->CR1 = 0U;
        TIM2->PSC = (ZAMAN_APB1_TIM_HZ / ZAMAN_HZ) - 1UL;
        TIM2->ARR = 0xFFFFFFFFUL;
        TIM2->CNT = 0U;
        TIM2->EGR = TIM_EGR_UG;                 /* PSC'yi hemen yukle */
        TIM2->SR = 0U;
        TIM2->CR1 = TIM_CR1_CEN;
    }
}

uint32_t zaman_us(void)
{
    return TIM2->CNT;
}
