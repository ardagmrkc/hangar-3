/*
 * net_tx.h - NetTx gorevi: tek UDP soketinin sahibi (oncelik 9, yigin 1024)
 *
 * Dokuman, tasarim kurali 3: UDP'ye yalnizca NetTx yazar; robotlar ve
 * diger gorevler sokete dokunmaz, gonderecekleri cerceveyi TxQueue'ya
 * (32 x 128 B) bloklamadan koyar.
 *
 * Her 10 ms'lik turda:
 *  - TxQueue'dan en fazla 8 cerceve gonderilir (kural 4: sinirli is; WCET
 *    hesaplanabilsin). Kalanlar sonraki tura kalir.
 * Ayrica her TELEM_PERIOD_MS'de (holding 0, varsayilan 100 ms = 10 Hz),
 * TELEMETRY_ENABLE coil'i aciksa:
 *  - 16 robotun 26 baytlik kayitlari tek TELEMETRY (0x02) cercevesinde
 *    PC'ye (192.168.10.1:5001) gonderilir. SEQ her cercevede artar; PC'de
 *    SEQ boslugu kayip paket demektir (dokuman deney 4).
 *
 * Soket 5001'e baglidir (kaynak portu); PC'den bu porta gelen paketler
 * okunup atilir ki ag tamponlarini tutmasin.
 */
#ifndef NET_TX_H
#define NET_TX_H

#include <stdint.h>

#define NET_TX_PORT_TELEMETRI   5001U   /* unicast PC'ye, 10 Hz */
#define NET_TX_PORT_BUS         5002U   /* otobus aynasi, 192.168.10.255 yayini */
#define NET_TX_PORT_LOG         5003U   /* F5 */

#define NET_TX_TUR_MS           10U
#define NET_TX_TUR_CERCEVE      8U
#define NET_TX_KUYRUK_DERINLIGI 32U
#define NET_TX_VERI_AZAMI       124U

/* Kuyruk ogesinin hedefi */
#define NET_TX_HEDEF_BUS        0U      /* 192.168.10.255:5002 */
#define NET_TX_HEDEF_LOG        1U      /* 192.168.10.1:5003 (F5): veri[0] =
                                         * Logger havuz indeksi (logger.h) */

typedef struct
{
    uint8_t  hedef;                     /* NET_TX_HEDEF_* */
    uint8_t  rsv;
    uint16_t boy;                       /* veri[] icindeki cerceve boyu */
    uint8_t  veri[NET_TX_VERI_AZAMI];
} net_tx_oge_t;

_Static_assert(sizeof(net_tx_oge_t) == 128U, "TxQueue ogesi dokumandaki gibi 128 bayt");

/* Debugger'da (Live Watch) izlemek icin. Yalnizca NetTx yazar. */
typedef struct
{
    uint32_t telemetri;         /* gonderilen TELEMETRY cercevesi           */
    uint32_t ayna;              /* 5002'ye gonderilen otobus cercevesi      */
    uint32_t gonderme_hatasi;   /* sendto basarisiz (ag tamponu yok, ARP...) */
    uint32_t tur_siniri;        /* turda 8 cerceve siniri doldu             */
    uint32_t gelen_atilan;      /* 5001'e gelip atilan paket                */
    uint32_t log;               /* 5003'e gonderilen LOG_RECORD (F5)        */
    uint32_t en_az_yigin;       /* kelime                                   */
    uint32_t telemetri_sayac;   /* bir sonraki telemetri sayaci: SEQ alt 16
                                   biti, GMAC nonce'u (F7); IN 2091-2092    */
    uint32_t imza_hatasi;       /* GMAC hesaplanamadi, cerceve gonderilmedi */
} net_tx_durumu_t;

extern net_tx_durumu_t g_net_tx;

/* Gorevi ve TxQueue'yu statik olusturur; main'den, zamanlayicidan once. */
void net_tx_init(void);

/* Ag hazir oldugunda ag.c'den (IP gorevi) cagrilir. */
void net_tx_ag_hazir(void);

/* Bloklamaz. Dondurur: 1 kuyruga kondu, 0 kuyruk dolu (cagiran sayar). */
uint32_t net_tx_gonder(const net_tx_oge_t *oge);

#endif /* NET_TX_H */
