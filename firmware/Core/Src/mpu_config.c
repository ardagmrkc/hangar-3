/* Cortex-M7 MPU yapilandirmasi (bellek haritasi: mpu_config.h).
 *
 * Neden gerekli?
 *  1) DMA tutarliligi: D-cache acikken CPU'nun yazdigi veri once cache'te
 *     kalir, Ethernet DMA'si ise dogrudan SRAM'i okur (eski veri gider).
 *     Tersine, DMA'nin SRAM'e yazdigi paketi CPU cache'teki eski kopyadan
 *     okuyabilir. FreeRTOS-Plus-TCP'nin STM32 surucusu niEMAC_USE_MPU ile
 *     derlenir: cache bakimi (SCB_Clean/Invalidate) YAPMAZ ve DMA bellegini
 *     MPU ile onbelleksiz yapilmis bekler. Surucu yalnizca MPU'nun acik
 *     oldugunu denetler, bolgelerin dogru oldugunu denetleyemez.
 *  2) Hata yakalama: NULL isaretci ve bos adres araligina erisim sessizce
 *     gecmek yerine MemManage fault uretir (DACCVIOL + MMARVALID).
 *
 * Bolgeler (numarasi buyuk olan cakisan adreslerde gecerlidir):
 *   0 ARKAPLAN  4 GB          erisim yok, XN; alt bolge 0,1,2,7 kapali
 *   1 NULL      0x00000000 1K erisim yok, XN
 *   2 DMA       SRAM1    128K Normal onbelleksiz (TEX=1 C=0 B=0), XN
 *   3 ETH_DESC  SRAM1 bas  1K Device paylasilan    (TEX=0 C=0 B=1 S=1), XN
 * Bolgelerin kapsamadigi adreslerde varsayilan bellek haritasi gecerlidir
 * (PRIVDEFENA; FreeRTOS gorevleri bu portta ayricalikli calisir). */
#include "stm32h7xx.h"
#include "FreeRTOS.h"
#include "task.h"           /* configASSERT -> taskDISABLE_INTERRUPTS */
#include "mpu_config.h"

#if ((DMA_SRAM_TABAN % DMA_SRAM_BOYUT) != 0UL) || ((ETH_DESC_TABAN % ETH_DESC_BOYUT) != 0UL)
#error "MPU bolge tabani, bolge boyutuna hizali olmali"
#endif
#if (ETH_DESC_TABAN != DMA_SRAM_TABAN) || (ETH_DESC_BOYUT >= DMA_SRAM_BOYUT)
#error "ETH tanimlayicilari DMA bolgesinin basinda olmali"
#endif

/* Bolge degerleri CMSIS-Core 6.4'un ARM_MPU_RBAR / ARM_MPU_RASR makrolariyla
 * kurulur (Drivers/CMSIS/Include/m-profile/armv7m_mpu.h).
 *
 * Tarihce: projede once CMSIS-Core 5.1 vardi; o surumdeki ARM_MPU_RASR
 * makrosu SRD, SIZE ve ENABLE alanlarini hic yazmiyordu (5.1.1'de duzeltildi)
 * ve kurulan bolgeler kapali kaliyordu. Boyle bir hatanin bir daha fark
 * edilmeden gecmemesi icin mpu_yerlesimi_dogrula() her bolgeyi donanimdan
 * geri okuyup tabloyla ve ENABLE bitiyle karsilastirir. */

/* Arka plan bolgesinde kapatilan 512 MB'lik alt bolgeler (SRD bitleri):
 *   bit0 0x00000000 ITCM/flash   bit1 0x20000000 SRAM'ler
 *   bit2 0x40000000 cevre birim  bit7 0xE0000000 sistem (NVIC, SCB, ...)
 * Acik kalanlar (3..6 = 0x60000000-0xDFFFFFFF): FMC, QSPI, harici bellek.
 * Kartta bu adreslerde bir sey yok; Cortex-M7'nin buralara spekulatif okuma
 * yapmasi ve yanlis bir isaretcinin takilip kalmasi engellenir. */
#define ARKAPLAN_SRD    0x87U

/* Bolge tablosu. RBAR'daki VALID biti + bolge numarasi, yazildiginda bolgeyi
 * secer (RNR'ye ayrica yazmak gerekmez).
 * Sutunlar: XN, AP, TEX, S, C, B, SRD, SIZE. */
