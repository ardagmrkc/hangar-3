#ifndef UDP_ECHO_H
#define UDP_ECHO_H

#include <stdint.h>

/* F0 test araci: UDP_ECHO_PORT'a gelen her paketi gondericisine aynen geri
 * yollar (PC tarafi: tools/udp_echo_test.py).
 *
 * ICD'ye gore PC -> STM32 yonundeki tek port 5000'dir ve yalnizca debug
 * derlemesinde aciktir (F3'te "ham hex enjeksiyonu" olacak). Bu yuzden
 * Release'de (NDEBUG tanimli) gorev olusturulmaz; port kapalidir ve kart
 * gelen pakete ICMP "port unreachable" ile cevap verir.
 *
 * Gecici istisna: dokumandaki "tek soket sahibi NetTx" kurali F3'te NetTx
 * gelince gecerli olur; F0'da ag uzerindeki tek soket bu gorevindir. */
#define UDP_ECHO_PORT   5000U

#if defined(NDEBUG)
#define UDP_ECHO_AKTIF  0
#else
#define UDP_ECHO_AKTIF  1
#endif

/* Debugger'da (Live Watch) izlemek icin. Yalnizca UdpEcho gorevi yazar. */
typedef struct
{
    uint32_t alinan;            /* gelen paket                                 */
    uint32_t gonderilen;        /* geri yollanan paket                         */
    uint32_t gonderme_hatasi;   /* FreeRTOS_sendto basarisiz (tampon yok vb.)  */
    uint32_t min_bos_tampon;    /* acilistan beri en az bos ag tamponu (/24)   */
} udp_echo_durumu_t;

extern udp_echo_durumu_t g_udp_echo;

/* Gorevi statik olusturur. main'den, vTaskStartScheduler()'dan once. */
void udp_echo_init(void);

/* Ag hazir oldugunda ag.c'den (IP gorevi) cagrilir; gorevi uyandirir. */
void udp_echo_ag_hazir(void);

#endif /* UDP_ECHO_H */
