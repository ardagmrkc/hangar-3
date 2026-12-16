/*
 * envanter.c - urunler ve raflar (InventoryMutex, kilit 3)
 *
 * Bellek: 32 urun x 20 bayt + 128 raf x 2 bayt; DTCM/.bss. Butun donguler
 * urun ya da raf sayisiyla sinirlidir.
 */
#include "envanter.h"
#include "kilit.h"
#include "robot.h"

#include <stddef.h>
#include <string.h>

#define XORSHIFT_SIFIR_YERINE   0x9E3779B9U
#define ENV_TOHUM_KARISTIR      0x5BD1E995U
#define PAKETLI_ORAN            4U      /* baslangicta her 4 urunden ~1'i paketli */

env_sayac_t g_env;

static urun_t   urunler[ENV_URUN_AZAMI];
static uint16_t raf_sahibi[HRT_RAF_AZAMI];      /* duran ya da gelecek urun */
static uint16_t rampa_sahibi[HRT_RAMPA_SAYISI];
static uint16_t son_id;
static uint32_t rng;

/* F8: tutarlilik denetiminin kimlik -> yuva karma tablosu (acik adresleme,
 * dogrusal yoklama). Kimligin iki kez gecmedigi ve raf / rampa sahiplerinin
 * yasayan bir urunu gosterdigi urun sayisinin karesiyle degil dogrusal
 * surede denetlenir: 100 urunde ~4950 kimlik karsilastirmasi ve raf basina
 * 100 urunluk tarama yerine her urun ve her raf icin birkac yoklama.
 * Yalnizca Inventory kilidi altinda kullanilir. */
#define KIMLIK_KOVA     128U    /* 2'nin kuvveti */
_Static_assert(KIMLIK_KOVA > ENV_URUN_AZAMI, "karma tablosunda bos kova kalmali");
_Static_assert(ENV_URUN_AZAMI <= 0xFFU, "yuva uint8_t");
static uint16_t kova_id[KIMLIK_KOVA];       /* 0: bos */
static uint8_t  kova_yuva[KIMLIK_KOVA];

/* Dokumanda urun listesi yok; F4 secimi (README "F4: urunler"). */
static const sku_t skular[ENV_SKU_SAYISI] =
{
    {  5U, 0U },    /* 0 Elektronik    */
    { 12U, 0U },    /* 1 Gida          */
    { 15U, 1U },    /* 2 Kimyasal (tehlikeli) */
    { 40U, 0U },    /* 3 Makine parcasi (agir) */
    {  3U, 0U },    /* 4 Tekstil       */
    { 20U, 0U }     /* 5 Yedek parca   */
};

static uint32_t xorshift32(uint32_t *d)
{
    uint32_t x = *d;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *d = x;
    return x;
}

static uint32_t kilitle(void)
{
    uint32_t const alindi = kilit_al(KILIT_ENVANTER);

    if (alindi == 0U)
    {
        g_env.kilit_hatasi++;
    }
    return alindi;
}

sku_t env_sku(uint8_t sku)
{
    sku_t s = { 0U, 0U };

    if (sku < ENV_SKU_SAYISI)
    {
        s = skular[sku];
    }
    return s;
}

uint32_t env_sku_kisitli(uint8_t sku)
{
    sku_t const s = env_sku(sku);

    return ((s.agirlik_kg > ENV_AGIR_KG) || (s.tehlikeli != 0U)) ? 1U : 0U;
}

/* ---- Kilit tutulurken kullanilan yardimcilar ------------------------- */

static uint32_t bul(uint16_t id)
{
    uint32_t i;
    uint32_t sonuc = ENV_URUN_AZAMI;

    if (id != 0U)
    {
        for (i = 0U; (i < ENV_URUN_AZAMI) && (sonuc == ENV_URUN_AZAMI); i++)
        {
            if (urunler[i].id == id)
            {
                sonuc = i;
            }
        }
    }
    return sonuc;
}

