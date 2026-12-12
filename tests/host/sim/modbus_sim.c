/*
 * modbus_sim.c - kartsiz HANGAR-3 simulatoru (PC): Modbus TCP + UDP filo
 *
 * Firmware'in donanimdan bagimsiz kodunu (regmap, modbus_pdu, policer,
 * fleet_gen, F3: davranis/kinematik/yol, telemetri, bus; F4: harita,
 * rezervasyon, Dispatcher, envanter, is tablosu) PC'de calistirir.
 * Boylece tools/modbus_test.py, tools/telemetri_test.py, GUI ve NUnit
 * testleri kart olmadan denenebilir; CI'da da entegrasyon testi olarak
 * kosar. Soket katmani ve gorev yapisi kartinkinden farklidir (tek is
 * parcacigi, Winsock / BSD); istek isleme, robot davranisi ve cerceveler
 * birebir aynidir.
 *
 * Kartla ayni kurallar:
 *  - robotlar 50 ms adimla devriye gezer, her 100 ms heartbeat yayinlar,
 *  - TELEMETRY_ENABLE aciksa her TELEM_PERIOD_MS'de TELEMETRY (0x02),
 *  - ESTOP_ENGAGE yazilinca robotlar aninda durur, E-STOP (0x7F) yayinlanir,
 *  - RNG_SEED yazilan tohum farkliysa filo ve dunya yeniden uretilir
 *    (0: rastgele),
 *  - F4: COMMAND (HR 12) siparis / urun getirme komutunu Dispatcher'a verir,
 *    AUTO_RESTOCK coil'i otomatik urun girisini acar / kapatir; robotlar
 *    ve Dispatcher arasindaki butun otobus mesajlari 5002'ye aynalanir.
 * Kartta Dispatcher komutu CmdQueue uzerinden en gec 50 ms sonra isler;
 * burada komut istek islenirken hemen islenir.
 * Kartta 192.168.10.1:5001 (telemetri) ve 192.168.10.255:5002 (otobus
 * aynasi) olan hedefler burada varsayilan 127.0.0.1:5001 ve :5002'dir.
 *
 * Kullanim: modbus_sim [port] [tohum] [--udp IP] [--tlm PORT] [--bus PORT] [--hiz N]
 *   port   Modbus TCP, varsayilan 1502 (Linux'ta 1024 alti portlar root ister)
 *   tohum  filo tohumu, varsayilan 12345 (12 robot; 73: 16 robot)
 *   --udp  UDP hedefi, varsayilan 127.0.0.1
 *   --tlm  telemetri portu, varsayilan 5001 (0: gonderme)
 *   --bus  otobus aynasi portu, varsayilan 5002 (0: gonderme)
 *   --hiz  simulasyon hizi 1-100, varsayilan 1: her 50 ms'de N robot adimi
 *          (robotlar, Dispatcher ve siparis sureleri N kat hizli; uptime,
 *          telemetri periyodu ve Modbus hiz siniri gercek zamanda kalir).
 *          tools/siparis_test.py'nin 50 siparisi kartta ~1 saat surer;
 *          --hiz 20 ile birkac dakikada denenir (CI).
 * Iki istemciye kadar hizmet verir; ucuncu baglanti hemen kapatilir
 * (kartta Plus-TCP backlog 2 ile RST doner).
 */
#ifndef _WIN32
/* -std=c11 (uzantisiz) derlemede soket ve select bildirimleri icin POSIX. */
#define _POSIX_C_SOURCE 200809L
#endif

#include "modbus_pdu.h"
#include "regmap.h"
#include "policer.h"
#include "davranis.h"
#include "telemetri.h"
#include "bus.h"
#include "dunya_host.h"
#include "dispatcher.h"
#include "kilit.h"
#include "rezervasyon.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET soket_t;
#define GECERSIZ_SOKET INVALID_SOCKET
#define soket_kapat closesocket
/* winmm: zamanlayici cozunurlugu 1 ms (yoksa select ~15.6 ms adimla uyanir) */
#include <mmsystem.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int soket_t;
#define GECERSIZ_SOKET (-1)
#define soket_kapat close
#endif

#define ISTEMCI_AZAMI   2
#define HB_ADIM_SAYISI  (BUS_HB_PERIYOT_MS / KIN_ADIM_MS)
#define HIZ_AZAMI       100U
#define GERIDE_AZAMI_MS 1000U   /* daha fazla geride kalirsa adimlar atlanir */

typedef struct
{
    soket_t soket;
    size_t dolu;
    uint8_t tampon[MB_ADU_AZAMI];
} istemci_t;

