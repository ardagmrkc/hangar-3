/*
 * modbus_srv.c - ModbusSrv gorevi: Modbus TCP sunucusu (port 502)
 *
 * Yapi: tek gorev, bir dinleyen soket ve en fazla iki istemci soketi,
 * hepsi tek bir FreeRTOS_select() kumesinde. Dinleyen soket kumedeyken
 * Plus-TCP yeni istemci soketini de kumeye kendisi ekler (READ | EXCEPT).
 * Backlog 2: ucuncu baglanti istegi yigin tarafindan RST ile reddedilir.
 *
 * Her istemcinin kendi tamponu vardir; TCP akisi parca parca gelse de
 * modbus_adu_bul() tam ADU'yu ayirir. Her ADU bir jeton harcar (policer);
 * jeton yoksa istek islenmez, exception 06 doner.
 *
 * F3: her istekten sonra ayar degisiklikleri uygulanir:
 *  - ESTOP_ENGAGE (F5): SafetyQueue'ya E-STOP komutu konur; SysEvents,
 *    motion_enable ve otobus yayini Safety gorevinin isidir. Coil E-STOP
 *    durumunu okur (buton da kurar); 0 yazmak E-STOP'u kaldirmaz,
 *  - RNG_SEED: yazilan tohum filonun tohumundan farkliysa filo yeniden
 *    uretilir (0: donanim RNG); register her zaman kullanilan tohumu okur,
 *  - TELEMETRY_ENABLE ve TELEM_PERIOD_MS NetTx'e verilir.
 *
 * F4:
 *  - COMMAND (HR 12) yazilinca komut (ORDER_SKU, ORDER_KM ile) CmdQueue'ya
 *    konur ve register sifirlanir; Dispatcher isler, sonucu ozette gorunur.
 *    Kuyruk doluysa komut atilir ve CMD_QUEUE_DROPS artar.
 *  - AUTO_RESTOCK coil'i Dispatcher'a verilir.
 *  - Her istekten once siparis ozeti, siparis / urun / is tablolari kendi
 *    kilitleriyle (sirayla, ikisi birden tutulmadan) kopyalanip register
 *    dizilerine kodlanir. Kilit 10 ms'de alinamazsa onceki kopya kalir.
 *  - Filo yeniden uretimi butun gorevlerin durmasini bekler (en fazla
 *    250 ms, filo.h "durak"); bu sure boyunca istemcilere cevap gecikir.
 *
 * F5:
 *  - Sistem komutu (HR 20-22): BLACKBOX_DUMP Logger'a, ESTOP_KALDIR /
 *    MODE_SET / CAPS_OVERRIDE SafetyQueue'ya, FAULT_INJECT (yalnizca
 *    debug) enjeksiyon modulune gider.
 *  - Acilistaki fault kaydi 400-431'e, Safety / Logger / boot sayaci
 *    guvenlik bloguna (440-471) kodlanir; LOG_LEVEL ve LOG_STREAM_ENABLE
 *    Logger'a verilir. Her turda wdg_checkin(WDG_MODBUS).
 *
 * F7: siparis komutu, sistem komutu ve RNG_SEED yalnizca guvenli posta
 * kutusundan (HR 1000, posta_kutusu.c) yazilir; dogrulanan komut ayni
 * alanlara yazilir ve yukaridaki yoldan yurur. Oturum anahtari acilista
 * PSK ve SESSION_ID'den turetilir (oturum.c). Etiket hatasi ve replay
 * SEC_TAG_FAIL / SEC_REPLAY olarak log'a yazilir.
 *
 * HNG-R-01: sonsuz bekleme yok (select 1 s, alma DONTWAIT, gonderme 10 ms).
 * HNG-R-02: gorev statik; soketler ve select kumesi Plus-TCP'nin heap'inden
 * (dinamik bellek yalnizca Plus-TCP icin acik).
 */
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_IP.h"
#include "FreeRTOS_Sockets.h"
#include "NetworkBufferManagement.h"
#include "gorev_tablosu.h"
#include "modbus_srv.h"
#include "modbus_pdu.h"
#include "regmap.h"
#include "policer.h"
#include "filo.h"
#include "bus_router.h"
#include "sys_olaylar.h"
#include "dispatcher.h"
#include "dispatcher_gorevi.h"
#include "envanter.h"
#include "is_tablosu.h"
#include "kilit.h"
#include "rezervasyon.h"
#include "safety.h"
#include "logger.h"
#include "fault.h"
#include "surum.h"
#include "enjeksiyon.h"
#include "robot_gorevi.h"
#include "monitor.h"
#include "wdg.h"
#include "kripto.h"
#include "posta_kutusu.h"
#include "anahtar.h"
#include "net_tx.h"
#include "wcet.h"
#include "dsp_profil.h"