static uint32_t bos_slot(void)
{
    uint32_t i;
    uint32_t sonuc = ENV_URUN_AZAMI;

    for (i = 0U; (i < ENV_URUN_AZAMI) && (sonuc == ENV_URUN_AZAMI); i++)
    {
        if (urunler[i].id == 0U)
        {
            sonuc = i;
        }
    }
    return sonuc;
}

static uint16_t yeni_id(void)
{
    son_id++;
    if (son_id == 0U)
    {
        son_id = 1U;
    }
    return son_id;
}

static void urun_temizle(urun_t *u)
{
    (void)memset(u, 0, sizeof(*u));
    u->dugum = (dugum_t)HRT_YOK;
    u->hedef_raf = (dugum_t)HRT_YOK;
    u->rampa = ENV_YOK;
}

/* Urunu siler: tuttugu raf/rampa ayirmalari da kalkar. */
static void urun_sil(uint32_t i)
{
    uint16_t const id = urunler[i].id;
    uint32_t r;

    for (r = 0U; r < HRT_RAF_AZAMI; r++)
    {
        if (raf_sahibi[r] == id)
        {
            raf_sahibi[r] = 0U;
        }
    }
    for (r = 0U; r < HRT_RAMPA_SAYISI; r++)
    {
        if (rampa_sahibi[r] == id)
        {
            rampa_sahibi[r] = 0U;
        }
    }
    urun_temizle(&urunler[i]);
}

static uint32_t raf_uygun(uint8_t raf, uint8_t sku)
{
    dugum_t const d = harita_raf(raf);

    return ((d != (dugum_t)HRT_YOK) && (raf_sahibi[raf] == 0U) &&
            ((env_sku_kisitli(sku) == 0U) || (harita_raf_z(d) <= ENV_AGIR_Z_AZAMI))) ? 1U : 0U;
}

static uint32_t k_yuku(void)
{
    uint32_t i;
    uint32_t n = 0U;

    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if ((urunler[i].id != 0U) && (urunler[i].k_ayrildi != 0U))
        {
            n++;
        }
    }
    return n;
}

/* Bir giris kapisinda bekleyen urun sayisi. */
static uint32_t kapidaki(dugum_t kapi)
{
    uint32_t i;
    uint32_t n = 0U;

    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        if ((urunler[i].id != 0U) && (urunler[i].durum == URUN_GIRISTE) && (urunler[i].dugum == kapi))
        {
            n++;
        }
    }
    return n;
}

/* Fibonacci karmasi: ardisik kimlikler kovalara dagilir. */
static uint32_t kova_bas(uint16_t id)
{
    return ((((uint32_t)id * 40503U) & 0xFFFFU) >> 9U) & (KIMLIK_KOVA - 1U);
}

/* 1: eklendi; 0: kimlik zaten var (ya da 0). */
static uint32_t kova_ekle(uint16_t id, uint8_t yuva)
{
    uint32_t k = kova_bas(id);
    uint32_t n;
    uint32_t sonuc = 2U;

    for (n = 0U; (n < KIMLIK_KOVA) && (sonuc == 2U) && (id != 0U); n++)
    {
        if (kova_id[k] == 0U)
        {
            kova_id[k] = id;
            kova_yuva[k] = yuva;
            sonuc = 1U;
        }
        else if (kova_id[k] == id)
        {
            sonuc = 0U;
        }
        else
        {
            k = (k + 1U) & (KIMLIK_KOVA - 1U);
        }
    }
    return (sonuc == 1U) ? 1U : 0U;
}

/* bul() gibi (ilk eklenen = en kucuk yuva); yoksa ENV_URUN_AZAMI. */
static uint32_t kova_bul(uint16_t id)
{
    uint32_t k = kova_bas(id);
    uint32_t n;
    uint32_t sonuc = ENV_URUN_AZAMI;
    uint32_t bitti = (id == 0U) ? 1U : 0U;

    for (n = 0U; (n < KIMLIK_KOVA) && (bitti == 0U); n++)
    {
        if (kova_id[k] == 0U)
        {
            bitti = 1U;
        }
        else if (kova_id[k] == id)
        {
            sonuc = kova_yuva[k];
            bitti = 1U;
        }
        else
        {
            k = (k + 1U) & (KIMLIK_KOVA - 1U);
        }
    }
    return sonuc;
}