/* Kartta robot gorevleri + Dispatcher + BusRouter; burada dunya_host. */
typedef struct
{
    dunya_t    w;
    uint64_t   son_hb_ms[HNG_AZAMI_ROBOT];
    uint16_t   hb_sira[HNG_AZAMI_ROBOT];
    uint8_t    hb_sayac;
} filo_t;

static regmap_goruntu_t goruntu;
static regmap_ayarlar_t ayarlar;
static kova_t kova;
static istemci_t istemciler[ISTEMCI_AZAMI];
static uint64_t baslangic_ms;

static filo_t filo;
static soket_t udp = GECERSIZ_SOKET;
static struct sockaddr_in tlm_hedef;
static struct sockaddr_in bus_hedef;
static unsigned tlm_portu = 5001U;
static unsigned bus_portu = 5002U;
static unsigned hiz = 1U;
static uint16_t tlm_sira;
static uint16_t estop_sira;
static uint8_t estop_yayinlandi;

static uint64_t simdi_ms(void)
{
    struct timespec t;
    (void)timespec_get(&t, TIME_UTC);
    return ((uint64_t)t.tv_sec * 1000U) + ((uint64_t)t.tv_nsec / 1000000U);
}

/* ------------------------------------------------------------------------- */
/* UDP                                                                        */
/* ------------------------------------------------------------------------- */

static void udp_gonder(const uint8_t *veri, size_t boy, const struct sockaddr_in *hedef, unsigned port)
{
    if ((udp != GECERSIZ_SOKET) && (port != 0U))
    {
        /* Dinleyen yoksa ICMP port unreachable doner; onemsiz (kartta da). */
        (void)sendto(udp, (const char *)veri, (int)boy, 0, (const struct sockaddr *)hedef,
                     (int)sizeof(*hedef));
    }
}

static void bus_yayinla(const bus_mesaj_t *m)
{
    uint8_t cerceve[BUS_CERCEVE_AZAMI];
    size_t yazilan = 0U;

    if (bus_kodla(m, cerceve, sizeof(cerceve), &yazilan) == CERCEVE_TAMAM)
    {
        udp_gonder(cerceve, yazilan, &bus_hedef, bus_portu);
    }
}

static void telemetri_gonder(void)
{
    uint8_t cerceve[TLM_CERCEVE_AZAMI];
    size_t yazilan = 0U;

    if (tlm_cerceve_kodla(filo.w.robotlar, filo.w.adet, tlm_sira, cerceve, sizeof(cerceve),
                          &yazilan) == CERCEVE_TAMAM)
    {
        tlm_sira++;
        udp_gonder(cerceve, yazilan, &tlm_hedef, tlm_portu);
    }
}

/* ------------------------------------------------------------------------- */
/* Filo (kartta: robot gorevleri, BusRouter, filo.c)                          */
/* ------------------------------------------------------------------------- */

static void filo_uret_sim(uint32_t tohum)
{
    uint32_t t = tohum;
    uint64_t const simdi = simdi_ms();

    while (t == 0U)
    {
        /* kartta donanim RNG */
        t = (uint32_t)simdi ^ ((uint32_t)rand() << 16) ^ (uint32_t)rand();
    }
    memset(&filo, 0, sizeof(filo));
    dunya_kur(&filo.w, t);          /* paylasilan tablolar + filo + davranislar */
    for (uint8_t k = 0U; k < filo.w.adet; k++)
    {
        filo.son_hb_ms[k] = simdi;
    }
}

static uint16_t etkin(const robot_t *r)
{
    return (uint16_t)(r->caps & r->caps_override);
}

static void filo_adim(void)
{
    uint32_t const izin = (ayarlar.estop_istendi == 0U) ? 1U : 0U;
    uint64_t const simdi = simdi_ms();

    /* Robot adimlari, otobus (TASK_ASSIGN / ACK / ...) ve Dispatcher turu;
     * her otobus mesaji 5002'ye aynalanir. */
    dunya_adim(&filo.w, izin, bus_yayinla);

    filo.hb_sayac++;
    for (uint8_t k = 0U; k < filo.w.adet; k++)
    {
        robot_t *const r = &filo.w.robotlar[k];

        if (filo.hb_sayac >= HB_ADIM_SAYISI)
        {
            bus_mesaj_t m;

            /* kartta BusRouter heartbeat'i kaydeder ve 5002'ye aynalar */
            bus_hb_hazirla(&m, r, filo.hb_sira[k]);
            filo.hb_sira[k]++;
            filo.son_hb_ms[k] = simdi;
            bus_yayinla(&m);
        }
    }
    if (filo.hb_sayac >= HB_ADIM_SAYISI)
    {
        filo.hb_sayac = 0U;
    }
}

