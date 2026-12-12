/* HANGAR-3 firmware - F0 "Ag temeli" .. F4 "Siparisler" (NUCLEO-H753ZI)
 *
 * - Cekirdek 480 MHz (LDO, VOS0, PLL1 <- HSE 8 MHz bypass), bkz. system_clock.c
 * - Bellek haritasi + MPU (NULL korumasi, arka plan korumasi, SRAM1 DMA
 *   bolgesi onbelleksiz), ardindan I/D cache; bkz. mpu_config.h/.c ve
 *   EWARM/stm32h753zi_flash.icf
 * - FreeRTOS-Kernel V11.3.3 (orijinal), port IAR/ARM_CM4F, 1 kHz tick,
 *   13 oncelik, uygulama nesneleri statik; bkz. FreeRTOSConfig.h, gorev_tablosu.h
 * - FreeRTOS-Plus-TCP V4.4.2 (orijinal): IPv4 + UDP, statik IP 192.168.10.2/24,
 *   MAC 02:48:4E:47:00:01, ping cevabi, (debug) UDP 5000 echo;
 *   bkz. ag.c, udp_echo.c, FreeRTOSIPConfig.h
 * - Kart LED'leri 1 Hz "nefes" (1 kHz PWM): yasam belirtisi; bkz. nefes_led.c
 * - F2: Modbus TCP sunucusu (port 502, Unit ID 1, en fazla 2 istemci) ve
 *   register haritasi (ICD); acilista 12-16 robotluk filo uretilir.
 *   bkz. App/net/modbus_srv.c, App/net/regmap.h, App/fleet/fleet_gen.c
 * - F3: 16 robot gorevi (50 ms kinematik, devriye), BusRouter (robot
 *   otobusu, UDP 5002 aynasi), NetTx (UDP 5001 telemetri, 10 Hz), SysEvents
 *   (E-STOP biti). bkz. App/fleet/robot_gorevi.c, App/net/bus_router.c,
 *   App/net/net_tx.c, App/safety/sys_olaylar.c
 * - F4: depo haritasi (3 bitisik 25 m x 25 m depo, labirent), Dispatcher
 *   gorevi (siparis karar agaci, is tablosu, robot secimi), paylasilan
 *   kaynaklar (JobTable -> Reservation -> Inventory kilit sirasi, ChargeSem,
 *   DockSem), Modbus siparis arayuzu. bkz. App/dispatch/dispatcher.c,
 *   App/diag/kilit.c, App/fleet/harita.c
 *
 * F0 kabul kapisi: "ping -n 1000 192.168.10.2" kayipsiz ve
 * tools/udp_echo_test.py basarili (bkz. README).
 *
 * Uygulama kodu register seviyesindedir (ST CMSIS, stm32h7xx.h). ST HAL yalnizca
 * Plus-TCP'nin STM32 Ethernet surucusunun ihtiyac duydugu kadar derlenir. */
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"
#include "system_clock.h"
#include "mpu_config.h"
#include "nefes_led.h"
#include "ag.h"
#include "udp_echo.h"
#include "modbus_srv.h"
#include "filo.h"
#include "robot_gorevi.h"
#include "dispatcher_gorevi.h"
#include "kilit.h"
#include "bus_router.h"
#include "net_tx.h"
#include "sys_olaylar.h"
#include "reset_nedeni.h"

/* 1: PC9 pininden SYSCLK / 15 = 32 MHz cikar (480 MHz'i osiloskopla dogrulamak icin).
 * 0: PC9'a dokunulmaz. */
#define MCO2_CIKISI_AKTIF   1

/* Debugger'da (Live Watch) izlemek icin: hangi saat kaynagi kullanildi?
 * SystemCoreClock degiskeni de 480000000 gostermelidir. */
volatile saat_kaynagi_t g_saat_kaynagi;

/* Yapilandirilabilir fault'lari ayir: MPU ihlali -> MemManage, gecersiz adres
 * -> BusFault, tanimsiz komut / sifira bolme -> UsageFault. Kapali olsalar
 * hepsi HardFault'a yukselir ve neden kaybolur. Isleyiciler simdilik startup
 * dosyasindaki bos dongulerdir (debugger'da hangisinde durdugu gorulur);
 * fault kaydi ve reset F5'te (dokuman "Fault yakalama"). */
static void fault_ayrimini_ac(void)
{
    SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk |
                  SCB_SHCSR_USGFAULTENA_Msk;
    SCB->CCR |= SCB_CCR_DIV_0_TRP_Msk;      /* tamsayi sifira bolme fault uretir */
    __DSB();
    __ISB();
}

/* RCC_RSR bayraklari resetler boyunca birikir: acilista bir kez okunup
 * RMVF ile temizlenir. reset_nedeni.h bit konumlarini kendisi tanimlar
 * (PC'de test edilsin diye); burada CMSIS ile ayni olduklari denetlenir. */
#if (RSR_SFTRSTF != RCC_RSR_SFTRSTF) || (RSR_PINRSTF != RCC_RSR_PINRSTF) || \
    (RSR_PORRSTF != RCC_RSR_PORRSTF) || (RSR_BORRSTF != RCC_RSR_BORRSTF) || \
    (RSR_IWDG1RSTF != RCC_RSR_IWDG1RSTF) || (RSR_WWDG1RSTF != RCC_RSR_WWDG1RSTF)
#error "reset_nedeni.h bit konumlari RCC_RSR ile uyusmuyor"
#endif

static uint16_t reset_nedenini_al(void)
{
    uint32_t const rsr = RCC->RSR;

    RCC->RSR |= RCC_RSR_RMVF;
    return reset_nedeni_coz(rsr);
}

int main(void)
{
    uint16_t const son_reset = reset_nedenini_al();

    g_saat_kaynagi = system_clock_config();

#if MCO2_CIKISI_AKTIF
    system_clock_mco2_enable();
#endif

    fault_ayrimini_ac();

    /* Sira onemli: once MPU (DMA bolgesi onbelleksiz), sonra cache. Ardindan
     * linker yerlesimi ve MPU bolgeleri denetlenir. */
    mpu_config();
    mpu_yerlesimi_dogrula();

    /* Cortex-M7 L1 onbellekleri: flash ve AXI SRAM erisimini hizlandirir.
     * SRAM1 (DMA) MPU ile onbellek disinda; ITCM/DTCM zaten onbelleksizdir. */
    SCB_EnableICache();
    SCB_EnableDCache();

    /* Butun gorevler zamanlayicidan once, statik olusturulur (HNG-R-02).
     * IP ve EMAC gorevlerini Plus-TCP olusturur. */
    nefes_led_init();
    ag_init();                      /* donanim RNG de burada acilir */
    sys_olaylar_init();
    kilit_baslat();                 /* mutex'ler ve semaforlar: dunyadan once */
    filo_baslat(0U);                /* tohum: donanim RNG (HNG-F-01); dunya da kurulur */
    udp_echo_init();
    net_tx_init();                  /* TxQueue: BusRouter'dan once */
    bus_router_init();              /* BusQueue: robotlardan ve ModbusSrv'den once */
    robot_gorevleri_init();
    dispatcher_gorevi_init();       /* CmdQueue: ModbusSrv'den once */
    modbus_srv_init(son_reset);

    /* Zamanlayiciyi baslat: SysTick 1 kHz, SVC/PendSV FreeRTOS'a gecer.
     * Basarili olursa buraya hic donulmez. */
    vTaskStartScheduler();

    /* Idle/timer gorevleri statik oldugu icin buraya gelinmemeli. */
    for (;;)
    {
    }
}