#include <string.h>

#define SECIM_BEKLEME_MS    1000U   /* olay yoksa en gec bu kadar sonra uyan   */
#define KAPANIS_BEKLEME_MS  50U     /* kapanan istemci varken select suresi    */
#define KAPANIS_SINIRI_MS   500U    /* FIN el sikismasi icin en fazla bekleme  */
#define AG_BEKLEME_MS       1000U
#define RNG_DENEME_AZAMI    16U
/* Tampondaki tam ADU'larin hepsi tek turda islenir: en kisa ADU 8 bayttir. */
#define ADU_TUR_AZAMI       ((MB_ADU_AZAMI / 8U) + 1U)
/* Soketten okuma turu: tampon dolup bosaldikca tekrar okunur. */
#define OKUMA_TUR_AZAMI     4U

typedef struct
{
    Socket_t   soket;                   /* FREERTOS_INVALID_SOCKET: bos slot */
    size_t     dolu;
    uint8_t    kapaniyor;
    TickType_t kapanis_basi;
    uint8_t    tampon[MB_ADU_AZAMI];
} istemci_t;

modbus_durumu_t g_modbus;

/* F8 adim 5: dusuk oncelikli servis verisi AXI SRAM'de (".axi_bss", acilista
 * sifirlanir, onbellekli); DTCM kontrol ve planlama verisine ayrildi. */
static StackType_t   modbus_yigini[YIGIN_MODBUS] @ ".axi_bss";
static StaticTask_t  modbus_tcb;
static TaskHandle_t  modbus_gorevi_h;
static volatile uint32_t ag_hazir_bayragi;

static SocketSet_t   kume;
static Socket_t      dinleyici;
static istemci_t     istemciler[MODBUS_ISTEMCI_AZAMI];
static uint8_t       cevap[MB_ADU_AZAMI] @ ".axi_bss";

static kova_t            kova;
static regmap_goruntu_t  goruntu @ ".axi_bss";
static regmap_ayarlar_t  ayarlar;
static uint16_t          sistem_durumu = HNG_SISTEM_INIT;

static uint8_t           estop_bekliyor;    /* coil yazildi, Safety henuz kurmadi */
static safety_ozet_t     guv;
static acilis_bilgisi_t  acilis;
static uint8_t           son_sys_komut;
static uint8_t           son_sys_sonuc;
static uint8_t           son_sys_safety;    /* son komutun sonucu Safety'den */
static uint16_t          sys_komut_sayaci;
static posta_kutusu_t    posta;             /* F7 guvenli posta kutusu */

/* GUI ELF'teki bu sembolu okuyup input 20-21 ile karsilastirir. */
__root const uint32_t hng_build_hash = HNG_BUILD_HASH;
/* NetTx okur; yalnizca ModbusSrv yazar (8/16 bit: tek komutta okunur). */
static volatile uint8_t  tlm_acik;
static volatile uint16_t tlm_periyot_ms;

/* F4 kopyalari (is tablosu ~3 KB): yiginda degil. Kopya alinamazsa onceki
 * deger kalir (kopyalama fonksiyonlari yalnizca basarida yazar). */
static is_tablosu_t      is_kopya @ ".axi_bss";
static urun_t            urun_kopya[ENV_URUN_AZAMI] @ ".axi_bss";
static env_ozet_t        env_kopya;
static dsp_ozet_t        dsp_kopya;
static uint32_t          komut_dusen;

/* ------------------------------------------------------------------------- */
/* Register goruntusu                                                         */
/* ------------------------------------------------------------------------- */

static uint32_t rastgele32(void)
{
    uint32_t sayi = 0U;
    uint32_t deneme;
    BaseType_t tamam = pdFALSE;

    for (deneme = 0U; (tamam == pdFALSE) && (deneme < RNG_DENEME_AZAMI); deneme++)
    {
        tamam = xApplicationGetRandomNumber(&sayi);
    }
    configASSERT(tamam != pdFALSE);
    return sayi;
}