static void estop_yayini(void)
{
    if ((ayarlar.estop_istendi != 0U) && (estop_yayinlandi == 0U))
    {
        bus_mesaj_t m;

        /* kartta robotlar E-STOP mesajiyla aninda (dt 0) durur */
        for (uint8_t k = 0U; k < filo.w.adet; k++)
        {
            davranis_adim(&filo.w.davranis[k], &filo.w.robotlar[k], etkin(&filo.w.robotlar[k]), 0U, 0U);
        }
        bus_estop_hazirla(&m, estop_sira);
        estop_sira++;
        bus_yayinla(&m);
        estop_yayinlandi = 1U;
    }
}

/* ------------------------------------------------------------------------- */
/* Modbus                                                                     */
/* ------------------------------------------------------------------------- */

/* F4 bloklari: kartta ModbusSrv'nin f4_guncelle'si. */
static void f4_guncelle(void)
{
    static is_tablosu_t t;
    static urun_t urunler[ENV_URUN_AZAMI];
    static env_ozet_t e;
    static dsp_ozet_t o;
    regmap_f4_ek_t ek;

    (void)dispatcher_ozet(&o);
    (void)is_tablosu_kopyala(&t);
    (void)env_kopyala(urunler, &e);
    memset(&ek, 0, sizeof(ek));
    ek.rampa_bos = kaynak_bos(KAYNAK_RAMPA);
    for (uint32_t i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        ek.sarj_bos[i] = kaynak_bos((kaynak_id_t)((uint32_t)KAYNAK_SARJ_A + i));
    }
    ek.kilit_zaman_asimi = g_kilit.zaman_asimi;
    ek.kilit_sira_ihlali = g_kilit.sira_ihlali;
    ek.kaynak_red = g_kilit.kaynak_red;
    ek.fencing_red = g_is.fencing_red;
    ek.rez_engellenen = g_rez.engellenen;
    ek.askiya = g_is.askiya;
    regmap_f4_kodla(&goruntu, &o, &t, urunler, &e, &ek, filo.w.simdi_ms);
}

static void goruntu_guncelle(void)
{
    uint64_t const simdi = simdi_ms();

    if (ayarlar.estop_istendi != 0U)
    {
        goruntu.sistem_durumu = HNG_SISTEM_ESTOP;
    }
    goruntu.calisma_s = (uint32_t)((simdi - baslangic_ms) / 1000U);
    goruntu.polis_kaybi = (uint16_t)(kova.dusurulen & 0xFFFFU);
    goruntu.robot_sayisi = filo.w.adet;
    memcpy(goruntu.robotlar, filo.w.robotlar, sizeof(goruntu.robotlar));
    for (uint8_t k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        uint64_t const yas = simdi - filo.son_hb_ms[k];

        goruntu.etkin_yetenek[k] = etkin(&goruntu.robotlar[k]);
        goruntu.hb_yasi_ms[k] = (k < filo.w.adet) ? (uint16_t)((yas > 0xFFFFU) ? 0xFFFFU : yas) : 0U;
    }
    f4_guncelle();
}

static void ayarlari_uygula(void)
{
    if (ayarlar.rng_tohumu != filo.w.tohum)
    {
        filo_uret_sim(ayarlar.rng_tohumu);
        ayarlar.rng_tohumu = filo.w.tohum;
        printf("modbus_sim: filo yeniden uretildi, tohum %lu, %u robot\n",
               (unsigned long)filo.w.tohum, filo.w.adet);
        fflush(stdout);
    }
    dispatcher_otomatik_stok(ayarlar.otomatik_stok);
    if (ayarlar.komut != 0U)
    {
        uint8_t const sonuc = dispatcher_komut(ayarlar.komut, ayarlar.siparis_sku, ayarlar.siparis_km,
                                               filo.w.simdi_ms);

        printf("modbus_sim: komut %u (sku %u, %u km) -> sonuc %u\n", ayarlar.komut,
               ayarlar.siparis_sku, ayarlar.siparis_km, sonuc);
        fflush(stdout);
        ayarlar.komut = 0U;
    }
    estop_yayini();
}

