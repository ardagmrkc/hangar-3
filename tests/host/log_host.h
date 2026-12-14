/*
 * log_host.h - log_olay()'in PC uygulamasi (testler ve simulator)
 *
 * Firmware'de log_olay() LogQueue'ya (128 kayit) bloklamadan yazar; burada
 * ayni davranis bir diziyle taklit edilir: kapasite dolunca kayit atilir
 * ve kayip sayaci (LOG_DROPS) artar. seq atilan kayitta da artar: PC'deki
 * bosluk kaybi gosterir (firmware ile ayni).
 */
#ifndef LOG_HOST_H
#define LOG_HOST_H

#include <stdint.h>
#include "log_kayit.h"

#define LOG_HOST_AZAMI      1024U

void log_host_sifirla(void);
void log_host_seviye(uint8_t seviye);           /* HNG_LOG_*; varsayilan DEBUG */
void log_host_kapasite(uint32_t kapasite);      /* varsayilan LOG_HOST_AZAMI */
void log_host_saat_us(uint32_t us);             /* ts_us kaynagi */
uint32_t log_host_al(log_rec_t *hedef, uint32_t azami);  /* en eskiden alir, kuyruktan cikarir */
uint32_t log_host_bekleyen(void);
uint32_t log_host_kayip(void);
uint32_t log_host_yazilan(void);
uint16_t log_host_seq(void);                    /* bir sonraki seq */
/* Son kaydi bulur (event eslesen en yeni); yoksa NULL. Kuyruktan cikarmaz. */
const log_rec_t *log_host_son(uint16_t event);

#endif /* LOG_HOST_H */
