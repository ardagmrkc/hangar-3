/*
 * modbus_sim.c - kartsiz Modbus TCP simulatoru (PC)
 *
 * Firmware'in donanimdan bagimsiz kodunu (regmap, modbus_pdu, policer,
 * fleet_gen) PC'de bir TCP sunucusunun arkasinda calistirir. Boylece
 * tools/modbus_test.py, GUI ve NUnit testleri kart olmadan denenebilir;
 * CI'da da entegrasyon testi olarak kosar. Soket katmani kartinkinden
 * farklidir (Winsock / BSD), istek isleme birebir aynidir.
 *
 * Kullanim: modbus_sim [port] [tohum]
 *   port   varsayilan 1502 (Linux'ta 1024 alti portlar root ister)
 *   tohum  filo tohumu, varsayilan 12345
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
#include "fleet_gen.h"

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

typedef struct
{
    soket_t soket;
    size_t dolu;
    uint8_t tampon[MB_ADU_AZAMI];
} istemci_t;

static regmap_goruntu_t goruntu;
static regmap_ayarlar_t ayarlar;
static kova_t kova;
static istemci_t istemciler[ISTEMCI_AZAMI];
static uint64_t baslangic_ms;

static uint64_t simdi_ms(void)
{
    struct timespec t;
    (void)timespec_get(&t, TIME_UTC);
    return ((uint64_t)t.tv_sec * 1000U) + ((uint64_t)t.tv_nsec / 1000000U);
}

static void goruntu_guncelle(void)
{
    if (ayarlar.estop_istendi != 0U)
    {
        goruntu.sistem_durumu = HNG_SISTEM_ESTOP;
    }
    goruntu.calisma_s = (uint32_t)((simdi_ms() - baslangic_ms) / 1000U);
    goruntu.polis_kaybi = (uint16_t)(kova.dusurulen & 0xFFFFU);
    for (uint8_t k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        goruntu.etkin_yetenek[k] = (uint16_t)(goruntu.robotlar[k].caps & goruntu.robotlar[k].caps_override);
    }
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
        {
            int const izin = kova_izin(&kova, (uint32_t)simdi_ms());
            size_t const cb = modbus_isle(c->tampon, boy, cevap, &baglam, izin ? 0 : 1);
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

int main(int argc, char **argv)
{
    unsigned port = (argc > 1) ? (unsigned)strtoul(argv[1], NULL, 10) : 1502U;
    uint32_t tohum = (argc > 2) ? (uint32_t)strtoul(argv[2], NULL, 0) : 12345U;
    soket_t dinleyici;
    struct sockaddr_in adres;
    int evet = 1;

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    baslangic_ms = simdi_ms();
    regmap_ayarlar_varsayilan(&ayarlar);
    memset(&goruntu, 0, sizeof(goruntu));
    goruntu.sistem_durumu = HNG_SISTEM_RUN;
    goruntu.robot_sayisi = filo_uret(tohum, goruntu.robotlar);
    goruntu.son_reset = HNG_RESET_POR;
    goruntu.min_bos_tampon = 20U;
    goruntu.oturum[0] = (uint16_t)(tohum >> 16);
    goruntu.oturum[1] = (uint16_t)tohum;
    goruntu.oturum[2] = 0x51A1U;    /* "SIM" */
    goruntu.oturum[3] = 0x0001U;
    goruntu.surum_ozeti = 0x51A10000U;
    kova_baslat(&kova, 100U, 20U, (uint32_t)simdi_ms());
    for (int i = 0; i < ISTEMCI_AZAMI; i++)
    {
        istemciler[i].soket = GECERSIZ_SOKET;
    }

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
    printf("modbus_sim: 127.0.0.1:%u hazir, tohum %lu, %u robot\n", port,
           (unsigned long)tohum, goruntu.robot_sayisi);
    fflush(stdout);

    for (;;)
    {
        fd_set okuma;
        soket_t en_buyuk = dinleyici;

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
        if (select((int)en_buyuk + 1, &okuma, NULL, NULL, NULL) < 0)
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