static int istemciye_hizmet(istemci_t *c)
{
    modbus_baglam_t const baglam = { &goruntu, &ayarlar };
    uint8_t cevap[MB_ADU_AZAMI];
    int n = (int)recv(c->soket, (char *)&c->tampon[c->dolu], (int)(sizeof(c->tampon) - c->dolu), 0);

    if (n <= 0)
    {
        return -1;      /* kapandi */
    }
    c->dolu += (size_t)n;

    for (;;)
    {
        size_t boy = 0U;
        mb_adu_t const d = modbus_adu_bul(c->tampon, c->dolu, &boy);

        if (d == MB_ADU_EKSIK)
        {
            break;
        }
        if (d == MB_ADU_GECERSIZ)
        {
            return -1;
        }
        goruntu_guncelle();
        ayarlar.rng_tohumu = filo.w.tohum;
        {
            int const izin = kova_izin(&kova, (uint32_t)simdi_ms());
            size_t const cb = modbus_isle(c->tampon, boy, cevap, &baglam, izin ? 0 : 1);
            ayarlari_uygula();
            goruntu_guncelle();
            if ((cb > 0U) && (send(c->soket, (const char *)cevap, (int)cb, 0) != (int)cb))
            {
                return -1;
            }
        }
        c->dolu -= boy;
        memmove(c->tampon, &c->tampon[boy], c->dolu);
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Ana dongu                                                                  */
/* ------------------------------------------------------------------------- */

static void udp_ac(const char *ip)
{
    udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    memset(&tlm_hedef, 0, sizeof(tlm_hedef));
    tlm_hedef.sin_family = AF_INET;
    (void)inet_pton(AF_INET, ip, &tlm_hedef.sin_addr);
    bus_hedef = tlm_hedef;
    tlm_hedef.sin_port = htons((uint16_t)tlm_portu);
    bus_hedef.sin_port = htons((uint16_t)bus_portu);
}

int main(int argc, char **argv)
{
    unsigned port = 1502U;
    uint32_t tohum = 12345U;
    const char *udp_ip = "127.0.0.1";
    int konum = 0;
    soket_t dinleyici;
    struct sockaddr_in adres;
    int evet = 1;
    uint64_t sonraki_adim;
    uint64_t sonraki_tlm;

    for (int i = 1; i < argc; i++)
    {
        if ((strcmp(argv[i], "--udp") == 0) && ((i + 1) < argc))
        {
            udp_ip = argv[++i];
        }
        else if ((strcmp(argv[i], "--tlm") == 0) && ((i + 1) < argc))
        {
            tlm_portu = (unsigned)strtoul(argv[++i], NULL, 10);
        }
        else if ((strcmp(argv[i], "--bus") == 0) && ((i + 1) < argc))
        {
            bus_portu = (unsigned)strtoul(argv[++i], NULL, 10);
        }
        else if ((strcmp(argv[i], "--hiz") == 0) && ((i + 1) < argc))
        {
            hiz = (unsigned)strtoul(argv[++i], NULL, 10);
            if ((hiz == 0U) || (hiz > HIZ_AZAMI))
            {
                fprintf(stderr, "modbus_sim: --hiz 1-%u olmali\n", HIZ_AZAMI);
                return 2;
            }
        }
        else if (konum == 0)
        {
            port = (unsigned)strtoul(argv[i], NULL, 10);
            konum++;
        }
        else if (konum == 1)
        {
            tohum = (uint32_t)strtoul(argv[i], NULL, 0);
            konum++;
        }
        else
        {
            fprintf(stderr, "modbus_sim: bilinmeyen arguman %s\n", argv[i]);
            return 2;
        }
    }

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        return 1;
    }
    (void)timeBeginPeriod(1U);
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    baslangic_ms = simdi_ms();
    srand((unsigned)baslangic_ms);
    regmap_ayarlar_varsayilan(&ayarlar);
    filo_uret_sim(tohum);
    ayarlar.rng_tohumu = filo.w.tohum;
    memset(&goruntu, 0, sizeof(goruntu));
    goruntu.sistem_durumu = HNG_SISTEM_RUN;
    goruntu.son_reset = HNG_RESET_POR;
    goruntu.min_bos_tampon = 20U;
    goruntu.oturum[0] = (uint16_t)(tohum >> 16);
    goruntu.oturum[1] = (uint16_t)tohum;
    goruntu.oturum[2] = 0x51A1U;    /* "SIM" */
    goruntu.oturum[3] = 0x0001U;
    goruntu.surum_ozeti = 0x51A10000U;
    goruntu_guncelle();
    kova_baslat(&kova, 100U, 20U, (uint32_t)simdi_ms());
    for (int i = 0; i < ISTEMCI_AZAMI; i++)
    {
        istemciler[i].soket = GECERSIZ_SOKET;
    }
    udp_ac(udp_ip);

    dinleyici = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    (void)setsockopt(dinleyici, SOL_SOCKET, SO_REUSEADDR, (const char *)&evet, sizeof(evet));
    memset(&adres, 0, sizeof(adres));
    adres.sin_family = AF_INET;
    adres.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    adres.sin_port = htons((uint16_t)port);
    if ((bind(dinleyici, (struct sockaddr *)&adres, sizeof(adres)) != 0) || (listen(dinleyici, 4) != 0))
    {
        fprintf(stderr, "modbus_sim: 127.0.0.1:%u acilamadi\n", port);
        return 1;
    }
    printf("modbus_sim: 127.0.0.1:%u hazir, tohum %lu, %u robot, UDP %s:%u/%u, hiz %ux\n", port,
           (unsigned long)filo.w.tohum, filo.w.adet, udp_ip, tlm_portu, bus_portu, hiz);
    fflush(stdout);

    sonraki_adim = simdi_ms() + KIN_ADIM_MS;
    sonraki_tlm = simdi_ms();

    for (;;)
    {
        fd_set okuma;
        soket_t en_buyuk = dinleyici;
        struct timeval bekleme;
        uint64_t simdi = simdi_ms();
        uint64_t hedef;

        /* Zamanli isler: 50 ms robot adimi, TELEM_PERIOD_MS telemetri. */
        if (simdi >= (sonraki_adim + GERIDE_AZAMI_MS))
        {
            sonraki_adim = simdi;                   /* cok geride (uyku): atla */
        }
        while (simdi >= sonraki_adim)
        {
            for (unsigned h = 0U; h < hiz; h++)
            {
                filo_adim();
            }
            sonraki_adim += KIN_ADIM_MS;
        }
        if (ayarlar.telemetri_acik == 0U)
        {
            sonraki_tlm = simdi;
        }
        else if (simdi >= sonraki_tlm)
        {
            telemetri_gonder();
            sonraki_tlm += ayarlar.telem_periyot_ms;
            if (simdi >= sonraki_tlm)
            {
                sonraki_tlm = simdi + ayarlar.telem_periyot_ms;
            }
        }
        else
        {
            /* zamani gelmedi */
        }

        hedef = sonraki_adim;
        if ((ayarlar.telemetri_acik != 0U) && (sonraki_tlm < hedef))
        {
            hedef = sonraki_tlm;
        }
        simdi = simdi_ms();
        {
            uint64_t const kalan = (hedef > simdi) ? (hedef - simdi) : 0U;

            bekleme.tv_sec = (long)(kalan / 1000U);
            bekleme.tv_usec = (long)((kalan % 1000U) * 1000U);
        }

        FD_ZERO(&okuma);
        FD_SET(dinleyici, &okuma);
        for (int i = 0; i < ISTEMCI_AZAMI; i++)
        {
            if (istemciler[i].soket != GECERSIZ_SOKET)
            {
                FD_SET(istemciler[i].soket, &okuma);
                if (istemciler[i].soket > en_buyuk)
                {
                    en_buyuk = istemciler[i].soket;
                }
            }
        }
        if (select((int)en_buyuk + 1, &okuma, NULL, NULL, &bekleme) < 0)
        {
            break;
        }

        if (FD_ISSET(dinleyici, &okuma))
        {
            soket_t yeni = accept(dinleyici, NULL, NULL);
            int yer = -1;

            for (int i = 0; (i < ISTEMCI_AZAMI) && (yer < 0); i++)
            {
                if (istemciler[i].soket == GECERSIZ_SOKET)
                {
                    yer = i;
                }
            }
            if ((yeni != GECERSIZ_SOKET) && (yer >= 0))
            {
                (void)setsockopt(yeni, IPPROTO_TCP, TCP_NODELAY, (const char *)&evet, sizeof(evet));
                istemciler[yer].soket = yeni;
                istemciler[yer].dolu = 0U;
            }
            else if (yeni != GECERSIZ_SOKET)
            {
                soket_kapat(yeni);      /* ucuncu istemci */
            }
        }

        for (int i = 0; i < ISTEMCI_AZAMI; i++)
        {
            if ((istemciler[i].soket != GECERSIZ_SOKET) && FD_ISSET(istemciler[i].soket, &okuma))
            {
                if (istemciye_hizmet(&istemciler[i]) != 0)
                {
                    soket_kapat(istemciler[i].soket);
                    istemciler[i].soket = GECERSIZ_SOKET;
                }
            }
        }
    }
    return 0;
}