/* F4 bloklari: her tablo kendi kilidiyle kopyalanir (en fazla bir kilit
 * tutulur), sonra register dizilerine kodlanir. */
static void f4_guncelle(void)
{
    regmap_f4_ek_t ek;
    uint32_t i;

    (void)dispatcher_ozet(&dsp_kopya);
    (void)is_tablosu_kopyala(&is_kopya);
    (void)env_kopyala(urun_kopya, &env_kopya);

    ek.rampa_bos = kaynak_bos(KAYNAK_RAMPA);
    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        ek.sarj_bos[i] = kaynak_bos((kaynak_id_t)((uint32_t)KAYNAK_SARJ_A + i));
    }
    ek.kilit_zaman_asimi = g_kilit.zaman_asimi;
    ek.kilit_sira_ihlali = g_kilit.sira_ihlali;
    ek.kaynak_red = g_kilit.kaynak_red;
    ek.fencing_red = g_is.fencing_red;
    ek.rez_engellenen = g_rez.engellenen;
    ek.komut_dusen = komut_dusen;
    ek.askiya = g_is.askiya;
    ek.robot_ariza_izinli = ayarlar.robot_ariza_izinli;
    ek.kendi_toparlama = 0U;
    ek.servis_ustlenme = 0U;
    ek.servis_onarim = 0U;
    ek.en_uzun_servis_ms = 0U;
    for (i = 0U; i < HNG_AZAMI_ROBOT; i++)
    {
        /* RobotTask'lar yazar; 32 bit okuma tek seferde (gosterim). */
        robot_sayac_t const *const c = &g_robot_sayac[i];

        ek.kendi_toparlama += c->toparlama;
        ek.servis_ustlenme += c->servis_ustlenme;
        ek.servis_onarim += c->servis_onarim;
        if (c->en_uzun_servis_ms > ek.en_uzun_servis_ms)
        {
            ek.en_uzun_servis_ms = c->en_uzun_servis_ms;
        }
    }

    regmap_f4_kodla(&goruntu, &dsp_kopya, &is_kopya, urun_kopya, &env_kopya, &ek,
                    (uint32_t)pdTICKS_TO_MS(xTaskGetTickCount()));
}

/* Her istekten once: degisen alanlar tazelenir. Robot kayitlari filo.c'de
 * kritik bolumde kopyalanir. f4: siparis bloklari da tazelensin. */
static uint16_t doymali_16(uint32_t d)
{
    return (d > 0xFFFFU) ? 0xFFFFU : (uint16_t)d;
}

/* F5 guvenlik blogu (440-471). */
static void guvenlik_kodla(void)
{
    uint16_t *const g = goruntu.guvenlik;
    uint32_t k;

    g[REG_GV_SON_KOMUT] = son_sys_komut;
    g[REG_GV_SON_SONUC] = (son_sys_safety != 0U) ? guv.son_sonuc : son_sys_sonuc;
    g[REG_GV_KOMUT_SAYACI] = sys_komut_sayaci;
    g[REG_GV_CAPS_RED] = doymali_16(guv.caps_red);
    g[REG_GV_ESTOP_KAYNAK] = guv.estop_kaynak;
    g[REG_GV_ESTOP_SAYISI] = doymali_16(guv.estop_sayisi);
    g[REG_GV_ARDISIK] = doymali_16(acilis.ardisik);
    g[REG_GV_GUVENLI_MOD] = acilis.guvenli_mod;
    g[REG_GV_KORUNAN_KAYIT] = doymali_16(logger_korunan());
    g[REG_GV_LOG_SEQ] = g_logger.seq;
    g[REG_GV_LOG_KAYIT] = (uint16_t)(g_logger.yazilan >> 16U);
    g[REG_GV_LOG_KAYIT + 1U] = (uint16_t)(g_logger.yazilan & 0xFFFFU);
    g[REG_GV_LOG_DROPS] = (uint16_t)(g_logger.kayip >> 16U);
    g[REG_GV_LOG_DROPS + 1U] = (uint16_t)(g_logger.kayip & 0xFFFFU);
    g[REG_GV_LOG_CERCEVE] = (uint16_t)(g_logger.cerceve & 0xFFFFU);
    g[REG_GV_ENJEKSIYON] = ayarlar.enjeksiyon_izinli;
    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        g[REG_GV_CAPS_OVERRIDE + k] = guv.caps_override[k];
    }
}

