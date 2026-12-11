#ifndef NEFES_LED_H
#define NEFES_LED_H

/* NUCLEO-H753ZI kart uzerindeki LED'ler (UM2407, MB1364):
 *   LD1 yesil   PB0   -> TIM3_CH3  (AF2)  donanim PWM
 *   LD2 sari    PE1   -> bu pinde zamanlayici kanali YOK -> TIM3 kesmeleriyle
 *                        yazilim PWM (ayni frekans ve ayni duty)
 *   LD3 kirmizi PB14  -> TIM12_CH1 (AF2)  donanim PWM
 * LED'ler aktif-yuksek (pin 1 -> LED yanar).
 *
 * Is bolumu:
 *   - TIM3 kesmesi (oncelik 1, FreeRTOS'un maskeleyemedigi seviye): PWM
 *     periyodu seviyesindeki zamanlama, yani duty'yi uygulamak ve sari LED'i
 *     yakip sondurmek. FreeRTOS API'si cagirmaz.
 *   - "Nefes" FreeRTOS gorevi: her tick'te (1 ms) nefes egrisinde bir adim
 *     ilerler ve yeni hedef duty'yi kesmeye birakir.
 */

/* PWM tasiyici frekansi: goz titremeyi gormesin diye yuksek tutulur. */
#define PWM_FREKANS_HZ      1000UL

/* Duty cozunurlugu (ARR + 1): 0..10000 adim (%0.01). */
#define PWM_COZUNURLUK      10000UL

/* Nefes frekansi: saniyede 1 tam nefes (karanlik -> tam parlak -> karanlik).
 * configTICK_RATE_HZ'yi (1000) tam bolmeli. */
#define NEFES_FREKANS_HZ    1UL

/* Goz parlakligi dogrusal algilamaz; gamma duzeltmesi nefesi yumusak gosterir.
 * 1.0f = duzeltme yok. */
#define NEFES_GAMMA         2.2f

/* Nefes gorevinin onceligi ve yigini: gorev_tablosu.h (ONCELIK_NEFES,
 * YIGIN_NEFES). Kart LED'i bir yasam belirtisidir; en dusuk uygulama
 * onceliginde calisir, gecikmesi yalnizca nefesi bir an yavaslatir. */

/* Nefes tablosunu hesaplar, LED pinlerini ve TIM3/TIM12'yi ayarlar, PWM'i
 * baslatir ve "Nefes" gorevini (statik) olusturur. system_clock_config()'ten SONRA,
 * vTaskStartScheduler()'dan ONCE cagrilmali. */
void nefes_led_init(void);

#endif /* NEFES_LED_H */