static uint32_t tutarlilik(void)
{
    uint32_t ok = 1U;
    uint32_t aktif = 0U;
    uint32_t i;

    (void)memset(kova_id, 0, sizeof(kova_id));
    for (i = 0U; i < ENV_URUN_AZAMI; i++)
    {
        urun_t const *u = &urunler[i];

        if (u->id == 0U)
        {
            continue;
        }
        aktif++;
        if (kova_ekle(u->id, (uint8_t)i) == 0U)
        {
            ok = 0U;                /* ayni kimlik iki urunde */
        }
        if (u->sku >= ENV_SKU_SAYISI)
        {
            ok = 0U;
        }
        switch (u->durum)
        {
        case URUN_RAFTA:
        {
            uint8_t const r = harita_raf_indeksi(u->dugum);

            if ((r == 0xFFU) || (raf_sahibi[r] != u->id) || (u->tutan != 0U) ||
                (u->hedef_raf != (dugum_t)HRT_YOK))
            {
                ok = 0U;
            }
            break;
        }
        case URUN_TASINIYOR:
            if ((u->tutan < HNG_DUGUM_ROBOT_ILK) || (u->tutan > HNG_DUGUM_ROBOT_SON) ||
                (u->dugum != (dugum_t)HRT_YOK))
            {
                ok = 0U;
            }
            break;
        case URUN_KONTROLDE:
            if ((u->dugum != harita_kontrol()) || (u->k_ayrildi == 0U))
            {
                ok = 0U;
            }
            break;
        case URUN_RAMPADA:
            if ((u->rampa >= HRT_RAMPA_SAYISI) || (rampa_sahibi[u->rampa] != u->id) ||
                (u->dugum != harita_rampa(u->rampa)))
            {
                ok = 0U;
            }
            break;
        case URUN_GIRISTE:
            if (harita_giris_indeksi(u->dugum) == 0xFFU)
            {
                ok = 0U;
            }
            break;
        case URUN_YERDE:
            if ((harita_gecilir(u->dugum, 0U) == 0U) || (u->tutan != 0U))
            {
                ok = 0U;
            }
            break;
        case URUN_ARIZADA:
            if ((u->tutan < HNG_DUGUM_ROBOT_ILK) || (u->tutan > HNG_DUGUM_ROBOT_SON) ||
                (u->dugum >= HRT_DUGUM_SAYISI))
            {
                ok = 0U;
            }
            break;
        default:
            ok = 0U;
            break;
        }
        if (u->hedef_raf != (dugum_t)HRT_YOK)
        {
            uint8_t const r = harita_raf_indeksi(u->hedef_raf);

            if ((r == 0xFFU) || (raf_sahibi[r] != u->id))
            {
                ok = 0U;
            }
        }
    }

    /* Raf ve rampa tablolari: her kayit yasayan bir urunu gostermeli. */
    for (i = 0U; i < HRT_RAF_AZAMI; i++)
    {
        if (raf_sahibi[i] != 0U)
        {
            uint32_t const k = kova_bul(raf_sahibi[i]);
            dugum_t const d = harita_raf((uint8_t)i);

            if ((k == ENV_URUN_AZAMI) ||
                !(((urunler[k].durum == URUN_RAFTA) && (urunler[k].dugum == d)) ||
                  (urunler[k].hedef_raf == d)))
            {
                ok = 0U;
            }
        }
    }
    for (i = 0U; i < HRT_RAMPA_SAYISI; i++)
    {
        if (rampa_sahibi[i] != 0U)
        {
            uint32_t const k = kova_bul(rampa_sahibi[i]);

            if ((k == ENV_URUN_AZAMI) || (urunler[k].rampa != i))
            {
                ok = 0U;
            }
        }
    }

    if (k_yuku() > ENV_K_KAPASITE)
    {
        ok = 0U;
    }
    for (i = 0U; i < HRT_GIRIS_SAYISI; i++)
    {
        if (kapidaki(harita_giris((uint8_t)i)) > ENV_GIRIS_KAPASITE)
        {
            ok = 0U;
        }
    }
    if (g_env.gelen != (aktif + g_env.sevk_arda + g_env.sevk_baska + g_env.iade))
    {
        ok = 0U;
    }
    return ok;
}