static void goruntu_guncelle(uint32_t f4)
{
    uint8_t k;

    safety_ozet(&guv);
    if (guv.estop != 0U)
    {
        estop_bekliyor = 0U;            /* Safety kurdu */
    }
    ayarlar.estop_istendi = ((guv.estop != 0U) || (estop_bekliyor != 0U)) ? 1U : 0U;

    if (acilis.guvenli_mod != 0U)
    {
        sistem_durumu = HNG_SISTEM_SAFE;
    }
    else if (sistem_durumu != HNG_SISTEM_INIT)
    {
        sistem_durumu = (ayarlar.estop_istendi != 0U) ? HNG_SISTEM_ESTOP : HNG_SISTEM_RUN;
    }
    else
    {
        /* ag bekleniyor */
    }

    goruntu.sistem_durumu = sistem_durumu;
    for (k = 0U; k < HNG_DEPO_SAYISI; k++)
    {
        goruntu.depo_modu[k] = guv.depo_modu[k];    /* uint8_t -> register */
    }
    goruntu.cpu_yuku_binde = g_monitor.cpu_binde;
    goruntu.log_kaybi = doymali_16(g_logger.kayip);
    goruntu.calisma_s = (uint32_t)(xTaskGetTickCount() / (TickType_t)configTICK_RATE_HZ);
    goruntu.polis_kaybi = (uint16_t)(kova.dusurulen & 0xFFFFU);
    goruntu.min_bos_tampon = (uint16_t)uxGetMinimumFreeNetworkBuffers();
    goruntu.robot_sayisi = filo_kopyala(goruntu.robotlar);

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        /* eff_caps = caps & caps_override & mode_mask[depo modu] (F5) */
        goruntu.etkin_yetenek[k] = etkin_yetenek_hesapla(&goruntu.robotlar[k], guv.depo_modu);
        goruntu.hb_yasi_ms[k] = filo_hb_yasi(k);
    }
    guvenlik_kodla();
    posta_kodla(&posta, g_net_tx.telemetri_sayac, (uint16_t)kripto_arka_uc(), goruntu.guvenli_yanit,
                goruntu.guvenli_sayac);

    if (f4 != 0U)
    {
        f4_guncelle();
    }
    {
        static wcet_ozet_t zt;      /* F8: 1700-1819 */

        wcet_ozet_al(&zt);
        regmap_zamanlama_kodla(goruntu.zamanlama, &zt);
    }

    g_modbus.sistem_durumu = sistem_durumu;
    /* Soketler ve TCP akis tamponlari heap'ten: kart testinde Live Watch ile izlenir. */
    g_modbus.en_az_bos_heap = (uint32_t)xPortGetMinimumEverFreeHeapSize();
}

/* E-STOP coil'i 1 yazildi: SafetyQueue'ya bir kez konur; kuyruk doluysa
 * sonraki turda tekrar denenir. Hareketi Safety keser (oncelik 13: kuyruga
 * konunca hemen calisir). */
static void estop_istegi(void)
{
    if ((ayarlar.estop_istendi != 0U) && (guv.estop == 0U) && (estop_bekliyor == 0U))
    {
        safety_msg_t const m = { SAFETY_ESTOP, ESTOP_SRC_MODBUS, 0U };

        if (safety_gonder(&m) != 0U)
        {
            estop_bekliyor = 1U;
        }
    }
}

