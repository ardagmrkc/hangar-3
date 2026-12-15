#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* FreeRTOS-Kernel V11.3.3 yapilandirmasi - NUCLEO-H753ZI (Cortex-M7 @ 480 MHz).
 *
 * Port: portable/IAR/ARM_CM4F. STM32H753'teki Cortex-M7 cekirdegi r1p1'dir
 * (stm32h753xx.h: __CM7_REV = 0x0101); FreeRTOS, r0p1 disindaki M7'ler icin
 * ARM_CM4F portunu onerir (portable/IAR/ARM_CM7/ReadMe.txt).
 *
 * Bu dosya IAR assembler'i tarafindan da okunur (portasm.s icinden):
 * buraya yalnizca #define yazilmali, C bildirimi (extern, typedef) yazilmamali.
 *
 * HANGAR-3 kurallari (tasarim dokumani):
 *   - 13 oncelik seviyesi; gorev oncelikleri/yiginlari Core/Inc/gorev_tablosu.h
 *   - uygulama nesneleri ...Static API ile olusturulur; dinamik bellek yalnizca
 *     FreeRTOS-Plus-TCP icin acik (soketler, olay gruplari)
 *   - FromISR API'si cagiran kesmelerin onceligi >= 5 (0x50). */

/* ---- Donanim --------------------------------------------------------------- */
/* SysTick cekirdek saatiyle (480 MHz) calisir. HSE yerine HSI yedegi devreye
 * girse bile SYSCLK yine 480 MHz'dir (bkz. system_clock.c). */
#define configCPU_CLOCK_HZ                         ( ( unsigned long ) 480000000 )
#define configTICK_RATE_HZ                         1000      /* 1 tick = 1 ms */

/* ---- Zamanlama ------------------------------------------------------------- */
#define configUSE_PREEMPTION                       1
#define configUSE_TIME_SLICING                     1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION    1         /* CLZ komutu (en fazla 32 oncelik) */
#define configUSE_TICKLESS_IDLE                    0
#define configMAX_PRIORITIES                       14        /* 0 = idle ... 13 = Safety */
#define configMINIMAL_STACK_SIZE                   256       /* kelime (word) = 1 KB; idle yigini */
#define configMAX_TASK_NAME_LEN                    16
#define configTICK_TYPE_WIDTH_IN_BITS              TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                    1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES      1
#define configQUEUE_REGISTRY_SIZE                  8         /* C-SPY RTOS eklentisinde kuyruk adlari */
#define configENABLE_BACKWARD_COMPATIBILITY        0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS    1         /* 0: tutulan kilit maskesi (App/diag/kilit.c) */
#define configUSE_MINI_LIST_ITEM                   1
#define configSTACK_DEPTH_TYPE                     size_t
#define configMESSAGE_BUFFER_LENGTH_TYPE           size_t
#define configUSE_NEWLIB_REENTRANT                 0

/* ---- Yazilim zamanlayicilari ---------------------------------------------- */
#define configUSE_TIMERS                           1
/* Tmr Svc: oncelik 7, yigin 384 kelime (gorev_tablosu.h bunlari denetler). */
#define configTIMER_TASK_PRIORITY                  7
#define configTIMER_TASK_STACK_DEPTH               384
#define configTIMER_QUEUE_LENGTH                   10

/* ---- Event group / stream buffer (Plus-TCP soket katmani event group kullanir) */
#define configUSE_EVENT_GROUPS                     1
#define configUSE_STREAM_BUFFERS                   1

/* ---- Bellek ------------------------------------------------------------------
 * Statik: uygulama gorevleri, idle/timer gorevleri (cekirdek saglar), IP ve
 * EMAC gorevleri (Plus-TCP statik surumu secer). Yiginlar ve TCB'ler .bss'te,
 * yani DTCM'de (0 bekleme, onbelleksiz); bellek kullanimi map dosyasindan okunur.
 * Dinamik (heap_4): yalnizca Plus-TCP soketleri ve olay gruplari. Dizi
 * (ucHeap) freertos_hooks.c'de AXI SRAM'e (0x24000000) yerlestirilir; 64 KB,
 * F2'deki Modbus TCP pencereleri dahil yeterli. AXI SRAM'in kalani tablolar icin. */