/* ---- Genel arayuz ----------------------------------------------------- */

void env_baslat(uint32_t tohum)
{
    uint32_t i;

    if (kilitle() != 0U)
    {
        uint8_t const raf_adedi = harita_raf_sayisi();

        for (i = 0U; i < ENV_URUN_AZAMI; i++)
        {
            urun_temizle(&urunler[i]);
        }
        (void)memset(raf_sahibi, 0, sizeof(raf_sahibi));
        (void)memset(rampa_sahibi, 0, sizeof(rampa_sahibi));
        (void)memset(&g_env, 0, sizeof(g_env));
        /* son_id sifirlanmaz: eski filodan gec kalan bir robot yazmasi yeni
         * bir urunle karismasin (kimlikler bir sure tekrar etmez). */
        rng = tohum ^ ENV_TOHUM_KARISTIR;
        if (rng == 0U)
        {
            rng = XORSHIFT_SIFIR_YERINE;
        }

        for (i = 0U; (i < ENV_BASLANGIC_URUN) && (raf_adedi > 0U); i++)
        {
            uint8_t const sku = (uint8_t)(xorshift32(&rng) % ENV_SKU_SAYISI);
            uint32_t r = xorshift32(&rng) % raf_adedi;
            uint32_t deneme;
            uint32_t bulundu = 0U;

            for (deneme = 0U; (deneme < raf_adedi) && (bulundu == 0U); deneme++)
            {
                if (raf_uygun((uint8_t)r, sku) != 0U)
                {
                    bulundu = 1U;
                }
                else
                {
                    r = (r + 1U) % raf_adedi;
                }
            }
            if (bulundu != 0U)
            {
                urun_t *u = &urunler[i];
                dugum_t const d = harita_raf((uint8_t)r);

                u->id = yeni_id();
                u->sku = sku;
                u->durum = URUN_RAFTA;
                u->dugum = d;
                u->z = (int16_t)harita_raf_z(d);
                u->bayrak = ((xorshift32(&rng) % PAKETLI_ORAN) == 0U) ? ENV_B_PAKETLI : 0U;
                raf_sahibi[r] = u->id;
                g_env.gelen++;
            }
        }

        /* Bozuk urunler paketsiz olanlardan (paketli = kontrolden gecmis). */
        for (i = 0U; i < ENV_BASLANGIC_BOZUK; i++)
        {
            uint32_t k = xorshift32(&rng) % ENV_BASLANGIC_URUN;
            uint32_t deneme;
            uint32_t konuldu = 0U;

            for (deneme = 0U; (deneme < ENV_BASLANGIC_URUN) && (konuldu == 0U); deneme++)
            {
                if ((urunler[k].id != 0U) && ((urunler[k].bayrak & (ENV_B_PAKETLI | ENV_B_BOZUK)) == 0U))
                {
                    urunler[k].bayrak |= ENV_B_BOZUK;
                    konuldu = 1U;
                }
                else
                {
                    k = (k + 1U) % ENV_BASLANGIC_URUN;
                }
            }
        }
        kilit_birak(KILIT_ENVANTER);
    }
}