/* Sistem komutu (HR 20-22); regmap degerleri denetledi. */
static void sys_komut_isle(void)
{
    safety_msg_t m = { 0U, 0U, 0U };
    uint8_t const komut = ayarlar.sys_komut;

    son_sys_komut = komut;
    son_sys_safety = 0U;
    son_sys_sonuc = SYS_SONUC_TAMAM;
    switch (komut)
    {
    case SYS_KOMUT_KARA_KUTU:
        logger_dokum_iste();
        break;
    case SYS_KOMUT_ESTOP_KALDIR:
        m.tur = SAFETY_ESTOP_KALDIR;        /* TODO(F7): guvenli posta kutusu */
        break;
    case SYS_KOMUT_MOD:
        m.tur = SAFETY_MOD;
        m.a = (uint8_t)ayarlar.sys_arg1;
        m.b = ayarlar.sys_arg2;
        break;
    case SYS_KOMUT_CAPS:
        m.tur = SAFETY_CAPS;
        m.a = (uint8_t)ayarlar.sys_arg1;
        m.b = ayarlar.sys_arg2;
        break;
    case SYS_KOMUT_ENJEKSIYON:
        enjeksiyon_kur((uint8_t)ayarlar.sys_arg1);
        break;
    case SYS_KOMUT_ZAMANLAMA_SIFIRLA:
        wcet_sifirla();             /* F8: WCS kosusundan once */
        DSP_PROFIL_SIFIRLA();
        break;
    case SYS_KOMUT_ROBOT_ARIZA:
        /* F6: robot bir sonraki 50 ms adiminda uygular (robot_gorevi.c) */
        if (robot_ariza_iste((uint8_t)ayarlar.sys_arg1, (uint8_t)ayarlar.sys_arg2) == 0U)
        {
            son_sys_sonuc = SYS_SONUC_RED;
        }
        break;
    default:
        son_sys_sonuc = SYS_SONUC_YOK;
        break;
    }
    if (m.tur != 0U)
    {
        if (safety_gonder(&m) != 0U)
        {
            son_sys_safety = 1U;
        }
        else
        {
            son_sys_sonuc = SYS_SONUC_DOLU;
        }
    }
    sys_komut_sayaci++;
    ayarlar.sys_komut = SYS_KOMUT_YOK;
}

/* F7: posta kutusunun reddettigi istek log'a (arg: sayac u32, BE). */
static void guvenlik_olayi(void)
{
    if (posta.olay != 0U)
    {
        uint8_t a[4];

        log_arg32(a, 0U, posta.olay_sayac);
        log_olay(LOG_SRC_MODBUS, HNG_LOG_WARN, posta.olay, a, 4U);
        posta.olay = 0U;
    }
}

/* Islenen istegin ayar degisikliklerini uygular. */
static void ayarlari_uygula(void)
{
    if (ayarlar.rng_tohumu != filo_tohumu())
    {
        if (filo_yeniden_uret(ayarlar.rng_tohumu) != 0U)
        {
            g_modbus.filo_uretimi++;
        }
        else
        {
            g_modbus.filo_uretim_hatasi++;  /* gorevler durmadi: eski filo surer */
        }
        ayarlar.rng_tohumu = filo_tohumu();
    }
    tlm_acik = ayarlar.telemetri_acik;
    tlm_periyot_ms = ayarlar.telem_periyot_ms;
    dispatcher_otomatik_stok(ayarlar.otomatik_stok);
    if (ayarlar.komut != 0U)
    {
        if (dispatcher_komut_gonder(ayarlar.komut, ayarlar.siparis_sku, ayarlar.siparis_km) != 0U)
        {
            g_modbus.komut++;
        }
        else
        {
            komut_dusen++;              /* CmdQueue dolu */
        }
        ayarlar.komut = 0U;
    }
    logger_ayar((uint8_t)ayarlar.log_seviyesi, ayarlar.log_akisi_acik);
    if (ayarlar.sys_komut != SYS_KOMUT_YOK)
    {
        sys_komut_isle();
    }
    estop_istegi();
}

/* ------------------------------------------------------------------------- */
/* Soketler                                                                   */
/* ------------------------------------------------------------------------- */

