/*
 * rezervasyon.h - hucre rezervasyonu (carpisma onleme)
 *
 * Kaynak: tasarim dokumani "Hareket modeli": robot bir hucreye girmeden once
 * o hucreyi rezerve eder; rezervasyon basarisizsa bekler, 2 s sonra yeniden
 * planlar. Tablo ReservationMutex (kilit 2) ile korunur.
 *
 * Iki katman vardir: yer (0) ve hava (1). Drone ucarken hava katmaninda
 * rezervasyon yapar (raflarin ustunden gecer, yer robotlariyla carpismaz);
 * kalkis ve inis sirasinda iki katmanda da kendi hucresini tutar.
 *
 * Kural: her robot bulundugu hucreyi her zaman tutar. Yolda, onundeki duz
 * parcanin hucrelerini tek seferde (tek kilitte) sirayla rezerve eder;
 * alinabilen kadar ilerler, gectigi hucreleri birakir.
 *
 * Ayrica robot basina "kimi bekliyorum" ve "hedefim" kayitlari tutulur;
 * karsilikli bekleme (kilitlenme) cozumunde kullanilir (davranis.c).
 *
 * F6: arizali robot "hareketsiz" isaretlenir; hucreleri planlamada kalici
 * engeldir (onun cekilmesi beklenmez, cevresinden dolasilir).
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
    uint32_t engellenen;    /* baskasinin hucresine takilan deneme  */
    uint32_t kilit_hatasi;  /* ReservationMutex zaman asimi         */
} rez_sayac_t;

extern rez_sayac_t g_rez;

/* Butun tablo bos. Zamanlayicidan once ya da filo yeniden uretilirken. */
void rez_sifirla(void);

/* Tek hucre: bossa ya da zaten robotunsa alinir. 1: robotun. */
uint32_t rez_al(uint8_t robot, uint8_t katman, dugum_t d);

/* yol[bas+1 .. son] hucrelerini sirayla rezerve eder, ilk alinamayanda
 * durur. Dondurur: alinan (zaten robotun olan dahil) ardisik hucre sayisi.
 * Hic alinamadiysa *engelleyen ilk hucrenin sahibidir ve robotun "bekledigi"
 * kaydi ona yazilir; en az bir hucre alindiysa bekleme kaydi silinir. */
uint16_t rez_yol_al(uint8_t robot, uint8_t katman, const dugum_t *yol, uint16_t bas,
                    uint16_t son, uint8_t *engelleyen);

/* Hucre robotunsa birakir. */
void rez_birak(uint8_t robot, uint8_t katman, dugum_t d);

/* Robotun katmandaki butun hucrelerini birakir; haric (HRT_YOK: hicbiri)
 * tutulmaya devam eder. */
void rez_robotu_birak(uint8_t robot, uint8_t katman, dugum_t haric);

/* Ayni, iki haric hucreyle (F6: arizali robot bulundugu ve onundeki
 * hucreyi tutar). */
void rez_robotu_birak_iki(uint8_t robot, uint8_t katman, dugum_t haric1, dugum_t haric2);

/* Sahip (REZ_BOS: bos). Kilitsiz okuma: yalnizca gosterim ve test icin. */
uint8_t rez_sahibi(uint8_t katman, dugum_t d);

/* Baska robotlarin hucreleri: engel[d] = 1, digerleri 0 (yeniden planlama). */
void rez_engeller(uint8_t robot, uint8_t katman, uint8_t engel[HRT_DUGUM_SAYISI]);

/* Robotun katmanda tuttugu hucre sayisi (test). */
uint32_t rez_robot_hucre_sayisi(uint8_t robot, uint8_t katman);

/* Kilitlenme cozumu icin robot basina kayitlar (robot yalnizca kendi
 * kaydini yazar). */
void    rez_hedef_yaz(uint8_t robot, dugum_t hedef);
dugum_t rez_hedef(uint8_t robot);
void    rez_konum_yaz(uint8_t robot, dugum_t konum);
dugum_t rez_konum(uint8_t robot);
uint8_t rez_bekledigi(uint8_t robot);
void    rez_bekleme_sil(uint8_t robot);

/* F6: robot arizali (hareket etmez) mi; robot yalnizca kendi kaydini yazar. */
void    rez_hareketsiz_yaz(uint8_t robot, uint8_t evet);
uint8_t rez_hareketsiz(uint8_t robot);

/* F6: hareketsiz baska robotlarin hucreleri: engel[d] = 1, digerleri 0. */
void rez_hareketsiz_engeller(uint8_t robot, uint8_t katman, uint8_t engel[HRT_DUGUM_SAYISI]);

#endif /* REZERVASYON_H */