uint16_t env_giris_ekle(uint8_t sku, uint8_t bozuk)
{
    uint16_t id = 0U;

    if ((sku < ENV_SKU_SAYISI) && (kilitle() != 0U))
    {
        uint32_t const i = bos_slot();
        dugum_t kapi = (dugum_t)HRT_YOK;
        uint32_t en_az = ENV_GIRIS_KAPASITE;
        uint8_t g;

        /* En bos kapi (esitlikte kucuk indeks); hepsi doluysa urun gelmez. */
        for (g = 0U; g < HRT_GIRIS_SAYISI; g++)
        {
            uint32_t const n = kapidaki(harita_giris(g));

            if (n < en_az)
            {
                en_az = n;
                kapi = harita_giris(g);
            }
        }
        if ((i < ENV_URUN_AZAMI) && (kapi != (dugum_t)HRT_YOK))
        {
            urun_t *u = &urunler[i];

            urun_temizle(u);
            u->id = yeni_id();
            u->sku = sku;
            u->durum = URUN_GIRISTE;
            u->dugum = kapi;
            u->bayrak = (bozuk != 0U) ? ENV_B_BOZUK : 0U;
            g_env.gelen++;
            id = u->id;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return id;
}

static uint32_t kopyala(urun_t hedef[ENV_URUN_AZAMI], env_ozet_t *ozet, uint32_t denetle)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        if (hedef != NULL)
        {
            (void)memcpy(hedef, urunler, sizeof(urunler));
        }
        if (ozet != NULL)
        {
            uint32_t i;

            (void)memset(ozet, 0, sizeof(*ozet));
            for (i = 0U; i < ENV_URUN_AZAMI; i++)
            {
                urun_t const *u = &urunler[i];

                if (u->id == 0U)
                {
                    continue;
                }
                ozet->aktif++;
                switch (u->durum)
                {
                case URUN_RAFTA:     ozet->rafta++;     break;
                case URUN_TASINIYOR: ozet->tasinan++;   break;
                case URUN_KONTROLDE: ozet->kontrolde++; break;
                case URUN_RAMPADA:   ozet->rampada++;   break;
                case URUN_YERDE:     ozet->yerde++;     break;
                case URUN_ARIZADA:   ozet->arizada++;   break;
                default:             ozet->giriste++;   break;
                }
                if (u->sku < ENV_SKU_SAYISI)
                {
                    if (((u->durum == URUN_RAFTA) || ((u->durum == URUN_GIRISTE) && (u->is == 0U))) &&
                        ((u->bayrak & ENV_B_BOZUK_BILINEN) == 0U) && (u->siparis == 0U))
                    {
                        ozet->mevcut[u->sku]++;
                    }
                    else if ((u->durum == URUN_GIRISTE) ||
                             ((u->durum == URUN_TASINIYOR) && (u->hedef_raf != (dugum_t)HRT_YOK)))
                    {
                        ozet->gelecek[u->sku]++;
                    }
                    else
                    {
                        /* siparise ayrilmis, yolda ya da bozuk */
                    }
                }
            }
            ozet->k_dolu = (uint8_t)k_yuku();
            ozet->tutarli = (denetle != 0U) ? (uint8_t)tutarlilik() : (uint8_t)ENV_TUTARLI_YOK;
            ozet->sayac = g_env;
        }
        kilit_birak(KILIT_ENVANTER);
        tamam = 1U;
    }
    return tamam;
}

uint32_t env_kopyala(urun_t hedef[ENV_URUN_AZAMI], env_ozet_t *ozet)
{
    return kopyala(hedef, ozet, 1U);
}

uint32_t env_kopyala_hizli(urun_t hedef[ENV_URUN_AZAMI], env_ozet_t *ozet)
{
    return kopyala(hedef, ozet, 0U);
}

