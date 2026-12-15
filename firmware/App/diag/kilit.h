/*
 * kilit.h - paylasilan kaynaklar: kilit sirasi denetimli mutex'ler ve
 *           sayan semaforlar
 *
 * Kaynak: tasarim dokumani "Kilitlenme turleri ve onlemler" ve "Calisma
 * zamani kilit sirasi kontrolu":
 *  - Global kilit sirasi: JobTable (1) -> Reservation (2) -> Inventory (3)
 *    -> Crypto (4, F7: PSA cekirdegi ve CRYP birimi; yaprak kilit).
 *    Kucuk numarali kilit tutulmadan buyuk numarali alinabilir; tersi
 *    (buyuk numarali tutarken kucuk ya da esit numarali almak) yasaktir.
 *  - Kilit beklemesi en fazla 10 ms surer; zaman asimi bir hatadir, sayilir
 *    ve islem basarisiz sayilir (HNG-R-01: sonsuz bekleme yok).
 *  - Mutex tutulurken bloklayan cagri yapilmaz: kilit_bekleme_denetimi()
 *    bloklayan her kuyruk/semafor beklemesinden once cagrilir.
 *  - Mutex'ler priority inheritance'li FreeRTOS mutex'leridir (binary
 *    semafor degil).
 *
 * Sayan semaforlar (dokuman: ChargeSem[3] baslangic 2, DockSem baslangic 2):
 * her depoda 2 sarj istasyonu; rampada 2 teslim yuvasi. F4 haritasinda tek
 * rampa (C'nin alti) oldugu icin DockSem tektir. Alma bloklamaz: robot
 * gorevi 50 ms periyodunu bozmamak icin bir sonraki adimda yeniden dener.
 *
 * Uygulamalar: firmware'de App/diag/kilit.c (FreeRTOS, gorev basina tutulan
 * kilit maskesi thread-local storage'da), PC'de tests/host/kilit_host.c
 * (tek is parcacigi; sira ihlali sayilir).
 */
#ifndef KILIT_H
#define KILIT_H

#include <stdint.h>

typedef enum
{
    KILIT_IS_TABLOSU  = 1,  /* JobTableMutex    */
    KILIT_REZERVASYON = 2,  /* ReservationMutex */
    KILIT_ENVANTER    = 3,  /* InventoryMutex   */
    KILIT_KRIPTO      = 4   /* CryptoMutex (F7) */
} kilit_id_t;

#define KILIT_SAYISI            5U      /* 1..4; 0 kullanilmaz */
#define KILIT_BEKLEME_MS        10U

typedef enum
{
    KAYNAK_SARJ_A = 0,
    KAYNAK_SARJ_B = 1,
    KAYNAK_SARJ_C = 2,
    KAYNAK_RAMPA  = 3,
    KAYNAK_SAYISI = 4
} kaynak_id_t;

#define KAYNAK_SARJ_BASLANGIC   2U
#define KAYNAK_RAMPA_BASLANGIC  2U

typedef struct
{
    uint32_t alinan[KILIT_SAYISI];  /* basarili alma                     */
    uint32_t zaman_asimi;           /* 10 ms icinde alinamadi            */
    uint32_t sira_ihlali;           /* kilit sirasi bozuldu (debug)      */
    uint32_t kaynak_red;            /* semafor bos, alinamadi            */
} kilit_sayac_t;

extern kilit_sayac_t g_kilit;

/* Zamanlayicidan once (main) ya da test basinda. Zamanlayici baslamadan
 * once (tek akis) kilit_al hicbir sey yapmadan 1 doner. */
void kilit_baslat(void);

/* 1: alindi, 0: zaman asimi ya da sira ihlali (islem basarisiz sayilir). */
uint32_t kilit_al(kilit_id_t id);
void kilit_birak(kilit_id_t id);

/* F5 FAULT_INJECT (yalnizca debug): kilit sirasi denetimini ve TLS maskesini
 * atlayarak mutex'i portMAX_DELAY ile alir (bilerek deadlock denemesi).
 * Firmware'de, HNG_FAULT_INJECT derlemesinde vardir. */
void kilit_ham_al(kilit_id_t id);

/* Cagiran gorevin tuttugu kilitlerin maskesi (bit id). */
uint32_t kilit_tutulan(void);

/* Bloklayan bir beklemeden once: kilit tutuluyorsa hata (sayilir; debug
 * derlemesinde assert). */
void kilit_bekleme_denetimi(void);

/* Sayan semafor: bloklamaz. 1: alindi. */
uint32_t kaynak_al(kaynak_id_t id);
void kaynak_ver(kaynak_id_t id);

/* Anlik bos sayisi (GUI, test). */
uint32_t kaynak_bos(kaynak_id_t id);

/* Filo yeniden uretilince: butun semaforlar baslangic degerine. */
void kaynaklari_sifirla(void);

#endif /* KILIT_H */
