/*
 * kinematik.h - x-y-z kinematik: duz parca uzerinde trapez hiz profili
 *
 * Kaynak: tasarim dokumani "Hareket modeli": trapez hiz profili, a_max
 * 1000 mm/s^2. Dokuman 50 ms'lik adim der; adim 2 ms'dir (500 Hz, kullanici
 * karari 15.12.2026): robot konumu ve hizi 2 ms'de bir guncellenir, 2 m/s'de
 * adim basina 4 mm ilerler (50 ms'de 10 cm sicriyordu).
 *
 * Robot bir seferde duz bir parca (segment) boyunca ilerler: yatay (z sabit),
 * dikey (x, y sabit) ya da drone icin yatay duz ucus. Profil parcanin boyu
 * uzerinde tek eksenlidir: a_max ile hizlan, v_max'ta git, hedefte tam
 * duracak sekilde a_max ile yavasla. Parca sonunda hiz 0'dir. Parca
 * giderken ayni dogrultuda uzatilabilir (kin_parca_uzat): robot onundeki
 * hucreyi fren yolu bitmeden ayirirsa hiz kesmeden surer, ayiramazsa
 * ayrilmis son hucrenin merkezinde durur.
 *
 * Tamsayi aritmetigi (float yok, deterministik):
 *  - parca uzerindeki yol mikrometre (um) tutulur; adimda 1 mm'den kucuk
 *    ilerlemeler kaybolmaz (mm/s x ms = um),
 *  - hiz mm/s, ivme mm/s^2.
 * Ayrik frenleme egrisi: hiz adim basina dv = a_max * dt kadar degisir.
 * n*dv hizdan dv'lik adimlarla durmak icin gereken yol dv*dt*n(n+1)/2'dir;
 * robot kalan yola sigan en buyuk n*dv'yi asmaz. Boylece hedefi asmaz,
 * a_max'i hicbir adimda (son adim dahil) asmaz. Hizlar dv'nin katidir
 * (dv = a_max x 2 ms = 2 mm/s; butun tiplerin v_max'i 2 mm/s'nin kati).
 */
#ifndef KINEMATIK_H
#define KINEMATIK_H

#include <stdint.h>
#include "robot.h"

#define KIN_ADIM_MS         2U      /* robot gorevi periyodu (500 Hz) */
#define KIN_A_MAX           1000U   /* mm/s^2, butun robotlar */

typedef struct
{
    pos_t    bas;           /* parcanin baslangici (mm)                */
    pos_t    son;           /* parcanin sonu (mm)                      */
    uint32_t boy_mm;        /* |son - bas|                             */
    uint32_t yol_um;        /* katedilen yol, 0 .. boy_mm * 1000       */
    uint32_t hiz;           /* parca boyunca hiz, mm/s (>= 0)          */
} kin_parca_t;

/* Yeni parca; hiz 0'dan baslar. */
void kin_parca_baslat(kin_parca_t *p, pos_t bas, pos_t son);

/* Parcayi ayni dogrultuda yeni_son'a uzatir: katedilen yol ve hiz korunur,
 * robot durmadan surer. yeni_son parcanin dogrultusunda ve sonunun otesinde
 * degilse (donus, geri, z degisimi) parca degismez. 1: uzatildi. */
uint32_t kin_parca_uzat(kin_parca_t *p, pos_t yeni_son);

/* Uzatma esigi (um): kalan yol bunun altina inince kin_adim bir iki adim
 * icinde yavaslamaya baslar. Robot parcanin otesindeki hucreyi en gec
 * kalan yol bu degere inince ayirmalidir; ayiramazsa parcanin sonunda
 * tam durur (a_max'i asmadan). Hiz + 2 dv'den ayrik fren yolu. */
uint32_t kin_uzatma_esigi_um(const kin_parca_t *p, uint32_t a_max, uint32_t dt_ms);

/* Bir adim ilerletir. 1: parcanin sonuna varildi (konum tam son, hiz 0),
 * 0: devam. v_max 0 ise robot ilerlemez (0 doner). */
uint32_t kin_adim(kin_parca_t *p, uint32_t v_max, uint32_t a_max, uint32_t dt_ms);

/* Parca uzerindeki anlik konum (mm, sifira dogru yuvarlanmis). */
pos_t kin_konum(const kin_parca_t *p);

/* Anlik hiz vektoru (mm/s). */
void kin_hiz_vektoru(const kin_parca_t *p, int16_t *vx, int16_t *vy, int16_t *vz);

/* Frenle (F5: mod MOVE'u kaldirdi): hiz adim basina a_max ile azalir,
 * robot parca uzerinde ilerleyerek durur; parca yarim kalabilir ve sonra
 * kin_adim ile 0 hizdan surdurulur. kin_adim'in frenleme egrisi sayesinde
 * parcanin sonu asilmaz. 1: parcanin sonuna varildi (hiz 0). */
uint32_t kin_frenle(kin_parca_t *p, uint32_t a_max, uint32_t dt_ms);

/* E-STOP "sanal motor surucusu": hiz aninda 0, konum oldugu yerde kalir. */
void kin_durdur(kin_parca_t *p);

/* floor(sqrt(n)); sabit 32 turlu, dallanmasi sinirli. */
uint32_t kin_karekok(uint64_t n);

#endif /* KINEMATIK_H */