uint32_t env_urun(uint16_t id, urun_t *u)
{
    uint32_t bulundu = 0U;

    if ((u != NULL) && (kilitle() != 0U))
    {
        uint32_t const i = bul(id);

        if (i < ENV_URUN_AZAMI)
        {
            *u = urunler[i];
            bulundu = 1U;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return bulundu;
}

uint16_t env_siparis_icin_sec(uint8_t sku, uint16_t siparis)
{
    uint16_t secilen = 0U;

    if ((siparis != 0U) && (kilitle() != 0U))
    {
        uint32_t i;
        uint32_t en_iyi = ENV_URUN_AZAMI;
        int32_t en_iyi_puan = 0x7FFFFFFF;

        for (i = 0U; i < ENV_URUN_AZAMI; i++)
        {
            urun_t const *u = &urunler[i];

            if ((u->id != 0U) && (u->sku == sku) &&
                ((u->durum == URUN_RAFTA) || (u->durum == URUN_GIRISTE)) &&
                ((u->bayrak & ENV_B_BOZUK_BILINEN) == 0U) && (u->siparis == 0U) && (u->is == 0U))
            {
                /* Paketli urun kontrolu atlar: once o. Sonra kapida bekleyen
                 * (rafa yerlestirme yolculugu kalkar), sonra kontrole yakin. */
                int32_t const puan = harita_uzaklik_mm(u->dugum, harita_kontrol()) +
                                     (((u->bayrak & ENV_B_PAKETLI) != 0U) ? 0 : 1000000) -
                                     ((u->durum == URUN_GIRISTE) ? 500000 : 0);

                if (puan < en_iyi_puan)
                {
                    en_iyi_puan = puan;
                    en_iyi = i;
                }
            }
        }
        if (en_iyi < ENV_URUN_AZAMI)
        {
            urun_t *u = &urunler[en_iyi];

            if (u->hedef_raf != (dugum_t)HRT_YOK)
            {
                /* Kapidaki urun siparise gidiyor: ayrilan raf bosalir. */
                uint8_t const r = harita_raf_indeksi(u->hedef_raf);

                if ((r != 0xFFU) && (raf_sahibi[r] == u->id))
                {
                    raf_sahibi[r] = 0U;
                }
                u->hedef_raf = (dugum_t)HRT_YOK;
            }
            u->siparis = siparis;
            secilen = u->id;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return secilen;
}

void env_siparis_birak(uint16_t urun)
{
    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if (i < ENV_URUN_AZAMI)
        {
            urunler[i].siparis = 0U;
        }
        kilit_birak(KILIT_ENVANTER);
    }
}

void env_is_yaz(uint16_t urun, uint16_t is)
{
    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if (i < ENV_URUN_AZAMI)
        {
            urunler[i].is = is;
        }
        kilit_birak(KILIT_ENVANTER);
    }
}

dugum_t env_raf_ayir(uint16_t urun)
{
    dugum_t raf = (dugum_t)HRT_YOK;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].hedef_raf == (dugum_t)HRT_YOK))
        {
            uint8_t const adet = harita_raf_sayisi();
            /* kapidaki urun kendi kapisina, digerleri orta kapiya yakin raf */
            dugum_t const cikis = (urunler[i].durum == URUN_GIRISTE) ? urunler[i].dugum : harita_giris(1U);
            uint8_t r;
            uint8_t en_iyi = 0xFFU;
            int32_t en_iyi_u = 0x7FFFFFFF;

            for (r = 0U; r < adet; r++)
            {
                if (raf_uygun(r, urunler[i].sku) != 0U)
                {
                    int32_t const u = harita_uzaklik_mm(harita_raf(r), cikis);

                    if (u < en_iyi_u)
                    {
                        en_iyi_u = u;
                        en_iyi = r;
                    }
                }
            }
            if (en_iyi != 0xFFU)
            {
                raf = harita_raf(en_iyi);
                raf_sahibi[en_iyi] = urunler[i].id;
                urunler[i].hedef_raf = raf;
            }
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return raf;
}

uint32_t env_k_ayir(uint16_t urun)
{
    uint32_t ayrildi = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if (i < ENV_URUN_AZAMI)
        {
            if (urunler[i].k_ayrildi != 0U)
            {
                ayrildi = 1U;
            }
            else if (k_yuku() < ENV_K_KAPASITE)
            {
                urunler[i].k_ayrildi = 1U;
                ayrildi = 1U;
            }
            else
            {
                /* tabla dolu */
            }
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return ayrildi;
}

void env_k_birak(uint16_t urun)
{
    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].durum != URUN_KONTROLDE))
        {
            urunler[i].k_ayrildi = 0U;
        }
        kilit_birak(KILIT_ENVANTER);
    }
}

