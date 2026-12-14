/*
 * sys_olaylar.c - SysEvents olay grubu
 */
#include "sys_olaylar.h"

static StaticEventGroup_t olay_grubu_tcb;
static EventGroupHandle_t olay_grubu;

void sys_olaylar_init(void)
{
    olay_grubu = xEventGroupCreateStatic(&olay_grubu_tcb);
    configASSERT(olay_grubu != NULL);
}

void sys_olay_kur(EventBits_t bitler)
{
    (void)xEventGroupSetBits(olay_grubu, bitler);
}

void sys_olay_temizle(EventBits_t bitler)
{
    (void)xEventGroupClearBits(olay_grubu, bitler);
}

EventBits_t sys_olaylar_oku(void)
{
    return xEventGroupGetBits(olay_grubu);
}
