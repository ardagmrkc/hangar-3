/*
 * dsp_profil.h - F8 tani: Dispatcher isinin evre evre suresi (kartta)
 *
 * Yalnizca WCET derlemesinde (HNG_WCET_SOGUK) acilir; host ve diger
 * derlemelerde DSP_EVRE bostur. Her DSP_EVRE(e) cagrisi, onceki isaretten bu
 * yana gecen sureyi e evresine yazar: gorevin kendi calismasi (C, ust oncelikli
 * gorevlerin girisimi haric), duvar saati ve bu arada kac kez kesildigi.
 * Sonuclar DTCM'deki g_dsp_profil'dedir (cache'lenmez); ST-LINK ile kart
 * durdurulmadan okunur (tools/dsp_profil.py).
 */
#ifndef DSP_PROFIL_H
#define DSP_PROFIL_H

#include <stdint.h>

#define DSP_E_BAS       0U   /* is basi: cache bosaltma (WCET derlemesi)   */
#define DSP_E_ONCESI    1U   /* filo kopyasi, modlar, hb yaslari           */
#define DSP_E_KILIT     2U   /* JobTable kilidi                            */
#define DSP_E_HAZIRLIK  3U   /* envanter kopyasi, kapilar, tabla sayimi    */
#define DSP_E_ARIZA     4U
#define DSP_E_BAGIMSIZ  5U
#define DSP_E_SIPARIS   6U   /* siralama + siparis_isle                    */
#define DSP_E_KOPYA     7U
#define DSP_E_ENVANTER  8U   /* envanter_isleri + otomatik_giris           */
#define DSP_E_DEVRIYE   9U   /* devriye_isleri + yaslandir                 */
#define DSP_E_ATAMA     10U
#define DSP_E_TAKIP     11U
#define DSP_E_GONDER    12U  /* kilidi birakma + gonder                    */
#define DSP_E_KOMUT     13U  /* komut isi: dispatcher_komut                */
#define DSP_E_SON       14U  /* isin geri kalani (wdg, kilit denetimi)     */
#define DSP_E_SAYISI    16U

#if defined(HNG_WCET_SOGUK)
#define HNG_DSP_PROFIL  1
void dsp_profil_evre(uint32_t evre);
void dsp_profil_sifirla(void);  /* zamanlama tablosu sifirlaninca */
#define DSP_EVRE(e)             dsp_profil_evre(e)
#define DSP_PROFIL_SIFIRLA()    dsp_profil_sifirla()
#else
#define DSP_EVRE(e)             ((void)0)
#define DSP_PROFIL_SIFIRLA()    ((void)0)
#endif

#endif /* DSP_PROFIL_H */