uint32_t env_al(uint16_t urun, uint8_t robot, dugum_t dugum)
{
    uint32_t alindi = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].dugum == dugum) &&
            ((urunler[i].durum == URUN_RAFTA) || (urunler[i].durum == URUN_KONTROLDE) ||
             (urunler[i].durum == URUN_GIRISTE) || (urunler[i].durum == URUN_YERDE) ||
             (urunler[i].durum == URUN_ARIZADA)))
        {
            urun_t *u = &urunler[i];

            if (u->durum == URUN_RAFTA)
            {
                uint8_t const r = harita_raf_indeksi(dugum);

                if (r != 0xFFU)
                {
                    raf_sahibi[r] = 0U;
                }
            }
            if (u->durum == URUN_KONTROLDE)
            {
                u->k_ayrildi = 0U;  /* kontrol tablasindan ayrildi */
            }
            u->durum = URUN_TASINIYOR;
            u->tutan = robot;
            u->dugum = (dugum_t)HRT_YOK;
            u->z = 0;
            alindi = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return alindi;
}

/* Robotun tasidigi urun mu? (kilit tutulurken) */
static uint32_t tasinan(uint16_t urun, uint8_t robot)
{
    uint32_t const i = bul(urun);

    return ((i < ENV_URUN_AZAMI) && (urunler[i].durum == URUN_TASINIYOR) &&
            (urunler[i].tutan == robot)) ? i : ENV_URUN_AZAMI;
}

uint32_t env_birak_raf(uint16_t urun, uint8_t robot, dugum_t raf)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = tasinan(urun, robot);
        uint8_t const r = harita_raf_indeksi(raf);

        if ((i < ENV_URUN_AZAMI) && (r != 0xFFU) && (urunler[i].hedef_raf == raf) &&
            (raf_sahibi[r] == urun))
        {
            urun_t *u = &urunler[i];

            u->durum = URUN_RAFTA;
            u->dugum = raf;
            u->z = (int16_t)harita_raf_z(raf);
            u->tutan = 0U;
            u->hedef_raf = (dugum_t)HRT_YOK;
            tamam = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

uint32_t env_birak_kontrol(uint16_t urun, uint8_t robot)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = tasinan(urun, robot);

        if (i < ENV_URUN_AZAMI)
        {
            urun_t *u = &urunler[i];

            u->durum = URUN_KONTROLDE;
            u->dugum = harita_kontrol();
            u->tutan = 0U;
            u->k_ayrildi = 1U;
            tamam = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

uint8_t env_rampa_ayir(uint16_t urun)
{
    uint8_t yuva = ENV_YOK;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if (i < ENV_URUN_AZAMI)
        {
            uint8_t r;

            if (urunler[i].rampa < HRT_RAMPA_SAYISI)
            {
                yuva = urunler[i].rampa;
            }
            for (r = 0U; (r < HRT_RAMPA_SAYISI) && (yuva == ENV_YOK); r++)
            {
                if (rampa_sahibi[r] == 0U)
                {
                    rampa_sahibi[r] = urun;
                    urunler[i].rampa = r;
                    yuva = r;
                }
            }
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return yuva;
}

uint32_t env_yere_birak(uint16_t urun, uint8_t robot, dugum_t dugum)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = tasinan(urun, robot);

        if ((i < ENV_URUN_AZAMI) && (harita_gecilir(dugum, 0U) != 0U))
        {
            urunler[i].durum = URUN_YERDE;
            urunler[i].tutan = 0U;
            urunler[i].dugum = dugum;
            urunler[i].z = 0;
            tamam = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

uint32_t env_arizaya_al(uint16_t urun, uint8_t robot, dugum_t dugum)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = tasinan(urun, robot);

        if ((i < ENV_URUN_AZAMI) && (dugum < HRT_DUGUM_SAYISI))
        {
            urunler[i].durum = URUN_ARIZADA;
            urunler[i].dugum = dugum;
            urunler[i].z = 0;
            tamam = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

uint32_t env_arizadan_indir(uint16_t urun, uint8_t robot, dugum_t dugum)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].durum == URUN_ARIZADA) &&
            (urunler[i].tutan == robot) && (urunler[i].dugum == dugum) &&
            (harita_gecilir(dugum, 0U) != 0U))
        {
            urunler[i].durum = URUN_YERDE;
            urunler[i].tutan = 0U;
            tamam = 1U;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

void env_rampa_birak(uint16_t urun)
{
    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].durum != URUN_RAMPADA) &&
            (urunler[i].rampa < HRT_RAMPA_SAYISI))
        {
            if (rampa_sahibi[urunler[i].rampa] == urun)
            {
                rampa_sahibi[urunler[i].rampa] = 0U;
            }
            urunler[i].rampa = ENV_YOK;
        }
        kilit_birak(KILIT_ENVANTER);
    }
}