#define configSUPPORT_STATIC_ALLOCATION            1
#define configKERNEL_PROVIDED_STATIC_MEMORY        1
#define configSUPPORT_DYNAMIC_ALLOCATION           1
#define configTOTAL_HEAP_SIZE                      ( ( size_t ) ( 64U * 1024U ) )
#define configAPPLICATION_ALLOCATED_HEAP           1
#define configSTACK_ALLOCATION_FROM_SEPARATE_HEAP  0
#define configHEAP_CLEAR_MEMORY_ON_FREE            0
#define configENABLE_HEAP_PROTECTOR                0

/* ---- Kesme oncelikleri ------------------------------------------------------
 * STM32H7'de 4 oncelik biti var (0 = en yuksek, 15 = en dusuk).
 *   0..4  : FreeRTOS hic maskelemez; bu kesmeler FreeRTOS API'si CAGIRAMAZ.
 *           (TIM3 LED/yazilim PWM kesmesi oncelik 1'de: RTOS'tan hic etkilenmez.)
 *   5..15 : ...FromISR API'si cagirabilir (Ethernet kesmesi: 5).
 * NVIC oncelik gruplamasi reset degerinde (tum bitler "preemption") kalmali. */
#define configPRIO_BITS                                  4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY          15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY     5
#define configKERNEL_INTERRUPT_PRIORITY \
    ( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << ( 8 - configPRIO_BITS ) )
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << ( 8 - configPRIO_BITS ) )
#define configMAX_API_CALL_INTERRUPT_PRIORITY            configMAX_SYSCALL_INTERRUPT_PRIORITY

/* ---- Hook'lar (freertos_hooks.c) -------------------------------------------- */
#define configUSE_IDLE_HOOK                        0
#define configUSE_TICK_HOOK                        0
#define configUSE_MALLOC_FAILED_HOOK               1
#define configUSE_DAEMON_TASK_STARTUP_HOOK         0
#define configUSE_SB_COMPLETED_CALLBACK            0
#define configCHECK_FOR_STACK_OVERFLOW             2

/* ---- Istatistik / iz -------------------------------------------------------- */
/* F5: calisma suresi istatistigi (Monitor: CPU yuku = 1 - IDLE payi). Sayac
 * TIM2 (1 MHz, App/diag/zaman.c, main zamanlayicidan once baslatir); adres
 * dogrudan yazildi (bu dosyada C bildirimi olmaz). TIM2_BASE 0x40000000,
 * CNT ofseti 0x24. */
#define configGENERATE_RUN_TIME_STATS              1
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()
#define portGET_RUN_TIME_COUNTER_VALUE()           ( *( ( volatile uint32_t * ) 0x40000024UL ) )
#define configUSE_TRACE_FACILITY                   1         /* C-SPY RTOS eklentisi; F8 uxTaskNumber */
#define configUSE_STATS_FORMATTING_FUNCTIONS       0

/* ---- F8 WCET olcumu (App/diag/wcet.c) -------------------------------------
 * Gorev degisiminde ve hazir listesine giriste DWT CYCCNT okunur; gorevin
 * slotu uxTaskNumber'dadir (wcet_kaydet: slot + 1, 0 = olculmez). Makrolar
 * yalnizca tasks.c icinde acilir (pxCurrentTCB, pxReadyTasksLists orada).
 * Bloke: cikan gorev kendi oncelik seviyesinin hazir listesinde degil
 * (beklemeye gecti); "otomatik" olculen kutuphane gorevlerinde isi bitirir. */