static void dinleyici_ac(void)
{
    struct freertos_sockaddr yerel;
    TickType_t const bekleme_yok = 0U;
    BaseType_t sonuc;

    kume = FreeRTOS_CreateSocketSet();
    configASSERT(kume != NULL);

    dinleyici = FreeRTOS_socket(FREERTOS_AF_INET, FREERTOS_SOCK_STREAM, FREERTOS_IPPROTO_TCP);
    configASSERT(dinleyici != FREERTOS_INVALID_SOCKET);

    /* accept() ve istemcilerin recv()'i beklemesin: hepsi select ile uyanir.
     * Istemci soketleri bu ayari dinleyiciden devralir. */
    (void)FreeRTOS_setsockopt(dinleyici, 0, FREERTOS_SO_RCVTIMEO, &bekleme_yok, sizeof(bekleme_yok));

    (void)memset(&yerel, 0, sizeof(yerel));
    yerel.sin_len = (uint8_t)sizeof(yerel);
    yerel.sin_family = FREERTOS_AF_INET;
    yerel.sin_port = FreeRTOS_htons(MB_TCP_PORT);
    yerel.sin_address.ulIP_IPv4 = FREERTOS_INADDR_ANY;
    sonuc = FreeRTOS_bind(dinleyici, &yerel, (socklen_t)sizeof(yerel));
    configASSERT(sonuc == 0);

    sonuc = FreeRTOS_listen(dinleyici, (BaseType_t)MODBUS_ISTEMCI_AZAMI);
    configASSERT(sonuc == 0);

    FreeRTOS_FD_SET(dinleyici, kume, eSELECT_READ);
}

/* Bekleyen baglantiyi alir. 1: yeni istemci alindi, 0: bekleyen yok. */
static uint32_t baglanti_kabul_et(void)
{
    struct freertos_sockaddr uzak;
    socklen_t uzak_boyu = (socklen_t)sizeof(uzak);
    Socket_t yeni = FreeRTOS_accept(dinleyici, &uzak, &uzak_boyu);
    uint32_t alindi = 0U;

    if ((yeni != NULL) && (yeni != FREERTOS_INVALID_SOCKET))
    {
        alindi = 1U;
        uint32_t i;
        istemci_t *bos = NULL;

        for (i = 0U; i < MODBUS_ISTEMCI_AZAMI; i++)
        {
            if ((bos == NULL) && (istemciler[i].soket == FREERTOS_INVALID_SOCKET))
            {
                bos = &istemciler[i];
            }
        }

        if (bos != NULL)
        {
            bos->soket = yeni;
            bos->dolu = 0U;
            bos->kapaniyor = 0U;
            g_modbus.baglanti++;
            g_modbus.aktif_istemci++;
            /* Plus-TCP istemciyi kumeye READ | EXCEPT ile zaten ekledi. */
            FreeRTOS_FD_SET(yeni, kume, (EventBits_t)(eSELECT_READ | eSELECT_EXCEPT));
        }
        else
        {
            /* Backlog 2 oldugu icin olmamali; yine de bos slot yoksa kapat. */
            (void)FreeRTOS_closesocket(yeni);
        }
    }
    return alindi;
}

static void kapatmaya_basla(istemci_t *c)
{
    /* ESTABLISHED degilse (karsi taraf zaten kapattiysa) hata doner; onemsiz. */
    (void)FreeRTOS_shutdown(c->soket, FREERTOS_SHUT_RDWR);
    c->kapaniyor = 1U;
    c->kapanis_basi = xTaskGetTickCount();
    c->dolu = 0U;
}

static void kapat(istemci_t *c)
{
    FreeRTOS_FD_CLR(c->soket, kume, eSELECT_ALL);
    (void)FreeRTOS_closesocket(c->soket);
    c->soket = FREERTOS_INVALID_SOCKET;
    c->kapaniyor = 0U;
    c->dolu = 0U;
    if (g_modbus.aktif_istemci > 0U)
    {
        g_modbus.aktif_istemci--;
    }
}