uint32_t env_birak_rampa(uint16_t urun, uint8_t robot)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = tasinan(urun, robot);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].rampa < HRT_RAMPA_SAYISI) &&
            (rampa_sahibi[urunler[i].rampa] == urun))
        {
            urun_t *u = &urunler[i];

            u->durum = URUN_RAMPADA;
            u->dugum = harita_rampa(u->rampa);
            u->tutan = 0U;
            tamam = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

uint32_t env_birak_iade(uint16_t urun, uint8_t robot)
{
    uint32_t tamam = 0U;

    if (kilitle() != 0U)
    {
        uint32_t const i = tasinan(urun, robot);

        if (i < ENV_URUN_AZAMI)
        {
            urun_sil(i);
            g_env.iade++;
            tamam = 1U;
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return tamam;
}

uint32_t env_kontrol(uint16_t urun)
{
    uint32_t sonuc = 2U;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].durum == URUN_KONTROLDE))
        {
            if ((urunler[i].bayrak & ENV_B_BOZUK) != 0U)
            {
                urunler[i].bayrak |= ENV_B_BOZUK_BILINEN;
                sonuc = 1U;
            }
            else
            {
                urunler[i].bayrak |= ENV_B_PAKETLI;
                sonuc = 0U;
            }
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return sonuc;
}

uint8_t env_sevk(uint16_t urun, uint16_t km)
{
    uint8_t kargo = KARGO_YOK;

    if (kilitle() != 0U)
    {
        uint32_t const i = bul(urun);

        if ((i < ENV_URUN_AZAMI) && (urunler[i].durum == URUN_RAMPADA) &&
            ((urunler[i].bayrak & ENV_B_BOZUK) == 0U))
        {
            if (km <= ENV_ARDA_KM_AZAMI)
            {
                kargo = KARGO_ARDA;
                g_env.sevk_arda++;
            }
            else
            {
                kargo = KARGO_BASKA;
                g_env.sevk_baska++;
            }
            urun_sil(i);
        }
        else
        {
            g_env.hata++;
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return kargo;
}

uint16_t env_tara(dugum_t dugum)
{
    static const int8_t dsu[5] = { 0, 1, -1, 0, 0 };
    static const int8_t dsa[5] = { 0, 0, 0, 1, -1 };
    uint16_t bulunan = 0U;

    if ((dugum < HRT_DUGUM_SAYISI) && (kilitle() != 0U))
    {
        int32_t const su = harita_sutun(dugum);
        int32_t const sa = harita_satir(dugum);
        uint32_t y;

        for (y = 0U; y < 5U; y++)
        {
            dugum_t const n = harita_dugum(su + dsu[y], sa + dsa[y]);
            uint8_t const r = harita_raf_indeksi(n);

            if ((r != 0xFFU) && (raf_sahibi[r] != 0U) &&
                ((y == 0U) || (harita_gecis_var(dugum, n) != 0U)))
            {
                uint32_t const i = bul(raf_sahibi[r]);

                if ((i < ENV_URUN_AZAMI) && (urunler[i].durum == URUN_RAFTA) &&
                    (urunler[i].dugum == n) &&
                    ((urunler[i].bayrak & (ENV_B_BOZUK | ENV_B_BOZUK_BILINEN)) == ENV_B_BOZUK))
                {
                    urunler[i].bayrak |= ENV_B_BOZUK_BILINEN;
                    g_env.bozuk_bildirim++;
                    if (bulunan == 0U)
                    {
                        bulunan = urunler[i].id;
                    }
                }
            }
        }
        kilit_birak(KILIT_ENVANTER);
    }
    return bulunan;
}

uint32_t env_tutarli(void)
{
    uint32_t ok = 0U;

    if (kilitle() != 0U)
    {
        ok = tutarlilik();
        kilit_birak(KILIT_ENVANTER);
    }
    return ok;
}
