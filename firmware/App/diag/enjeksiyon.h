/*
 * enjeksiyon.h - FAULT_INJECT: kasitli hata enjeksiyonu (F5, yalnizca debug)
 *
 * Kaynak: tasarim dokumani "Enjeksiyon testleri" ve "Kasitli kilitlenme
 * deneyleri". Komut Modbus'tan gelir (HR 20 = SYS_KOMUT_ENJEKSIYON, HR 21 =
 * tur); yalnizca HNG_FAULT_INJECT = 1 derlemesinde (IAR Debug) kabul edilir,
 * Release'te ve simulatorde exception 03 doner.
 *
 * Enjeksiyon hedef gorevin kendi baglaminda yapilir: fault turleri ve
 * sonsuz dongu Dispatcher'da (fault kaydinda "gorev: Dispatcher"), HANG
 * Robot10'da, mesgul dongu oncelik 10'daki ayri bir gorevde, deadlock
 * Dispatcher ile Robot10 arasinda.
 *
 *  Tur  Ad              Beklenen
 *   1   NULL yazma      MemManage DACCVIOL, MMFAR 0 -> enjeksiyon.c:satir
 *   2   sifira bolme    UsageFault DIVBYZERO -> enjeksiyon.c:satir
 *   3   NULL fonksiyon  UsageFault INVSTATE / MemManage IACCVIOL -> LR'den cagiran satir
 *   4   yigin tasmasi   STACK_OVF, gorev adi
 *   5   assert          ASSERT, dosya:satir dogrudan kayitta
 *   6   HANG robot      Robot10 sonsuza bekler -> IWDG, "Robot10"
 *   7   sonsuz dongu    Dispatcher doner -> IWDG (aclik), "Dispatcher"
 *   8   mesgul dongu    oncelik 10'da CPU yiyen gorev -> IWDG (aclik), "Mesgul10"
 *   9   ters kilit      kilit sirasi ihlali -> ASSERT, kilit.c (lock_take)
 *  10   deadlock        sira denetimi atlanir, Dispatcher ve Robot10 kilitlenir
 *                       -> IWDG, "Dispatcher, Robot10"
 *  11   log seli        Dispatcher bir turda 600 olay yazar: LogQueue (128)
 *                       tasar, LOG_DROPS artar, hicbir gorev bloklanmaz
 *
 * Takilma turlerinde (6, 7, 8, 10) enjeksiyon aninda PE13 (D3) 1 olur:
 * PE13 yukselen kenari -> NRST dusen kenari = takilmadan resete sure.
 */
#ifndef ENJEKSIYON_H
#define ENJEKSIYON_H

#include <stdint.h>

#define ENJ_YOK                 0U
#define ENJ_NULL_YAZ            1U
#define ENJ_SIFIRA_BOL          2U
#define ENJ_NULL_FONK           3U
#define ENJ_YIGIN               4U
#define ENJ_ASSERT              5U
#define ENJ_HANG_ROBOT          6U
#define ENJ_SONSUZ_DONGU        7U
#define ENJ_MESGUL_DONGU        8U
#define ENJ_TERS_KILIT          9U
#define ENJ_DEADLOCK            10U
#define ENJ_LOG_SELI            11U
#define ENJ_SAYISI              12U

/* Hedef baglamlar */
#define ENJ_HEDEF_DISPATCHER    0U
#define ENJ_HEDEF_ROBOT0        1U      /* Robot10 */

/* ModbusSrv'den: enjeksiyonu kurar (hedef bir sonraki turunda uygular). */
void enjeksiyon_kur(uint8_t tur);

/* Hedef gorevin dongusunden her turda; enjeksiyon yoksa hemen doner.
 * yigin_tabani: gorevin statik yigin dizisi (yigin tasmasi denemesi icin;
 * en dusuk adres, FreeRTOS'un tasma deseni burada). */
void enjeksiyon_denetle(uint8_t hedef, const void *yigin_tabani);

/* Zamanlayicidan once (mesgul dongu gorevini askida olusturur). */
void enjeksiyon_init(void);

#endif /* ENJEKSIYON_H */