/* Tampondaki tam ADU'lari isler. 0: baglanti saglam, 1: kapatilmali. */
static uint32_t adulari_isle(istemci_t *c)
{
    modbus_baglam_t const baglam = { &goruntu, &ayarlar, &posta };
    uint32_t kapat_gerek = 0U;
    uint32_t tur;

    for (tur = 0U; (tur < ADU_TUR_AZAMI) && (kapat_gerek == 0U); tur++)
    {
        size_t adu_boyu = 0U;
        mb_adu_t const durum = modbus_adu_bul(c->tampon, c->dolu, &adu_boyu);

        if (durum == MB_ADU_EKSIK)
        {
            break;
        }
        else if (durum == MB_ADU_GECERSIZ)
        {
            g_modbus.gecersiz_cerceve++;
            kapat_gerek = 1U;
        }
        else
        {
            int const izin = kova_izin(&kova, (uint32_t)xTaskGetTickCount());
            size_t cevap_boyu;

            goruntu_guncelle(1U);
            ayarlar.rng_tohumu = filo_tohumu();     /* RNG_SEED okumasi */
            cevap_boyu = modbus_isle(c->tampon, adu_boyu, cevap, &baglam, (izin != 0) ? 0 : 1);
            guvenlik_olayi();
            ayarlari_uygula();
            goruntu_guncelle(0U);   /* E-STOP coil'i yazildiysa durum hemen gorunsun */

            g_modbus.istek++;
            if (izin == 0)
            {
                g_modbus.polis_dusurulen++;
            }
            if ((cevap_boyu > MB_MBAP_BOYU) && ((cevap[MB_MBAP_BOYU] & 0x80U) != 0U))
            {
                g_modbus.istisna++;
            }

            if (cevap_boyu > 0U)
            {
                BaseType_t const gonderilen = FreeRTOS_send(c->soket, cevap, cevap_boyu, 0);

                if (gonderilen != (BaseType_t)cevap_boyu)
                {
                    g_modbus.gonderme_hatasi++;
                    kapat_gerek = 1U;
                }
            }

            /* Islenen ADU'yu tampondan cikar. */
            c->dolu -= adu_boyu;
            (void)memmove(c->tampon, &c->tampon[adu_boyu], c->dolu);
        }
    }

    return kapat_gerek;
}

