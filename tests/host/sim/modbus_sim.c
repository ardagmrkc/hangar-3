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
 *  - robotlar 2 ms adimla devriye gezer, her 100 ms heartbeat yayinlar,
 *  - TELEMETRY_ENABLE aciksa her TELEM_PERIOD_MS'de TELEMETRY (0x02),
 *  - ESTOP_ENGAGE yazilinca robotlar aninda durur, E-STOP (0x7F) yayinlanir,
 *  - RNG_SEED yazilan tohum farkliysa filo ve dunya yeniden uretilir
 *    (0: rastgele),
 *  - F4: COMMAND (HR 12) siparis / urun getirme komutunu Dispatcher'a verir,
 *    AUTO_RESTOCK coil'i otomatik urun girisini acar / kapatir; robotlar
 *    ve Dispatcher arasindaki butun otobus mesajlari 5002'ye aynalanir.
 *  - F5: E-STOP ve sistem komutlari (HR 20-22: BLACKBOX_DUMP, ESTOP_RELEASE,
 *    MODE_SET, CAPS_OVERRIDE) kartin Safety gorevindeki saf kodla
 *    (safety_isle, modlar.c) islenir; depo modlari robotlarin efektif
 *    yetenegine ve Dispatcher'a gider, MODE_SET / CAPS_OVERRIDE / NACK
 *    cerceveleri 5002'ye aynalanir. Olaylar (log_olay) kartin Logger'i gibi
 *    100 ms'de bir kara kutuya yazilir ve LOG_STREAM_ENABLE aciksa 40'arli
 *    LOG_RECORD (0x90) cerceveleriyle 5003'e gider. FAULT_INJECT yoktur
 *    (kartta da yalnizca debug derlemesinde).
 *  - F6: robot arizasi (SYS_KOMUT_ROBOT_ARIZA) simulatorde hep aciktir:
 *    robot hemen arizalanir / onarilir; COMM'daki robotun heartbeat'i
 *    kesilir, Modbus robot kaydi (kartta filo tablosu) donar.
 *  - F7: siparis, sistem komutu ve RNG_SEED yalnizca guvenli posta
 *    kutusundan (HR 1000, kartla ayni posta_kutusu.c); SESSION_ID her
 *    acilista rastgele, oturum anahtari PSK'den (secrets.h; yoksa ornek
 *    anahtar) turetilir. Filo yeniden uretimi (FILO_URET) acik.
 * Kartta Dispatcher komutu CmdQueue uzerinden en gec 50 ms sonra isler;
 * burada komut istek islenirken hemen islenir.
 * Kartta 192.168.10.1:5001 (telemetri), 192.168.10.255:5002 (otobus
 * aynasi) ve 192.168.10.1:5003 (log) olan hedefler burada varsayilan
 * 127.0.0.1:5001, :5002 ve :5003'tur.
 *
 * Kullanim: modbus_sim [port] [tohum] [--udp IP] [--tlm PORT] [--bus PORT] [--log PORT]
 *                      [--hiz N] [--fault TIP]
 *   port   Modbus TCP, varsayilan 1502 (Linux'ta 1024 alti portlar root ister)
 *   tohum  filo tohumu, varsayilan 12345 (12 robot; 73: 16 robot)
 *   --udp  UDP hedefi, varsayilan 127.0.0.1
 *   --tlm  telemetri portu, varsayilan 5001 (0: gonderme)
 *   --bus  otobus aynasi portu, varsayilan 5002 (0: gonderme)
 *   --log  log portu, varsayilan 5003 (0: gonderme)
 *   --fault TIP  kartsiz GUI denemesi: acilista TIP (1-7, FAULT_*) tipinde
 *          ornek bir fault kaydi (400-431) ve korunmus bir kara kutu
 *          (onceki "calismanin" 50 kaydi) varmis gibi baslar
 *   --hiz  simulasyon hizi 1-100, varsayilan 1: her 2 ms'de N robot adimi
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
#include "kripto.h"
#include "posta_kutusu.h"
#include "anahtar.h"
#include "psa/crypto.h"
#include "rezervasyon.h"
#include "modlar.h"
#include "log_kayit.h"
#include "log_host.h"
#include "fault_kayit.h"
#include "frame.h"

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
static uint32_t tlm_sayac;      /* F7: SEQ alt 16 biti, GMAC nonce'u */
static uint16_t estop_sira;

/* F5: Safety, Logger ve kara kutu (kartta safety.c, logger.c) */
#define LOG_TUR_MS          100U
#define LOG_PARTI_MS        1000U
#define LOG_DOKUM_TUR       2U
#define LOG_KUYRUK          128U

static safety_durum_t guv;
static kara_kutu_t kk;
static log_rec_t parti[LOG_CERCEVE_KAYIT];
static uint32_t parti_adet;
static uint64_t parti_basi;
static uint16_t log_sira;
static uint32_t log_cerceve;
static unsigned log_portu = 5003U;
static struct sockaddr_in log_hedef;
static uint32_t dokum_halka = BB_HALKA;
static uint32_t dokum_ind;
static uint32_t dokum_adet;
static uint8_t dokum_istendi;
static uint16_t f5_bus_sira;
static uint8_t son_sys_komut;
static uint8_t son_sys_sonuc;
static uint16_t sys_sayaci;
static uint8_t fault_vardi;
static posta_kutusu_t posta;        /* F7 */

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

    /* Kartla ayni (net_tx.c): oturum aciksa AUTH + GMAC; etiket
     * hesaplanamazsa cerceve gonderilmez. */
    uint8_t const imzali = posta.oturum.hazir;
    uint32_t const sayac = tlm_sayac;

    if (tlm_cerceve_kodla(filo.w.robotlar, filo.w.adet, (uint16_t)sayac, imzali, cerceve, sizeof(cerceve),
                          &yazilan) == CERCEVE_TAMAM)
    {
        tlm_sayac = sayac + 1U;
        if ((imzali == 0U) ||
            (oturum_tlm_imzala(&posta.oturum, sayac, cerceve, (uint32_t)yazilan) == KRIPTO_TAMAM))
        {
            udp_gonder(cerceve, yazilan, &tlm_hedef, tlm_portu);
        }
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
    /* Safety durumu dunyadan bagimsizdir: modlar ve CAPS_OVERRIDE kalir */
    memcpy(filo.w.depo_modu, guv.depo_modu, sizeof(filo.w.depo_modu));
    for (uint8_t k = 0U; k < filo.w.adet; k++)
    {
        filo.son_hb_ms[k] = simdi;
        filo.w.robotlar[k].caps_override = guv.caps_override[k];
    }
}

static uint16_t etkin(const robot_t *r)
{
    return etkin_yetenek_hesapla(r, guv.depo_modu);
}

static void filo_adim(void)
{
    uint32_t const izin = (guv.estop == 0U) ? 1U : 0U;
    uint64_t const simdi = simdi_ms();

    /* Robot adimlari, otobus (TASK_ASSIGN / ACK / ...) ve Dispatcher turu;
     * her otobus mesaji 5002'ye aynalanir. */
    dunya_adim(&filo.w, izin, bus_yayinla);

    filo.hb_sayac++;
    for (uint8_t k = 0U; k < filo.w.adet; k++)
    {
        robot_t *const r = &filo.w.robotlar[k];

        if ((filo.hb_sayac >= HB_ADIM_SAYISI) && (davranis_sessiz(&filo.w.davranis[k]) == 0U))
        {
            bus_mesaj_t m;

            /* F6: COMM arizasindaki robot heartbeat gondermez */

            /* kartta BusRouter heartbeat'i kaydeder ve 5002'ye aynalar */
            bus_hb_hazirla(&m, r, filo.w.davranis[k].dugum, filo.hb_sira[k]);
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

/* ------------------------------------------------------------------------- */
/* Logger ve kara kutu (kartta logger.c)                                      */
/* ------------------------------------------------------------------------- */

static void log_cerceve_gonder(uint8_t bayrak, const log_rec_t *k, uint32_t adet)
{
    static uint8_t yuk[LOG_YUK_AZAMI];
    static uint8_t cerceve[HNG_BASLIK_BOYU + LOG_YUK_AZAMI + HNG_CRC_BOYU];
    size_t const yb = log_yuk_kodla(bayrak, k, adet, yuk, sizeof(yuk));
    hng_cerceve_t c;
    size_t yazilan = 0U;

    memset(&c, 0, sizeof(c));
    c.tip = HNG_TIP_LOG_RECORD;
    c.kaynak = HNG_DUGUM_STM32;
    c.hedef = HNG_DUGUM_PC;
    c.sira = log_sira;
    c.yuk_boyu = (uint16_t)yb;
    c.yuk = yuk;
    if ((yb > 0U) && (cerceve_kodla(&c, cerceve, sizeof(cerceve), &yazilan) == CERCEVE_TAMAM))
    {
        log_sira++;
        log_cerceve++;
        udp_gonder(cerceve, yazilan, &log_hedef, log_portu);
    }
}

static void log_yaz(uint8_t src, uint8_t seviye, uint16_t olay, const uint8_t *a, uint32_t boy)
{
    log_olay(src, seviye, olay, a, boy);
}

static void dokum_adimi(void)
{
    if ((dokum_halka == BB_HALKA) && (dokum_istendi != 0U))
    {
        dokum_istendi = 0U;
        dokum_halka = bb_bul(&kk, BB_KORUNAN);
        if (dokum_halka == BB_HALKA)
        {
            dokum_halka = bb_bul(&kk, BB_AKTIF);
        }
        dokum_ind = 0U;
        dokum_adet = (dokum_halka < BB_HALKA) ? kk.halka[dokum_halka].adet : 0U;
        if (dokum_adet == 0U)
        {
            dokum_halka = BB_HALKA;
        }
    }
    for (uint32_t n = 0U; (n < LOG_DOKUM_TUR) && (dokum_halka < BB_HALKA); n++)
    {
        log_rec_t tampon[LOG_CERCEVE_KAYIT];
        uint32_t adet = 0U;
        uint8_t bayrak = LOG_BAYRAK_REPLAY;

        while ((adet < LOG_CERCEVE_KAYIT) && ((dokum_ind + adet) < dokum_adet))
        {
            tampon[adet] = *bb_kayit(&kk, dokum_halka, dokum_ind + adet);
            adet++;
        }
        if ((dokum_ind + adet) >= dokum_adet)
        {
            bayrak |= LOG_BAYRAK_SON;
        }
        log_cerceve_gonder(bayrak, tampon, adet);
        dokum_ind += adet;
        if (dokum_ind >= dokum_adet)
        {
            uint8_t a[LOG_ARG_BOYU];

            memset(a, 0, sizeof(a));
            log_arg16(a, 0U, (uint16_t)dokum_adet);
            if (kk.halka[dokum_halka].durum == BB_KORUNAN)
            {
                bb_korunani_birak(&kk);
            }
            dokum_halka = BB_HALKA;
            log_yaz(LOG_SRC_LOGGER, HNG_LOG_INFO, EVT_BLACKBOX_DUMP, a, 2U);
        }
    }
}

/* Kartta Logger gorevi: 100 ms'de LogQueue'dan en fazla 128 kayit. */
static void logger_tur(void)
{
    static log_rec_t al[LOG_KUYRUK];
    uint64_t const simdi = simdi_ms();
    uint32_t const n = log_host_al(al, LOG_KUYRUK);

    log_host_seviye((uint8_t)ayarlar.log_seviyesi);
    for (uint32_t i = 0U; i < n; i++)
    {
        bb_ekle(&kk, &al[i]);
        if (ayarlar.log_akisi_acik != 0U)
        {
            if (parti_adet == 0U)
            {
                parti_basi = simdi;
            }
            parti[parti_adet] = al[i];
            parti_adet++;
            if (parti_adet >= LOG_CERCEVE_KAYIT)
            {
                log_cerceve_gonder(0U, parti, parti_adet);
                parti_adet = 0U;
            }
        }
    }
    if ((parti_adet > 0U) && ((simdi - parti_basi) >= LOG_PARTI_MS))
    {
        log_cerceve_gonder(0U, parti, parti_adet);
        parti_adet = 0U;
    }
    dokum_adimi();
}

/* --fault: onceki calisma fault'la bitmis gibi (kartsiz GUI denemesi). */
static void ornek_fault(unsigned tip)
{
    static const uint32_t cfsr[FAULT_TIP_SAYISI] =
    {
        0U, 0U, 0x00000082UL, 0x00008200UL, 0x02000000UL, 0U, 0U, 0U
    };
    static const char *const gorev[FAULT_TIP_SAYISI] =
    {
        "?", "Robot10", "Robot10", "Dispatcher", "Dispatcher", "Dispatcher", "Robot10", "Mesgul10"
    };
    fault_record_t f;

    memset(&f, 0, sizeof(f));
    f.type = tip;
    f.pc = 0x08001234UL;
    f.lr = 0x08001201UL;
    f.xpsr = 0x61000000UL;
    f.cfsr = cfsr[tip];
    f.hfsr = (tip == FAULT_HARD) ? 0x40000000UL : 0U;
    f.mmfar = (tip == FAULT_MEM) ? 0x00000000UL : 0U;
    f.bfar = (tip == FAULT_BUS) ? 0x60000000UL : 0U;
    f.exc_return = 0xFFFFFFEDUL;
    f.tick = 61234U;
    f.line = (tip == FAULT_ASSERT) ? 123U : 0U;
    f.boot_fail_count = 1U;
    f.wdg_maske = (tip == FAULT_IWDG) ? 0x00000020UL : 0U;
    fault_gorev_adi_yaz(&f, gorev[tip]);
    fault_muhurle(&f);
    fault_regmap_kodla(&f, goruntu.fault);
    goruntu.son_acilis_fault = 1U;
    goruntu.son_reset = (tip == FAULT_IWDG) ? HNG_RESET_IWDG : HNG_RESET_FAULT;
    fault_vardi = 1U;

    /* Onceki calismanin kara kutusu: 50 kayit (olay katalogu bicimi; her
     * dorduncusu JOB_ASSIGN, kalanlar POS), sonra FAULT_RECORD ve "reset" */
    for (uint32_t i = 0U; i < 50U; i++)
    {
        log_rec_t k;
        uint8_t a[LOG_ARG_BOYU];
        uint8_t const robot = (uint8_t)(HNG_DUGUM_ROBOT_ILK + (i % 12U));

        memset(a, 0, sizeof(a));
        if ((i % 4U) == 0U)
        {
            log_arg16(a, 0U, (uint16_t)(100U + i));    /* is    */
            log_arg16(a, 2U, 1U);                      /* epoch */
            a[4] = robot;
            a[5] = IS_TUR_PICK;
            a[6] = IS_ONC_NORMAL;
            log_kayit_doldur(&k, 11000000U + (i * 1000000U), (uint16_t)(400U + i), LOG_SRC_DISPATCHER,
                             HNG_LOG_INFO, EVT_JOB_ASSIGN, a, 7U);
        }
        else
        {
            log_arg32(a, 0U, 2500U * (i % 10U));
            log_arg32(a, 4U, 1250U + (2500U * (i % 7U)));
            a[12] = HNG_RDURUM_MOVING;
            a[13] = (uint8_t)(90U - i);
            log_arg16(a, 14U, (uint16_t)(100U + (i & ~3U)));
            log_kayit_doldur(&k, 11000000U + (i * 1000000U), (uint16_t)(400U + i), robot,
                             HNG_LOG_INFO, EVT_POS, a, 16U);
        }
        bb_ekle(&kk, &k);
    }
    {
        log_rec_t k;
        uint8_t a[LOG_ARG_BOYU];

        memset(a, 0, sizeof(a));
        a[0] = (uint8_t)tip;
        log_arg32(a, 4U, f.pc);
        log_arg32(a, 8U, f.lr);
        log_arg32(a, 12U, f.cfsr);
        log_arg32(a, 16U, f.line);
        log_kayit_doldur(&k, 61234000U, 450U, LOG_SRC_SISTEM, HNG_LOG_ERROR, EVT_FAULT_RECORD, a, 20U);
        bb_ekle(&kk, &k);
    }
    (void)bb_acilis(&kk, 2U);
}

/* ------------------------------------------------------------------------- */
/* Safety (kartta safety.c)                                                   */
/* ------------------------------------------------------------------------- */

static void f5_bus(bus_mesaj_t *m)
{
    f5_bus_sira++;
    bus_yayinla(m);
}

static void estop_yayini(void)
{
    if ((ayarlar.estop_istendi != 0U) && (guv.estop == 0U))
    {
        safety_msg_t const s = { SAFETY_ESTOP, ESTOP_SRC_MODBUS, 0U };
        uint8_t a[LOG_ARG_BOYU];
        bus_mesaj_t m;

        (void)safety_isle(&guv, &s);

        /* kartta robotlar E-STOP mesajiyla aninda (dt 0) durur */
        for (uint8_t k = 0U; k < filo.w.adet; k++)
        {
            davranis_adim(&filo.w.davranis[k], &filo.w.robotlar[k], etkin(&filo.w.robotlar[k]), 0U, 0U);
        }
        bus_estop_hazirla(&m, estop_sira);
        estop_sira++;
        bus_yayinla(&m);
        memset(a, 0, sizeof(a));
        a[0] = ESTOP_SRC_MODBUS;
        log_yaz(LOG_SRC_SAFETY, HNG_LOG_WARN, EVT_ESTOP, a, 1U);
    }
}

static uint8_t sys_sonucu(uint8_t s)
{
    return (s == SAFETY_TAMAM) ? SYS_SONUC_TAMAM : ((s == SAFETY_DEGISMEDI) ? SYS_SONUC_DEGISMEDI : SYS_SONUC_RED);
}

static void sys_komut_isle(void)
{
    safety_msg_t m = { 0U, (uint8_t)ayarlar.sys_arg1, ayarlar.sys_arg2 };
    uint8_t a[LOG_ARG_BOYU];
    bus_mesaj_t b;
    uint8_t sonuc;

    memset(a, 0, sizeof(a));
    son_sys_komut = ayarlar.sys_komut;
    son_sys_sonuc = SYS_SONUC_TAMAM;
    switch (ayarlar.sys_komut)
    {
    case SYS_KOMUT_KARA_KUTU:
        dokum_istendi = 1U;
        break;
    case SYS_KOMUT_ESTOP_KALDIR:
        m.tur = SAFETY_ESTOP_KALDIR;        /* TODO(F7): guvenli posta kutusu */
        sonuc = safety_isle(&guv, &m);
        son_sys_sonuc = sys_sonucu(sonuc);
        if (sonuc == SAFETY_TAMAM)
        {
            ayarlar.estop_istendi = 0U;
            log_yaz(LOG_SRC_SAFETY, HNG_LOG_WARN, EVT_ESTOP_RELEASE, a, 0U);
        }
        break;
    case SYS_KOMUT_MOD:
    {
        uint8_t const eski = guv.depo_modu[m.a];

        m.tur = SAFETY_MOD;
        sonuc = safety_isle(&guv, &m);
        son_sys_sonuc = sys_sonucu(sonuc);
        if (sonuc == SAFETY_TAMAM)
        {
            memcpy(filo.w.depo_modu, guv.depo_modu, sizeof(filo.w.depo_modu));
            bus_mesaj_baslat(&b, HNG_TIP_MODE_SET, HNG_DUGUM_STM32, (uint8_t)(HNG_HEDEF_DEPO_A + m.a), f5_bus_sira);
            bus_ekle8(&b, m.a);
            bus_ekle8(&b, (uint8_t)m.b);
            f5_bus(&b);
            a[0] = m.a;
            a[1] = eski;
            a[2] = (uint8_t)m.b;
            log_yaz(LOG_SRC_SAFETY, HNG_LOG_WARN, EVT_MODE_CHANGE, a, 3U);
        }
        break;
    }
    case SYS_KOMUT_CAPS:
        m.tur = SAFETY_CAPS;
        sonuc = safety_isle(&guv, &m);
        son_sys_sonuc = sys_sonucu(sonuc);
        a[0] = (uint8_t)(HNG_DUGUM_ROBOT_ILK + m.a);
        log_arg16(a, 2U, m.b);
        if (sonuc == SAFETY_TAMAM)
        {
            if (m.a < filo.w.adet)
            {
                filo.w.robotlar[m.a].caps_override = m.b;
            }
            bus_mesaj_baslat(&b, HNG_TIP_CAPS_OVERRIDE, HNG_DUGUM_STM32, (uint8_t)(HNG_DUGUM_ROBOT_ILK + m.a),
                             f5_bus_sira);
            bus_ekle16(&b, m.b);
            log_yaz(LOG_SRC_SAFETY, HNG_LOG_INFO, EVT_CAPS_OVERRIDE, a, 4U);
        }
        else
        {
            bus_mesaj_baslat(&b, HNG_TIP_ACK, HNG_DUGUM_STM32, HNG_DUGUM_PC, f5_bus_sira);
            bus_ekle8(&b, HNG_TIP_CAPS_OVERRIDE);
            bus_ekle8(&b, 0U);              /* NACK */
            bus_ekle8(&b, (uint8_t)(HNG_DUGUM_ROBOT_ILK + m.a));
            bus_ekle8(&b, 1U);              /* yetenek bagimliligi */
            bus_ekle16(&b, m.b);
            log_yaz(LOG_SRC_SAFETY, HNG_LOG_WARN, EVT_CAPS_NACK, a, 4U);
        }
        f5_bus(&b);
        break;
    case SYS_KOMUT_ROBOT_ARIZA:
        /* F6: kartta robot gorevi bir sonraki adimda uygular; burada hemen */
        if (ayarlar.sys_arg1 < filo.w.adet)
        {
            dunya_ariza(&filo.w, (uint8_t)ayarlar.sys_arg1, (uint8_t)ayarlar.sys_arg2);
        }
        else
        {
            son_sys_sonuc = SYS_SONUC_RED;
        }
        break;
    case SYS_KOMUT_ZAMANLAMA_SIFIRLA:
        /* F8: simulatorde DWT ve FreeRTOS yok; tablo (500-599) hep 0 kalir */
        break;
    default:
        son_sys_sonuc = SYS_SONUC_YOK;      /* ENJEKSIYON: simulatorde yok */
        break;
    }
    sys_sayaci++;
    ayarlar.sys_komut = SYS_KOMUT_YOK;
}

static uint16_t doymali(uint32_t d)
{
    return (d > 0xFFFFU) ? 0xFFFFU : (uint16_t)d;
}

/* Kartta modbus_srv.c guvenlik_kodla */
static void guvenlik_kodla(void)
{
    uint16_t *const g = goruntu.guvenlik;
    uint32_t const korunan = bb_bul(&kk, BB_KORUNAN);

    g[REG_GV_SON_KOMUT] = son_sys_komut;
    g[REG_GV_SON_SONUC] = son_sys_sonuc;
    g[REG_GV_KOMUT_SAYACI] = sys_sayaci;
    g[REG_GV_CAPS_RED] = doymali(guv.caps_red);
    g[REG_GV_ESTOP_KAYNAK] = guv.estop_kaynak;
    g[REG_GV_ESTOP_SAYISI] = doymali(guv.estop_sayisi);
    g[REG_GV_ARDISIK] = fault_vardi;
    g[REG_GV_GUVENLI_MOD] = 0U;
    g[REG_GV_KORUNAN_KAYIT] = (korunan < BB_HALKA) ? doymali(kk.halka[korunan].adet) : 0U;
    g[REG_GV_LOG_SEQ] = log_host_seq();
    g[REG_GV_LOG_KAYIT] = (uint16_t)(log_host_yazilan() >> 16U);
    g[REG_GV_LOG_KAYIT + 1U] = (uint16_t)(log_host_yazilan() & 0xFFFFU);
    g[REG_GV_LOG_DROPS] = (uint16_t)(log_host_kayip() >> 16U);
    g[REG_GV_LOG_DROPS + 1U] = (uint16_t)(log_host_kayip() & 0xFFFFU);
    g[REG_GV_LOG_CERCEVE] = (uint16_t)(log_cerceve & 0xFFFFU);
    g[REG_GV_ENJEKSIYON] = 0U;
    for (uint32_t k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        g[REG_GV_CAPS_OVERRIDE + k] = guv.caps_override[k];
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
    ek.robot_ariza_izinli = ayarlar.robot_ariza_izinli;
    for (uint8_t k = 0U; k < filo.w.adet; k++)
    {
        dv_sayac_t const *const c = &filo.w.davranis[k].sayac;

        ek.kendi_toparlama += c->toparlama;
        ek.servis_ustlenme += c->servis_ustlenme;
        ek.servis_onarim += c->servis_onarim;
        if (c->en_uzun_servis_ms > ek.en_uzun_servis_ms)
        {
            ek.en_uzun_servis_ms = c->en_uzun_servis_ms;
        }
    }
    regmap_f4_kodla(&goruntu, &o, &t, urunler, &e, &ek, filo.w.simdi_ms);
}

static void goruntu_guncelle(void)
{
    uint64_t const simdi = simdi_ms();

    ayarlar.estop_istendi = (guv.estop != 0U) ? 1U : ayarlar.estop_istendi;
    goruntu.sistem_durumu = (ayarlar.estop_istendi != 0U) ? HNG_SISTEM_ESTOP : HNG_SISTEM_RUN;
    for (uint32_t d = 0U; d < HNG_DEPO_SAYISI; d++)
    {
        goruntu.depo_modu[d] = guv.depo_modu[d];    /* uint8_t -> register */
    }
    goruntu.log_kaybi = doymali(log_host_kayip());
    goruntu.calisma_s = (uint32_t)((simdi - baslangic_ms) / 1000U);
    goruntu.polis_kaybi = (uint16_t)(kova.dusurulen & 0xFFFFU);
    goruntu.robot_sayisi = filo.w.adet;
    /* F6: kartta filo tablosu; COMM arizasindaki robotun kaydi donar */
    memcpy(goruntu.robotlar, filo.w.gorunen, sizeof(goruntu.robotlar));
    for (uint8_t k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        uint64_t const yas = simdi - filo.son_hb_ms[k];

        goruntu.etkin_yetenek[k] = etkin(&goruntu.robotlar[k]);
        goruntu.hb_yasi_ms[k] = (k < filo.w.adet) ? (uint16_t)((yas > 0xFFFFU) ? 0xFFFFU : yas) : 0U;
    }
    f4_guncelle();
    guvenlik_kodla();
    posta_kodla(&posta, tlm_sayac, (uint16_t)kripto_arka_uc(), goruntu.guvenli_yanit, goruntu.guvenli_sayac);
}

/* F7: posta kutusunun reddettigi istek log'a (kartla ayni: arg sayac u32). */
static void guvenlik_olayi(void)
{
    if (posta.olay != 0U)
    {
        uint8_t a[4];

        log_arg32(a, 0U, posta.olay_sayac);
        log_yaz(LOG_SRC_MODBUS, HNG_LOG_WARN, posta.olay, a, 4U);
        printf("modbus_sim: guvenli istek reddedildi: %s, sayac %lu\n",
               (posta.olay == EVT_SEC_REPLAY) ? "SEC_REPLAY" : "SEC_TAG_FAIL",
               (unsigned long)posta.olay_sayac);
        fflush(stdout);
        posta.olay = 0U;
    }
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
    if (ayarlar.sys_komut != SYS_KOMUT_YOK)
    {
        sys_komut_isle();
    }
    estop_yayini();
}

static int istemciye_hizmet(istemci_t *c)
{
    modbus_baglam_t const baglam = { &goruntu, &ayarlar, &posta };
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
            guvenlik_olayi();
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
    log_hedef = tlm_hedef;
    tlm_hedef.sin_port = htons((uint16_t)tlm_portu);
    bus_hedef.sin_port = htons((uint16_t)bus_portu);
    log_hedef.sin_port = htons((uint16_t)log_portu);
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
    uint64_t sonraki_log;
    unsigned fault_tipi = 0U;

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
        else if ((strcmp(argv[i], "--log") == 0) && ((i + 1) < argc))
        {
            log_portu = (unsigned)strtoul(argv[++i], NULL, 10);
        }
        else if ((strcmp(argv[i], "--fault") == 0) && ((i + 1) < argc))
        {
            fault_tipi = (unsigned)strtoul(argv[++i], NULL, 10);
            if ((fault_tipi == 0U) || (fault_tipi >= FAULT_TIP_SAYISI))
            {
                fprintf(stderr, "modbus_sim: --fault 1-%u olmali\n", FAULT_TIP_SAYISI - 1U);
                return 2;
            }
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
    ayarlar.robot_ariza_izinli = 1U;    /* F6: simulatorde robot arizasi hep acik */
    ayarlar.filo_uretimi_izinli = 1U;   /* F7: FILO_URET (araclar ve GUI filo uretir) */
    safety_durum_baslat(&guv);
    log_host_sifirla();
    log_host_kapasite(LOG_KUYRUK);              /* kartta LogQueue 128 */
    (void)bb_acilis(&kk, 1U);
    filo_uret_sim(tohum);
    ayarlar.rng_tohumu = filo.w.tohum;
    memset(&goruntu, 0, sizeof(goruntu));
    goruntu.sistem_durumu = HNG_SISTEM_RUN;
    goruntu.son_reset = HNG_RESET_POR;
    goruntu.min_bos_tampon = 20U;
    {
        /* F7: SESSION_ID her acilista rastgele (kartta donanim RNG) */
        static const uint8_t psk[OTURUM_PSK_BOYU] = HNG_PSK;
        uint8_t id[OTURUM_ID_BOYU];

        if ((kripto_baslat() != KRIPTO_TAMAM) || (psa_generate_random(id, sizeof(id)) != PSA_SUCCESS) ||
            (posta_baslat(&posta, id, psk) != KRIPTO_TAMAM))
        {
            fprintf(stderr, "modbus_sim: guvenli oturum acilamadi\n");
            return 1;
        }
        oturum_id_reg(id, goruntu.oturum);
        kripto_olcum_kodla(goruntu.kripto_olcum);   /* PC: CRYP yok, olcum yok */
        goruntu.guvenli_oturum_hazir = posta.oturum.hazir;
#if defined(HNG_ORNEK_ANAHTAR)
        /* stderr: stdout'un ilk satiri "hazir" satiridir (testler onu bekler) */
        fprintf(stderr, "modbus_sim: UYARI: secrets.h yok, herkese acik ornek anahtar kullaniliyor\n");
#endif
    }
    goruntu.surum_ozeti = 0x51A10000U;
    if (fault_tipi != 0U)
    {
        ornek_fault(fault_tipi);
    }
    {
        uint8_t a[LOG_ARG_BOYU];

        memset(a, 0, sizeof(a));
        a[0] = (uint8_t)goruntu.son_reset;
        a[1] = (uint8_t)fault_tipi;
        a[2] = fault_vardi;
        log_arg32(a, 4U, goruntu.surum_ozeti);
        log_yaz(LOG_SRC_SISTEM, HNG_LOG_INFO, EVT_BOOT, a, 8U);
    }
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
    printf("modbus_sim: 127.0.0.1:%u hazir, tohum %lu, %u robot, UDP %s:%u/%u/%u, hiz %ux\n", port,
           (unsigned long)filo.w.tohum, filo.w.adet, udp_ip, tlm_portu, bus_portu, log_portu, hiz);
    fflush(stdout);

    sonraki_adim = simdi_ms() + KIN_ADIM_MS;
    sonraki_tlm = simdi_ms();
    sonraki_log = simdi_ms() + LOG_TUR_MS;

    for (;;)
    {
        fd_set okuma;
        soket_t en_buyuk = dinleyici;
        struct timeval bekleme;
        uint64_t simdi = simdi_ms();
        uint64_t hedef;

        /* Log zaman damgasi: kartta TIM2 (1 MHz), burada calisma suresi. */
        log_host_saat_us((uint32_t)((simdi - baslangic_ms) * 1000U));

        /* Zamanli isler: KIN_ADIM_MS (2 ms) robot adimi, TELEM_PERIOD_MS telemetri. */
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
        if (simdi >= sonraki_log)
        {
            logger_tur();
            sonraki_log = simdi + LOG_TUR_MS;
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

        hedef = (sonraki_log < sonraki_adim) ? sonraki_log : sonraki_adim;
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
