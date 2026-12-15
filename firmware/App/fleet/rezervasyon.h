/*
 * rezervasyon.h - hucre rezervasyonu (durulan yerler)
 *
 * Robotlar birbirinin uzerinden gecer (README "Hareket modeli"): yolda hucre
 * ayrilmaz, kimse kimseyi beklemez. Tablo yalnizca robotun durdugu ya da
 * gidip duracagi yerleri tutar: bulundugu hucre (baslangic), park yeri,
 * sarj istasyonu. Boylece iki bos robot ayni park yerini secmez. Tablo
 * ReservationMutex (kilit 2) ile korunur; robot gorevleri gidecegi yeri
 * ayirirken ve gectigi hucreyi birakirken kilidi alir.
 *
 * Iki katman vardir: yer (0) ve hava (1). Drone ucarken hava katmanindadir;
 * kalkis ve inis sirasinda iki katmanda da kendi hucresini tutar.
 *
 * Ayrica robot basina "hedefim" ve "konumum" kayitlari tutulur (Dispatcher
 * devirde konumu okur).
 */
#ifndef REZERVASYON_H
#define REZERVASYON_H

#include <stdint.h>
#include "harita.h"

#define REZ_KATMAN_YER      0U
#define REZ_KATMAN_HAVA     1U
#define REZ_KATMAN_SAYISI   2U
#define REZ_BOS             0U      /* sahip yok; robot kimlikleri 0x10.. */

typedef struct
{
    uint32_t alinan;        /* rezerve edilen hucre                 */
    uint32_t engellenen;    /* baskasinin ayirdigi yeri alamayan    */
    uint32_t kilit_hatasi;  /* ReservationMutex zaman asimi         */
} rez_sayac_t;

extern rez_sayac_t g_rez;

/* Butun tablo bos. Zamanlayicidan once ya da filo yeniden uretilirken. */
void rez_sifirla(void);

/* Tek hucre: bossa ya da zaten robotunsa alinir. 1: robotun. */
uint32_t rez_al(uint8_t robot, uint8_t katman, dugum_t d);

/* Hucre robotunsa birakir. */
void rez_birak(uint8_t robot, uint8_t katman, dugum_t d);

/* Robotun katmandaki butun hucrelerini birakir; haric (HRT_YOK: hicbiri)
 * tutulmaya devam eder. */
void rez_robotu_birak(uint8_t robot, uint8_t katman, dugum_t haric);

/* Sahip (REZ_BOS: bos). Kilitsiz okuma: yalnizca gosterim ve test icin. */
uint8_t rez_sahibi(uint8_t katman, dugum_t d);

/* Robotun katmanda tuttugu hucre sayisi (test). */
uint32_t rez_robot_hucre_sayisi(uint8_t robot, uint8_t katman);

/* Robot basina kayitlar (robot yalnizca kendi kaydini yazar). */
void    rez_hedef_yaz(uint8_t robot, dugum_t hedef);
dugum_t rez_hedef(uint8_t robot);
void    rez_konum_yaz(uint8_t robot, dugum_t konum);
dugum_t rez_konum(uint8_t robot);

#endif /* REZERVASYON_H */