static void istemciye_hizmet(istemci_t *c)
{
    if (c->kapaniyor != 0U)
    {
        uint8_t cop[16];
        BaseType_t const r = FreeRTOS_recv(c->soket, cop, sizeof(cop), FREERTOS_MSG_DONTWAIT);

        if ((r < 0) || ((xTaskGetTickCount() - c->kapanis_basi) >= pdMS_TO_TICKS(KAPANIS_SINIRI_MS)))
        {
            kapat(c);
        }
    }
    else
    {
        uint32_t kapat_gerek = 0U;
        uint32_t tur;

        for (tur = 0U; (tur < OKUMA_TUR_AZAMI) && (kapat_gerek == 0U); tur++)
        {
            BaseType_t const alinan = FreeRTOS_recv(c->soket, &c->tampon[c->dolu],
                                                    sizeof(c->tampon) - c->dolu,
                                                    FREERTOS_MSG_DONTWAIT);
            if (alinan < 0)
            {
                kapat_gerek = 1U;       /* karsi taraf kapatti veya hata */
            }
            else if (alinan == 0)
            {
                break;                  /* okunacak veri kalmadi */
            }
            else
            {
                c->dolu += (size_t)alinan;
                kapat_gerek = adulari_isle(c);
            }
        }

        if (kapat_gerek != 0U)
        {
            kapatmaya_basla(c);
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Gorev                                                                      */
/* ------------------------------------------------------------------------- */

static void modbus_gorevi(void *parametre)
{
    (void)parametre;

    while (ag_hazir_bayragi == 0U)
    {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(AG_BEKLEME_MS));
    }

    dinleyici_ac();
    kova_baslat(&kova, MODBUS_ORAN_HZ, MODBUS_PATLAMA, (uint32_t)xTaskGetTickCount());
    sistem_durumu = HNG_SISTEM_RUN;
    goruntu_guncelle(1U);

    for (;;)
    {
        TickType_t bekleme = pdMS_TO_TICKS(SECIM_BEKLEME_MS);
        uint32_t i;

        for (i = 0U; i < MODBUS_ISTEMCI_AZAMI; i++)
        {
            if ((istemciler[i].soket != FREERTOS_INVALID_SOCKET) && (istemciler[i].kapaniyor != 0U))
            {
                bekleme = pdMS_TO_TICKS(KAPANIS_BEKLEME_MS);
            }
        }

        WCET_IS_BITIR(WCET_MODBUS);
        (void)FreeRTOS_select(kume, bekleme);
        WCET_IS_BASLA(WCET_MODBUS);
        wdg_checkin(WDG_MODBUS);
        goruntu_guncelle(0U);
        estop_istegi();

        /* accept() beklemez (RCVTIMEO 0): her uyanista bekleyenler alinir.
         * Iki baglanti ayni anda gelirse dinleyicinin READ olayi tek kez
         * gorunebilir; bu yuzden olay bitine bakmadan bosalana kadar denenir. */
        for (i = 0U; i < MODBUS_ISTEMCI_AZAMI; i++)
        {
            if (baglanti_kabul_et() == 0U)
            {
                break;
            }
        }

        for (i = 0U; i < MODBUS_ISTEMCI_AZAMI; i++)
        {
            if (istemciler[i].soket != FREERTOS_INVALID_SOCKET)
            {
                istemciye_hizmet(&istemciler[i]);
            }
        }
    }
}

void modbus_srv_init(const acilis_bilgisi_t *a)
{
    uint32_t const ust = rastgele32();
    uint32_t const alt = rastgele32();
    uint32_t i;

    for (i = 0U; i < MODBUS_ISTEMCI_AZAMI; i++)
    {
        istemciler[i].soket = FREERTOS_INVALID_SOCKET;
    }

    regmap_ayarlar_varsayilan(&ayarlar);
    ayarlar.rng_tohumu = filo_tohumu();     /* filo_baslat'tan sonra */
    tlm_acik = ayarlar.telemetri_acik;
    tlm_periyot_ms = ayarlar.telem_periyot_ms;
    (void)memset(&goruntu, 0, sizeof(goruntu));
    acilis = *a;
    goruntu.son_reset = a->reset_nedeni;
    goruntu.son_acilis_fault = a->fault_vardi;
    goruntu.surum_ozeti = HNG_BUILD_HASH;
    fault_regmap_kodla(fault_son_kayit(), goruntu.fault);
#if defined(HNG_FAULT_INJECT) && (HNG_FAULT_INJECT != 0)
    /* SAFE modda Dispatcher ve robotlar baslatilmaz: enjeksiyon hedefi
     * hic calismaz, komut sessizce kabul edilip unutulurdu. Reddedilir
     * (exception 03, guvenlik blogunda ENJEKSIYON = 0). */
    ayarlar.enjeksiyon_izinli = (a->guvenli_mod == 0U) ? 1U : 0U;
    ayarlar.robot_ariza_izinli = ayarlar.enjeksiyon_izinli;    /* F6 */
    ayarlar.filo_uretimi_izinli = 1U;                           /* F7: debug derlemesi */
#endif
    logger_ayar((uint8_t)ayarlar.log_seviyesi, ayarlar.log_akisi_acik);
    /* SESSION_ID: her acilista yeni; nonce'un ilk 7 bayti ve HKDF tuzu.
     * Oturum anahtari PSK'den turetilir; basarisizsa SECURE_SESSION_READY
     * 0 kalir ve posta kutusu her istegi reddeder. */
    {
        static const uint8_t psk[OTURUM_PSK_BOYU] = HNG_PSK;
        uint8_t id[OTURUM_ID_BOYU];
        uint32_t i;

        for (i = 0U; i < 4U; i++)
        {
            id[i] = (uint8_t)(ust >> (24U - (8U * i)));
            id[4U + i] = (uint8_t)(alt >> (24U - (8U * i)));
        }
        oturum_id_reg(id, goruntu.oturum);
        /* Ilk cagri CRYP oz testini ve iki arka ucun olcumunu de yapar
         * (kripto.h); oturum anahtari ondan sonra yazilir. */
        if (kripto_baslat() == KRIPTO_TAMAM)
        {
            (void)posta_baslat(&posta, id, psk);
        }
        kripto_olcum_kodla(goruntu.kripto_olcum);
        goruntu.guvenli_oturum_hazir = posta.oturum.hazir;
    }

    modbus_gorevi_h = xTaskCreateStatic(modbus_gorevi, "ModbusSrv", YIGIN_MODBUS, NULL,
                                        ONCELIK_MODBUS, modbus_yigini, &modbus_tcb);
    configASSERT(modbus_gorevi_h != NULL);
    wcet_kaydet(modbus_gorevi_h, WCET_MODBUS);
}

const oturum_t *modbus_srv_oturum(void)
{
    return &posta.oturum;
}

void modbus_srv_telemetri_ayari(uint8_t *acik, uint16_t *periyot_ms)
{
    if ((acik != NULL) && (periyot_ms != NULL))
    {
        *acik = tlm_acik;
        *periyot_ms = tlm_periyot_ms;
    }
}

void modbus_srv_ag_hazir(void)
{
    ag_hazir_bayragi = 1U;
    if (modbus_gorevi_h != NULL)
    {
        (void)xTaskNotifyGive(modbus_gorevi_h);
    }
}
