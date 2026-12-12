/*
 * siparis_agaci.h - siparis karar agaci (saf fonksiyon)
 *
 * Kaynak: tasarim dokumani "Siparis karar agaci":
 *   Stokta var mi? -- hayir --> STOK_YOK
 *   Paketlendi mi? -- hayir --> PICK + INSPECT; hasarli mi? -- evet -->
 *       IADE rafi, baska stok ara, yeniden kuyruga
 *   Rampa deposunda mi? -- hayir --> TRANSFER
 *   Robot sec: CARRY (+HAZMAT, +HEAVY)
 *   YUKLEYICI paketi rampaya alir
 *   Mesafe <= 50 km --> ArdaKargo, degilse BaskaKargo
 *
 * F4 haritasinda depolar gecitlerle bagli ve tek rampa C'dedir: TRANSFER,
 * urunu (kontrol istasyonundan ya da paketliyse dogrudan raftan) rampaya
 * goturen istir. Stok yoksa ve otomatik urun girisi aciksa siparis stok
 * bekler (SIP_STOK_BEKLIYOR; en fazla AGAC_STOK_BEKLEME_MS), kapaliysa
 * hemen STOK_YOK ile biter (HNG-F-03: her siparis sonlu surede biter).
 *
 * Fonksiyon tablolara dokunmaz: Dispatcher olgulari toplar, karari uygular.
 * Boylece her dal PC'de ayri ayri test edilir.
 */
#ifndef SIPARIS_AGACI_H
#define SIPARIS_AGACI_H

#include <stdint.h>

#define AGAC_STOK_BEKLEME_MS    300000U     /* 5 dk */

/* Eylemler */
#define AGAC_BEKLE              0U  /* adimin isi suruyor / yer yok      */
#define AGAC_IS                 1U  /* is_tur turunde is olustur          */
#define AGAC_STOK_BEKLE         2U  /* uygun urun yok, giris bekleniyor   */
#define AGAC_TESLIM             3U  /* siparis teslim edildi              */
#define AGAC_BASARISIZ          4U  /* neden ile biter                    */
#define AGAC_IADE               5U  /* urun bozuk: IADE isi, yeniden SEC  */

typedef struct
{
    uint8_t  adim;              /* SIP_ADIM_*                               */
    uint8_t  is_bitti;          /* adimin isi DONE oldu                     */
    uint8_t  hasarli;           /* INSPECT sonucu bozuk                     */
    uint8_t  urun_var;          /* SEC: siparise urun ayrildi               */
    uint8_t  paketli;           /* SEC: ayrilan urun paketli                */
    uint8_t  k_yer_var;         /* SEC: kontrol tablasinda yer ayrildi      */
    uint8_t  otomatik_stok;     /* AUTO_RESTOCK coil'i                      */
    uint8_t  rsv;
    uint16_t km;
    uint32_t stok_bekleme_ms;   /* STOK_BEKLIYOR'da gecen sure              */
} agac_girdi_t;

typedef struct
{
    uint8_t eylem;              /* AGAC_*                                   */
    uint8_t is_tur;             /* AGAC_IS: IS_TUR_*                        */
    uint8_t sonraki_adim;       /* SIP_ADIM_*                               */
    uint8_t neden;              /* AGAC_BASARISIZ: SIP_NEDEN_*              */
    uint8_t kargo;              /* LOAD ve TESLIM: KARGO_*                  */
} agac_karar_t;

agac_karar_t siparis_karar(const agac_girdi_t *g);

/* Kargo secimi: km <= 50 ArdaKargo, degilse BaskaKargo. */
uint8_t siparis_kargo(uint16_t km);

#endif /* SIPARIS_AGACI_H */
