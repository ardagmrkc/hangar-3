/*
 * reset_nedeni.c - RCC_RSR bayraklarindan son reset nedeni
 */
#include "reset_nedeni.h"
#include "hangar_types.h"
#include "fault_kayit.h"

uint16_t reset_nedeni_coz(uint32_t rsr)
{
    uint16_t neden;

    if ((rsr & (RSR_IWDG1RSTF | RSR_WWDG1RSTF)) != 0U)
    {
        neden = HNG_RESET_IWDG;
    }
    else if ((rsr & RSR_SFTRSTF) != 0U)
    {
        neden = HNG_RESET_SW;
    }
    else if ((rsr & (RSR_PORRSTF | RSR_BORRSTF)) != 0U)
    {
        neden = HNG_RESET_POR;
    }
    else if ((rsr & RSR_PINRSTF) != 0U)
    {
        neden = HNG_RESET_PIN;
    }
    else
    {
        neden = HNG_RESET_POR;  /* bayrak yok (olmamali): en guvenli varsayim */
    }
    return neden;
}

uint16_t reset_nedeni_kesinlestir(uint16_t neden, uint32_t fault_tipi)
{
    uint16_t sonuc = neden;

    /* Fault isleyicisi NVIC_SystemReset ile resetler: RSR'de SFTRSTF. Kayit
     * gecerliyse ve tipi IWDG degilse bu bir fault resetidir. */
    if ((neden == HNG_RESET_SW) && (fault_tipi != FAULT_YOK) && (fault_tipi != FAULT_IWDG))
    {
        sonuc = HNG_RESET_FAULT;
    }
    return sonuc;
}