#ifndef __IAR_SYSTEMS_ASM__
void wcet_iz_iceri( uint32_t no );
void wcet_iz_disari( uint32_t no, uint32_t bloke );
void wcet_iz_hazir( uint32_t no );
#endif
#define traceTASK_SWITCHED_IN()                    wcet_iz_iceri( ( uint32_t ) pxCurrentTCB->uxTaskNumber )
#define traceTASK_SWITCHED_OUT()                                                                  \
    wcet_iz_disari( ( uint32_t ) pxCurrentTCB->uxTaskNumber,                                      \
                    ( listLIST_ITEM_CONTAINER( &( pxCurrentTCB->xStateListItem ) ) ==             \
                      &( pxReadyTasksLists[ pxCurrentTCB->uxPriority ] ) ) ? 0U : 1U )
#define traceMOVED_TASK_TO_READY_STATE( pxTCB )    wcet_iz_hazir( ( uint32_t ) ( pxTCB )->uxTaskNumber )

/* ---- Co-routine (kullanilmiyor, croutine.c derlenmez) ----------------------- */
#define configUSE_CO_ROUTINES                      0
#define configMAX_CO_ROUTINE_PRIORITIES            1

/* ---- Assert (F5): kesmeleri kapatir, fault kaydina ASSERT tipi, dosya,
 * satir ve donus adresini yazar, resetler (App/diag/fault.c). Acilista kayit
 * Modbus 400-431'e kopyalanir; GUI addr2line ile satiri gosterir.
 * Bildirim C derleyicisine ozgu: bu dosyayi IAR assembler'i da okur. */
#ifndef __IAR_SYSTEMS_ASM__
void fault_assert( const char * file, int line );
#endif
#define configASSERT( x )                     \
    if( ( x ) == 0 )                          \
    {                                         \
        fault_assert( __FILE__, __LINE__ );   \
    }

/* ---- ARMv7-M ----------------------------------------------------------------
 * Startup dosyasindaki vektor adlarini FreeRTOS isleyicilerine bagla.
 * configCHECK_HANDLER_INSTALLATION = 1: vektor tablosunun dogru kuruldugunu
 * vTaskStartScheduler() icinde configASSERT ile denetler. */
#define vPortSVCHandler                            SVC_Handler
#define xPortPendSVHandler                         PendSV_Handler
#define xPortSysTickHandler                        SysTick_Handler
#define configCHECK_HANDLER_INSTALLATION           1

/* ---- Ozellik secimi ---------------------------------------------------------- */
#define configUSE_TASK_NOTIFICATIONS               1
#define configUSE_MUTEXES                          1
#define configUSE_RECURSIVE_MUTEXES                1
#define configUSE_COUNTING_SEMAPHORES              1
#define configUSE_QUEUE_SETS                       1         /* F5: Safety (buton + SafetyQueue) */
#define configUSE_APPLICATION_TASK_TAG             0
#define configUSE_POSIX_ERRNO                      0

#define INCLUDE_vTaskPrioritySet                   1
#define INCLUDE_uxTaskPriorityGet                  1
#define INCLUDE_vTaskDelete                        1
#define INCLUDE_vTaskSuspend                       1
#define INCLUDE_xTaskDelayUntil                    1
#define INCLUDE_vTaskDelay                         1
#define INCLUDE_xTaskGetSchedulerState             1
#define INCLUDE_xTaskGetCurrentTaskHandle          1
#define INCLUDE_uxTaskGetStackHighWaterMark        1
#define INCLUDE_xTaskGetIdleTaskHandle             1         /* F5: ulTaskGetIdleRunTimeCounter */
#define INCLUDE_eTaskGetState                      1
#define INCLUDE_xTimerPendFunctionCall             1
#define INCLUDE_xTaskAbortDelay                    0
#define INCLUDE_xTaskGetHandle                     1         /* ag.c: EMAC onceligi */
#define INCLUDE_xTaskResumeFromISR                 1

#endif /* FREERTOS_CONFIG_H */
