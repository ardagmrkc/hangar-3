#include "FreeRTOS.h"
#include "task.h"
#include "fault.h"
#include <stdint.h>

/* FreeRTOS heap'i (heap_4.c bu diziyi kullanir, configAPPLICATION_ALLOCATED_HEAP = 1).
 * ".axi_sram" bolumu, linker dosyasinda AXI SRAM'e (0x24000000) yerlestirilir.
 * __no_init: heap_4 kendi yapilarini kurar; heap acilista sifirlanmaz.
 * Boyut (configTOTAL_HEAP_SIZE, 64 KB) yalnizca Plus-TCP soketleri ve olay
 * gruplari icindir; uygulama nesneleri statik. */
#pragma data_alignment = 8
__no_init uint8_t ucHeap[configTOTAL_HEAP_SIZE] @ ".axi_sram";

/* Bir gorev yiginini tasirdiginda cagrilir (configCHECK_FOR_STACK_OVERFLOW = 2:
 * yigin sonundaki 16 baytlik desen bozulmus ya da SP sinirin disinda).
 * F5: fault kaydina STACK_OVF tipi ve gorev adi yazilir, sistem resetlenir. */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    fault_yigin_tasmasi(pcTaskName);
}

/* pvPortMalloc() bellek bulamadiginda cagrilir (configUSE_MALLOC_FAILED_HOOK = 1). */
void vApplicationMallocFailedHook(void)
{
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
        /* dur: configTOTAL_HEAP_SIZE yetersiz */
    }
}
