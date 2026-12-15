/*
 * planlayici.h - F8: yol planlayici (zaman tetiklemeli cerceve gorevi)
 *
 * Robot kontrolu (2 ms, BFS yok) ile yol planlama ayridir (blog "Arda2"
 * kurallari):
 *  - Planlayici PLAN_T_MS'de bir uyanan periyodik gorevdir (xTaskDelayUntil),
 *    is olmasa da uyanir; RTA'da siradan periyodik gorevdir.
 *  - Her cercevede robot yuvalarini (plan_is.h) kaldigi yerden dongusel
 *    tarar ve en fazla PLAN_PARTI arama yapar (b). Bir is bu sinira
 *    sigmazsa cerceve orada biter, is bir sonraki cercevede kaldigi
 *    asamadan surer. Kuyruk yok, bekleme yok (0 tick); veri tutamacla
 *    gecer (cift yol tamponu, kopya yok).
 *  - Sayaclar: sunulan, en uzun bekleme (istekten sonuca), en buyuk birikme
 *    (cerceve basinda bekleyen istek), bayat, yolsuz, gec. Sessiz kayip yok.
 *
 * En uzun bekleme (tek cekirdek, cerceve <= b arama):
 *   W <= phi + (ceil(U / b) - 1) * T,   phi <= T,
 * U: istekten once sirada olan aramalar ve istegin kendisi. En kotusu 16
 * robotun hepsi 2 aramalik GIT isi (yanasma + yol): U = 32, b = 4:
 * W <= 2 + 7 x 2 = 16 ms.
 * Derlemede denetlenir (PLAN_BEKLEME_SINIRI_MS: dokumandaki eski robot
 * periyodu).
 *
 * Secim (kartta olculen tek arama en kotu 125 us, soguk cache): b = 4,
 * T = 2 ms; cerceve isi 4 x 125 = 500 us = T'nin %25'i (kural: <= %30).
 *
 * Kartta gorev robot_gorevi.c'dedir (robotlarla birlikte baslar, filo
 * duragina katilir). PC'de dunya her adimdan sonra planlayici_cerceve'yi
 * cagirir. Modul donanimdan bagimsizdir.
 */
#ifndef PLANLAYICI_H
#define PLANLAYICI_H

#include <stdint.h>
#include "plan_is.h"
#include "robot.h"
#include "wcet_cekirdek.h"

#define PLAN_T_MS               2U      /* cerceve periyodu                  */
#define PLAN_PARTI              4U      /* cerceve basina en cok arama (b)   */
#define PLAN_YUVA               HNG_AZAMI_ROBOT
#define PLAN_BEKLEME_SINIRI_MS  50U     /* en uzun bekleme (W) siniri        */

_Static_assert(PLAN_YUVA >= HNG_AZAMI_ROBOT, "her robota bir yuva");
_Static_assert((((((uint32_t)PLAN_YUVA * PLAN_IS_AZAMI_BFS) + PLAN_PARTI) - 1U) / PLAN_PARTI) *
               PLAN_T_MS <= PLAN_BEKLEME_SINIRI_MS,
               "en kotu bekleme ceil(16 x 2 / b) x T sinirin ustunde");

/* Yuva bayragi bariyeri: veri bayraktan once yazilir / bayraktan sonra okunur. */
#if defined(__ICCARM__)
#include <intrinsics.h>
#define PLAN_BARIYER()      __DMB()
#else
#define PLAN_BARIYER()      do { } while (0)    /* PC: tek is parcacigi */
#endif

/* Yuvalar bos, sayaclar sifir (kartta gorev olusmadan, PC'de dunya kurulurken). */
void planlayici_baslat(void);

/* Robot k'nin yuvasi (k = kimlik - HNG_DUGUM_ROBOT_ILK); gecersizse NULL. */
plan_yuva_t *planlayici_yuva(uint8_t k);

/* Bir cerceve: en fazla PLAN_PARTI arama. */
void planlayici_cerceve(void);

/* Robot yuvasina istek koydu. Normalde bir sey yapmaz (planlayici kendi
 * cercevesinde gorur). Senkron kipte (yalnizca PC testi) isi hemen
 * butunuyle yapar: robot sonucu ayni adimda alir, davranis eski senkron
 * kodla ayni olur. */
void planlayici_istek_bildir(uint8_t k);
void planlayici_senkron(uint8_t acik);

/* Ozet alanlari (wcet_plan_ozet_t: birikme, sunulan, bekleme, bayat,
 * yolsuz, gec, T, b). BFS alanlarina dokunmaz (wcet_cekirdek doldurur). */
void planlayici_ozet(wcet_plan_ozet_t *p);

/* Sayaclari sifirlama istegi: planlayici bir sonraki cercevesinde siler
 * (sayaclarin tek yazari planlayicidir). */
void planlayici_ozet_sifirla(void);

#endif /* PLANLAYICI_H */