static ARM_MPU_Region_t const mpu_tablosu[] =
{
    /* 0: arka plan korumasi. TEX=0 C=0 B=0: strongly-ordered (erisim zaten yok). */
    { ARM_MPU_RBAR(MPU_BOLGE_ARKAPLAN, 0x00000000UL),
      ARM_MPU_RASR(1U, ARM_MPU_AP_NONE, 0U, 1U, 0U, 0U, ARKAPLAN_SRD, ARM_MPU_REGION_SIZE_4GB) },

    /* 1: NULL korumasi. ITCM 0 adresinden basladigi icin korumasiz bir NULL
     * yazmasi ITCM'i sessizce bozardi. Linker ITCM kodunu 0x400'den baslatir;
     * vektor tablosu flash'ta (VTOR = 0x08000000, SystemInit). */
    { ARM_MPU_RBAR(MPU_BOLGE_NULL, 0x00000000UL),
      ARM_MPU_RASR(1U, ARM_MPU_AP_NONE, 0U, 0U, 0U, 0U, 0x00U, ARM_MPU_REGION_SIZE_1KB) },

    /* 2: DMA bolgesi (SRAM1). Normal bellek: hizasiz erisim ve memcpy serbest,
     * ama cache'e hic girmez; CPU yazmalari dogrudan SRAM'e gider. */
    { ARM_MPU_RBAR(MPU_BOLGE_DMA, DMA_SRAM_TABAN),
      ARM_MPU_RASR(1U, ARM_MPU_AP_FULL, 1U, 0U, 0U, 0U, 0x00U, ARM_MPU_REGION_SIZE_128KB) },

    /* 3: ETH DMA tanimlayicilari. Device: yazmalar birlestirilmez, yeniden
     * siralanmaz; OWN biti DMA'ya ancak tanimlayicinin geri kalani yazildiktan
     * sonra gorunur. */
    { ARM_MPU_RBAR(MPU_BOLGE_ETH_DESC, ETH_DESC_TABAN),
      ARM_MPU_RASR(1U, ARM_MPU_AP_FULL, 0U, 1U, 0U, 1U, 0x00U, ARM_MPU_REGION_SIZE_1KB) },
};

#define MPU_TABLO_BOYU  (sizeof(mpu_tablosu) / sizeof(mpu_tablosu[0]))

/* NetworkInterface.c (STM32) icindeki bolumler; IAR __section_begin/end ile
 * adresleri okunur. */
#pragma section = ".TxDescripSection"
#pragma section = ".RxDescripSection"
#pragma section = ".EthBuffersSection"

static uint32_t mpu_bolge_sayisi(void)
{
    return (MPU->TYPE & MPU_TYPE_DREGION_Msk) >> MPU_TYPE_DREGION_Pos;
}

void mpu_config(void)
{
    uint32_t i;

    ARM_MPU_Disable();

    /* Debugger ile yeniden baslatmada onceki bolgeler kalmis olabilir:
     * hepsini kapatip sifirdan kur. */
    for (i = 0U; i < mpu_bolge_sayisi(); i++)
    {
        ARM_MPU_ClrRegion(i);
    }

    for (i = 0U; i < MPU_TABLO_BOYU; i++)
    {
        ARM_MPU_SetRegion(mpu_tablosu[i].RBAR, mpu_tablosu[i].RASR);
    }

    /* PRIVDEFENA: tanimsiz adreslerde varsayilan harita. ARM_MPU_Enable
     * MemManage isleyicisini de acar (SHCSR.MEMFAULTENA) ve yazmadan sonra
     * DSB + ISB koyar: yeni ayarlar sonraki bellek erisimlerinden once gecerli. */
    ARM_MPU_Enable(MPU_CTRL_PRIVDEFENA_Msk);
}

static int aralikta(void const *bas, void const *son, uint32_t taban, uint32_t boyut)
{
    uint32_t const b = (uint32_t)bas;
    uint32_t const s = (uint32_t)son;

    return (b >= taban) && (s <= (taban + boyut)) && (b <= s);
}

void mpu_yerlesimi_dogrula(void)
{
    uint32_t i;

    /* MPU acik, bolgeler donanimda var ve tablodaki degerler yazilmis
     * (RBAR okunurken VALID biti 0 doner; adres ve numara karsilastirilir). */
    configASSERT(mpu_bolge_sayisi() >= MPU_TABLO_BOYU);
    configASSERT((MPU->CTRL & (MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk)) ==
                 (MPU_CTRL_ENABLE_Msk | MPU_CTRL_PRIVDEFENA_Msk));
    for (i = 0U; i < MPU_TABLO_BOYU; i++)
    {
        MPU->RNR = mpu_tablosu[i].RBAR & MPU_RBAR_REGION_Msk;
        configASSERT((MPU->RBAR & (MPU_RBAR_ADDR_Msk | MPU_RBAR_REGION_Msk)) ==
                     (mpu_tablosu[i].RBAR & (MPU_RBAR_ADDR_Msk | MPU_RBAR_REGION_Msk)));
        configASSERT(MPU->RASR == mpu_tablosu[i].RASR);
        configASSERT((MPU->RASR & MPU_RASR_ENABLE_Msk) != 0U);
    }

    /* Tanimlayicilar: Device bolgesinde. */
    configASSERT(aralikta(__section_begin(".TxDescripSection"),
                          __section_end(".TxDescripSection"),
                          ETH_DESC_TABAN, ETH_DESC_BOYUT));
    configASSERT(aralikta(__section_begin(".RxDescripSection"),
                          __section_end(".RxDescripSection"),
                          ETH_DESC_TABAN, ETH_DESC_BOYUT));

    /* Paket tamponlari: DMA bolgesinde, tanimlayicilardan sonra, cache
     * satirina hizali (surucu her tamponu 32'nin katina yuvarlar). */
    configASSERT(aralikta(__section_begin(".EthBuffersSection"),
                          __section_end(".EthBuffersSection"),
                          ETH_DESC_TABAN + ETH_DESC_BOYUT,
                          DMA_SRAM_BOYUT - ETH_DESC_BOYUT));
    configASSERT(((uint32_t)__section_begin(".EthBuffersSection") % CACHE_SATIRI) == 0U);
}
