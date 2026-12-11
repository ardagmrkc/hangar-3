/*
 * filo.c - robot tablosunun sahibi (firmware)
 */
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_IP.h"        /* xApplicationGetRandomNumber */
#include "filo.h"
#include "fleet_gen.h"

#define RNG_DENEME_AZAMI    16U

/* Robot tablosu AXI SRAM'de durabilir; dokumandaki yerlesim: "AXI SRAM:
 * FreeRTOS heap, robot ve is tablolari". F2'de kucuk oldugu icin DTCM'de. */
static robot_t  robotlar[HNG_AZAMI_ROBOT];
static uint8_t  robot_sayisi;
static uint32_t kullanilan_tohum;

void filo_baslat(uint32_t tohum)
{
    uint32_t t = tohum;
    uint32_t deneme;

    for (deneme = 0U; (t == 0U) && (deneme < RNG_DENEME_AZAMI); deneme++)
    {
        if (xApplicationGetRandomNumber(&t) == pdFALSE)
        {
            t = 0U;
        }
    }
    configASSERT(t != 0U);

    kullanilan_tohum = t;
    robot_sayisi = filo_uret(t, robotlar);
}

uint8_t filo_kopyala(robot_t hedef[HNG_AZAMI_ROBOT])
{
    uint8_t k;

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        taskENTER_CRITICAL();
        hedef[k] = robotlar[k];
        taskEXIT_CRITICAL();
    }
    return robot_sayisi;
}

uint32_t filo_tohumu(void)
{
    return kullanilan_tohum;
}
