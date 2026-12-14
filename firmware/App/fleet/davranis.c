/*
 * davranis.c - robot davranisi (F4)
 *
 * Butun donguler sabit ust sinirlidir (program <= 10 islem, yol <= 128
 * dugum, robot <= 16). Ozyineleme yok.
 */
#include "davranis.h"
#include "harita.h"
#include "rezervasyon.h"
#include "kilit.h"
#include "envanter.h"
#include "is_tablosu.h"
#include "bus_router.h"

#include <stddef.h>
#include <string.h>

#define XORSHIFT_SIFIR_YERINE   0x9E3779B9U
#define UM_YUZDE                ((uint32_t)DV_MESAFE_BASINA_YUZDE * 1000U)
#define DENEME_AZAMI            20U     /* envanter/is tablosu cevabi tekrar */
#define MOLA_ASGARI_MS          1000U   /* geri cekildikten sonra bekleme   */
#define MOLA_ARALIK_MS          2001U   /* 1 .. 3 s                          */
#define SONUC_YOK               0xFFU
#define DONGU_YOK               0xFFU
#define YANASMA_DOLU_CEZA       8U      /* hucre: dolu yanasma yeri cezasi  */

static const dv_tip_t tipler[HNG_ROBOT_TIP_SAYISI] =
{
    { 2000U,    0U,    0 },     /* GEZGIN                         */
    { 1500U, 1000U, 4500 },     /* TASIYICI (catal)               */
    {  800U,  750U, 3000 },     /* AGIR TASIYICI                  */
    { 1000U,  750U, 3000 },     /* HAZMAT                         */
    { 2500U, 1500U, 6000 },     /* SAYIM (drone)                  */
    {    0U,    0U,    0 },     /* KONTROL (sabit)                */
    {    0U,  500U, 1500 }      /* YUKLEYICI (teslim yerinde)     */
};

static uint32_t xorshift32(uint32_t *durum)
{
    uint32_t x = *durum;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    *durum = x;
    return x;
}

static uint32_t rastgele(uint32_t *durum, uint32_t ust)
{
    return xorshift32(durum) % ust;
}

dv_tip_t davranis_tip(uint8_t tip)
{
    dv_tip_t t = { 0U, 0U, 0 };

    if (tip < HNG_ROBOT_TIP_SAYISI)
    {
        t = tipler[tip];
    }
    return t;
}

uint32_t davranis_sabit(uint8_t tip)
{
    return ((tip == HNG_ROBOT_KONTROL) || (tip == HNG_ROBOT_YUKLEYICI)) ? 1U : 0U;
}

static uint8_t ucan(const robot_t *r)
{
    return (r->type == HNG_ROBOT_SAYIM) ? 1U : 0U;
}

static void hiz_sifirla(robot_t *r)
{
    r->vx = 0;
    r->vy = 0;
    r->vz = 0;
}

/* ---- Mesajlar (bloklamadan; kuyruk doluysa atilir) -------------------- */

static void mesaj_baslat(davranis_t *d, const robot_t *r, bus_mesaj_t *m, uint8_t tip)
{
    bus_mesaj_baslat(m, tip, r->id, HNG_DUGUM_STM32, d->mesaj_sira);
    d->mesaj_sira++;
}

static void ack_gonder(davranis_t *d, const robot_t *r, const bus_gorev_t *g,
                       uint8_t kabul, uint8_t neden)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_TASK_ACK);
    bus_ekle16(&m, g->is_id);
    bus_ekle16(&m, g->epoch);
    bus_ekle8(&m, kabul);
    bus_ekle8(&m, neden);
    (void)bus_gonder(&m);
}

static void done_gonder(davranis_t *d, const robot_t *r, uint8_t sonuc)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_TASK_DONE);
    bus_ekle16(&m, d->is.is_id);
    bus_ekle16(&m, d->is.epoch);
    bus_ekle8(&m, sonuc);
    bus_ekle16(&m, d->is.urun);
    (void)bus_gonder(&m);
}

static void progress_gonder(davranis_t *d, const robot_t *r, const dv_op_t *op)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_PROGRESS);
    bus_ekle16(&m, d->is.is_id);
    bus_ekle16(&m, d->is.epoch);
    bus_ekle8(&m, d->op_ind);
    bus_ekle8(&m, op->tur);
    bus_ekle16(&m, d->dugum);
    bus_ekle8(&m, r->battery_pct);
    (void)bus_gonder(&m);
}

static void move_gonder(davranis_t *d, const robot_t *r, uint8_t eylem, dugum_t dugum)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_MOVE_PKG);
    bus_ekle16(&m, d->is.urun);
    bus_ekle8(&m, eylem);
    bus_ekle16(&m, dugum);
    bus_ekle16(&m, (uint16_t)r->pos.z_mm);
    (void)bus_gonder(&m);
}

static void env_gonder(davranis_t *d, const robot_t *r, uint16_t urun, uint8_t olay,
                       dugum_t dugum)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_INVENTORY);
    bus_ekle16(&m, urun);
    bus_ekle8(&m, olay);
    bus_ekle16(&m, dugum);
    (void)bus_gonder(&m);
}

/* ---- Konum, tarama, batarya ------------------------------------------- */

static void konum_guncelle(davranis_t *d, robot_t *r, dugum_t yeni)
{
    uint8_t const depo = harita_depo(yeni);

    d->dugum = yeni;
    rez_konum_yaz(r->id, yeni);
    if (depo < HNG_DEPO_SAYISI)
    {
        r->depot = depo;
    }
}

static void tara(davranis_t *d, const robot_t *r, uint16_t etkin)
{
    if (((etkin & (HNG_CAP_DETECT | HNG_CAP_COUNT)) != 0U) && (d->dugum != d->son_taranan))
    {
        uint16_t const u = env_tara(d->dugum);

        d->son_taranan = d->dugum;
        if (u != 0U)
        {
            d->sayac.bozuk_bildirim++;
            env_gonder(d, r, u, BUS_ENV_BOZUK_BILDIRIM, d->dugum);
        }
    }
}

/* Parcayi bir adim surer; konum, hiz ve batarya guncellenir. 1: sona varildi. */
/* v_max 0: frenle (MOVE yok ya da batarya bitti; a_max ile yavaslayarak dur). */
static uint32_t parca_sur(davranis_t *d, robot_t *r, uint32_t v_max, uint32_t dt_ms)
{
    uint32_t const once = d->parca.yol_um;
    uint32_t const varildi = (v_max != 0U) ? kin_adim(&d->parca, v_max, KIN_A_MAX, dt_ms)
                                           : kin_frenle(&d->parca, KIN_A_MAX, dt_ms);

    if (davranis_sabit(r->type) == 0U)
    {
        d->mesafe_um += d->parca.yol_um - once;
        while (d->mesafe_um >= UM_YUZDE)
        {
            d->mesafe_um -= UM_YUZDE;
            if (r->battery_pct > 0U)
            {
                r->battery_pct--;
            }
        }
    }
    r->pos = kin_konum(&d->parca);
    kin_hiz_vektoru(&d->parca, &r->vx, &r->vy, &r->vz);
    return varildi;
}

/* ---- Program --------------------------------------------------------- */

static void op_ekle(davranis_t *d, uint8_t tur, uint8_t durum, dugum_t dugum, int32_t deger,
                    uint8_t yer)
{
    if (d->op_sayisi < DV_PROGRAM_AZAMI)
    {
        dv_op_t *op = &d->program[d->op_sayisi];

        (void)memset(op, 0, sizeof(*op));
        op->tur = tur;
        op->durum = durum;
        op->dugum = dugum;
        op->deger = deger;
        op->yer = yer;
        d->op_sayisi++;
    }
}

static void program_temizle(davranis_t *d, uint8_t mod)
{
    d->op_sayisi = 0U;
    d->op_ind = 0U;
    d->op_basladi = 0U;
    d->deneme = 0U;
    d->sure_ms = 0U;
    d->yol_boyu = 0U;
    d->parca_aktif = 0U;
    d->mod = mod;
}

/* Ucan robot icin hedefe gitmek: kalk, havadan git; yer robotu icin git. */
static void git_ekle(davranis_t *d, const robot_t *r, dugum_t hedef, uint8_t in)
{
    if (ucan(r) != 0U)
    {
        op_ekle(d, DV_OP_KALK, HNG_RDURUM_MOVING, (dugum_t)HRT_YOK, 0, 0U);
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, hedef, 0, 0U);
        if (in != 0U)
        {
            op_ekle(d, DV_OP_IN, HNG_RDURUM_MOVING, (dugum_t)HRT_YOK, 0, 0U);
        }
    }
    else
    {
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, hedef, 0, 0U);
    }
}

/* Urunu kaynaktan alma islemleri: raf (catalla), kontrol tablasi, giris.
 * GIT'in hedefi gecilemeyen bir hucreyse (raf, istasyon) robot onun bos bir
 * koridor komsusuna yanasir (git_yurut). */
static void alma_ekle(davranis_t *d, dugum_t kaynak, int32_t kaynak_z)
{
    uint8_t const tur = harita_tur(kaynak);

    op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, kaynak, 0, 0U);
    if (tur == HRT_RAF)
    {
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, kaynak_z, 0U);
        op_ekle(d, DV_OP_AL, HNG_RDURUM_WORKING, kaynak, 0, 0U);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, 0, 0U);
    }
    else
    {
        op_ekle(d, DV_OP_AL, HNG_RDURUM_WORKING, kaynak, 0, 0U);
    }
}

static void program_kur_is(davranis_t *d, const robot_t *r)
{
    bus_gorev_t const *g = &d->is;
    dugum_t const kaynak = (dugum_t)g->kaynak;
    dugum_t const hedef = (dugum_t)g->hedef;

    program_temizle(d, DV_MOD_IS);
    switch (g->tur)
    {
    case IS_TUR_PICK:
        alma_ekle(d, kaynak, g->kaynak_z);
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, harita_kontrol(), 0, 0U);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, harita_kontrol(), 0, DV_YER_KONTROL);
        break;
    case IS_TUR_TRANSFER:
        /* Rampa yuvasi (DockSem) robot rampaya yaklasinca ayrilir (git_yurut):
         * yuva, robotun urunu almaya gidip gelmesi boyunca bos kalmasin. */
        alma_ekle(d, kaynak, g->kaynak_z);
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, (dugum_t)HRT_YOK, 0, DV_YER_RAMPA);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, 0, DV_YER_RAMPA);
        break;
    case IS_TUR_IADE:
        alma_ekle(d, kaynak, g->kaynak_z);
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, harita_iade(), 0, 0U);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, harita_iade(), 0, DV_YER_IADE);
        break;
    case IS_TUR_YERLESTIR:
        alma_ekle(d, kaynak, g->kaynak_z);
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, hedef, 0, 0U);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, g->hedef_z, 0U);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, hedef, 0, DV_YER_RAF);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, 0, 0U);
        break;
    case IS_TUR_INSPECT:
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, (int32_t)DV_INSPECT_MS, 0U);
        op_ekle(d, DV_OP_KONTROL, HNG_RDURUM_WORKING, harita_kontrol(), 0, 0U);
        break;
    case IS_TUR_LOAD:
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, DV_YUKLEME_Z_MM, 0U);
        op_ekle(d, DV_OP_SEVK, HNG_RDURUM_WORKING, kaynak, 0, 0U);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, 0, 0U);
        break;
    default:    /* IS_TUR_COUNT: hedefe git (yolda tarar), orada tara */
        git_ekle(d, r, kaynak, 0U);
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, (int32_t)DV_COUNT_MS, 0U);
        break;
    }
}

/* ---- Yol ve rezervasyon ----------------------------------------------- */

/* yol[bas]'tan ayni yonde gidilebilen son indeks; en fazla DV_ONDEN_AYIR
 * hucre onden ayrilir (uzun koridoru tek robot kapatmasin). */
static uint16_t duz_parca_sonu(const davranis_t *d, uint16_t bas)
{
    uint16_t son = bas;

    if (((uint32_t)bas + 1U) < (uint32_t)d->yol_boyu)
    {
        pos_t const p0 = harita_merkez(d->yol[bas]);
        pos_t const p1 = harita_merkez(d->yol[bas + 1U]);
        int32_t const yx = (p1.x_mm > p0.x_mm) ? 1 : ((p1.x_mm < p0.x_mm) ? -1 : 0);
        int32_t const yy = (p1.y_mm > p0.y_mm) ? 1 : ((p1.y_mm < p0.y_mm) ? -1 : 0);
        uint32_t i;

        son = (uint16_t)(bas + 1U);
        for (i = (uint32_t)bas + 2U; (i < (uint32_t)d->yol_boyu) && (i <= ((uint32_t)bas + DV_ONDEN_AYIR)); i++)
        {
            pos_t const a = harita_merkez(d->yol[i - 1U]);
            pos_t const b = harita_merkez(d->yol[i]);
            int32_t const bx = (b.x_mm > a.x_mm) ? 1 : ((b.x_mm < a.x_mm) ? -1 : 0);
            int32_t const by = (b.y_mm > a.y_mm) ? 1 : ((b.y_mm < a.y_mm) ? -1 : 0);

            if ((bx != yx) || (by != yy))
            {
                break;
            }
            son = (uint16_t)i;
        }
    }
    return son;
}

/* Gecilemeyen hedefin (raf, kontrol istasyonu, iade rafi) yanasilacak
 * hucresi: koridor komsularindan yolu en kisa olan; baska robotun tuttugu
 * komsu cezalidir. Robot zaten bir komsudaysa orada kalir. Uygun komsu
 * yoksa harita_erisim. */
static dugum_t yanasma_sec(davranis_t *d, const robot_t *r, dugum_t hedef)
{
    dugum_t komsu[4];
    uint8_t const n = harita_komsular(hedef, 0U, komsu);
    dugum_t en_iyi = harita_erisim(hedef);
    uint32_t en_iyi_puan = 0xFFFFFFFFU;
    uint8_t i;

    for (i = 0U; i < n; i++)
    {
        dugum_t const k = komsu[i];
        uint8_t const sahip = rez_sahibi(REZ_KATMAN_YER, k);
        uint32_t puan;

        if (harita_tur(k) != HRT_KORIDOR)
        {
            continue;
        }
        if (k == d->dugum)
        {
            puan = 0U;
        }
        else
        {
            uint16_t const boy = yol_bul(d->dugum, k, ucan(r), NULL, &d->calisma, d->yol);

            if (boy == 0U)
            {
                continue;
            }
            puan = boy;
        }
        if ((sahip != REZ_BOS) && (sahip != r->id))
        {
            puan += YANASMA_DOLU_CEZA;
        }
        if (puan < en_iyi_puan)
        {
            en_iyi_puan = puan;
            en_iyi = k;
        }
    }
    return en_iyi;
}

/* GIT isleminin gidilecek hucresi: rampa icin ayrilan yuva, gecilemeyen
 * hedef icin yanasma yeri, digerlerinde hedefin kendisi. */
static dugum_t git_hedefi(davranis_t *d, const robot_t *r, const dv_op_t *op)
{
    dugum_t h;

    if (op->yer == DV_YER_RAMPA)
    {
        /* yuva ayrilana kadar rampa bolgesine (ilk rampa) */
        h = harita_rampa((d->dock_alindi != 0U) ? d->rampa : 0U);
    }
    else if (harita_gecilir(op->dugum, ucan(r)) != 0U)
    {
        h = op->dugum;
    }
    else
    {
        h = yanasma_sec(d, r, op->dugum);
    }
    return h;
}

/* Bulunulan hucreden git_hedef'e plan. engelli: baska robotlarin hucreleri
 * engel. 1: yol bulundu. */
static uint32_t planla(davranis_t *d, const robot_t *r, uint8_t engelli)
{
    uint8_t const *engel = NULL;

    if (engelli != 0U)
    {
        rez_engeller(r->id, d->katman, d->isaret);
        if (d->dugum < HRT_DUGUM_SAYISI)
        {
            d->isaret[d->dugum] = 0U;
        }
        engel = d->isaret;
    }
    d->yol_boyu = yol_bul(d->dugum, d->git_hedef, ucan(r), engel, &d->calisma, d->yol);
    d->yol_ind = 0U;
    d->parca_aktif = 0U;
    return (d->yol_boyu > 0U) ? 1U : 0U;
}

/* Bekleme zinciri (ben -> engelleyen -> onun bekledigi ...) bana donuyor mu?
 * Donuyorsa: dongude benden buyuk kimlik sayisi (0: en buyuk benim) ve
 * dongude beni bekleyen robot. Donmuyorsa DONGU_YOK. */
static uint32_t dongu_sirasi(const davranis_t *d, const robot_t *r, uint8_t *onceki)
{
    uint8_t x = d->engelleyen;
    uint8_t son = r->id;
    uint32_t buyuk = 0U;
    uint32_t sonuc = DONGU_YOK;
    uint32_t i;

    *onceki = REZ_BOS;
    for (i = 0U; i < HNG_AZAMI_ROBOT; i++)
    {
        if (x == REZ_BOS)
        {
            break;
        }
        if (x == r->id)
        {
            sonuc = buyuk;
            *onceki = son;
            break;
        }
        if (x > r->id)
        {
            buyuk++;
        }
        son = x;
        x = rez_bekledigi(x);
    }
    return sonuc;
}

/* Hucremi bekleyen ilk robot (yoksa REZ_BOS). */
static uint8_t beni_bekleyen(const robot_t *r)
{
    uint32_t k;
    uint8_t bekleyen = REZ_BOS;

    for (k = 0U; (k < HNG_AZAMI_ROBOT) && (bekleyen == REZ_BOS); k++)
    {
        uint8_t const id = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);

        if ((id != r->id) && (rez_bekledigi(id) == r->id))
        {
            bekleyen = id;
        }
    }
    return bekleyen;
}

/* Beni bekleyen robotun (bekleyen; REZ_BOS ise beni bekleyen ilk robot)
 * yolu uzerinde olmayan en yakin bos hucreye cekil.
 * 1: geri cekilme yolu kuruldu. */
static uint32_t geri_cekil(davranis_t *d, const robot_t *r, uint8_t bekleyen)
{
    uint32_t k;
    uint32_t kuruldu = 0U;

    if (bekleyen == REZ_BOS)
    {
        bekleyen = beni_bekleyen(r);
    }

    rez_engeller(r->id, d->katman, d->isaret);      /* 1 = YOL_ISARET_ENGEL */
    if (bekleyen != REZ_BOS)
    {
        dugum_t const bc = rez_konum(bekleyen);
        dugum_t const bh = rez_hedef(bekleyen);

        if ((bc < HRT_DUGUM_SAYISI) && (bh < HRT_DUGUM_SAYISI))
        {
            uint16_t const n = yol_bul(bc, bh, ucan(r), NULL, &d->calisma, d->yol);
            uint16_t i;

            for (i = 0U; i < n; i++)
            {
                d->isaret[d->yol[i]] |= YOL_ISARET_YASAK;
            }
        }
    }
    for (k = 0U; k < HRT_RAMPA_SAYISI; k++)
    {
        d->isaret[harita_rampa((uint8_t)k)] |= YOL_ISARET_YASAK;   /* rampa yuvasinda beklenmez */
    }
    if (d->dugum < HRT_DUGUM_SAYISI)
    {
        d->isaret[d->dugum] = (uint8_t)(d->isaret[d->dugum] & (uint8_t)(~YOL_ISARET_ENGEL));
    }
    d->yol_boyu = yol_en_yakin(d->dugum, ucan(r), d->isaret, &d->calisma, d->yol);
    d->yol_ind = 0U;
    d->parca_aktif = 0U;
    if (d->yol_boyu >= 2U)
    {
        d->geri_cekiliyor = 1U;
        d->sayac.geri_cekilme++;
        kuruldu = 1U;
    }
    return kuruldu;
}

/* Yol 2 s'dir tikali (dokuman: 2 s bekle, yeniden planla):
 *  0. bekleme bir donguyse sira kimlige gore: dongudeki en buyuk kimlik
 *     2 s'de, bir kucugu 4 s'de ... hamle yapar (en buyuk sikismissa sira
 *     digerine gecer; biri yol alinca bekleme zinciri kopar, digerleri
 *     hamle yapmaz). Sirasi gelmeyen asil yolunda bekler.
 *  1. baska robotlarin hucrelerinden kacan yeni yol varsa ona gec,
 *  2. yoksa ve bekleme bir donguyse geri cekil,
 *  3. dongu yoksa (zincirin basi calisiyor ya da duruyor) DV_GERI_CEKIL_MS
 *     sonra yine de yol ac,
 *  4. hicbiri olmazsa asil yolda beklemeye devam. */
static void tikanma_coz(davranis_t *d, robot_t *r)
{
    uint8_t onceki = REZ_BOS;
    uint32_t const sira = dongu_sirasi(d, r, &onceki);
    /* Dongude ayni anda iki robot hamle yaparsa (ikisi de ayni cevre yola
     * saparsa) yine karsilasirlar: sira gelmeyen bekler. */
    uint32_t const sira_bende = ((sira == DONGU_YOK) ||
                                 (d->git_ms >= (DV_YENIDEN_PLAN_MS * (sira + 1U)))) ? 1U : 0U;

    d->sayac.replan++;
    d->geri_cekiliyor = 0U;
    if (d->op_ind < d->op_sayisi)
    {
        /* Yanasma yeri baskasiyla doluysa digerine gec. */
        dugum_t const yeni = git_hedefi(d, r, &d->program[d->op_ind]);

        if (yeni != d->git_hedef)
        {
            d->git_hedef = yeni;
            rez_hedef_yaz(r->id, yeni);
            r->hedef_dugum = yeni;
        }
    }
    if (sira_bende == 0U)
    {
        (void)planla(d, r, 0U);
    }
    else if (planla(d, r, 1U) != 0U)
    {
        /* cevre yol */
    }
    else if (((sira != DONGU_YOK) || (d->git_ms >= DV_GERI_CEKIL_MS)) &&
             (geri_cekil(d, r, onceki) != 0U))
    {
        /* geri cekilme yolu kuruldu */
    }
    else
    {
        (void)planla(d, r, 0U);
    }
}

/* TRANSFER: once DockSem (sayan semafor), sonra rampa yuvasi. 1: ayrildi. */
static uint32_t rampa_ayir(davranis_t *d)
{
    if ((d->dock_alindi == 0U) && (kaynak_al(KAYNAK_RAMPA) != 0U))
    {
        d->rampa = env_rampa_ayir(d->is.urun);
        if (d->rampa == ENV_YOK)
        {
            kaynak_ver(KAYNAK_RAMPA);
        }
        else
        {
            d->dock_alindi = 1U;
        }
    }
    return d->dock_alindi;
}

/* Rampaya giden robot (yuvasi yok) yuvayi son DV_RAMPA_AYIR_HUCRE hucrede
 * ayirir; ayiramazsa rampa hucresine girmez, onunde bekler (YUKLEYICI
 * yukleyince yuva bosalir, en fazla birkac saniye). Dondurur: parcanin
 * alinabilecek son indeksi (yol_ind: bekle). */
static uint16_t rampa_kapisi(davranis_t *d, robot_t *r, const dv_op_t *op, uint16_t son)
{
    uint16_t sinir = son;

    if ((op->yer == DV_YER_RAMPA) && (d->dock_alindi == 0U))
    {
        uint32_t const kalan = (uint32_t)d->yol_boyu - 1U - (uint32_t)d->yol_ind;

        /* Yalnizca rampaya giden yolda (geri cekilme yolunda degil). */
        if ((d->geri_cekiliyor == 0U) && (d->yol_boyu > 0U) &&
            (harita_tur(d->yol[d->yol_boyu - 1U]) == HRT_RAMPA) &&
            (kalan <= DV_RAMPA_AYIR_HUCRE) && (rampa_ayir(d) != 0U))
        {
            d->git_hedef = harita_rampa(d->rampa);
            rez_hedef_yaz(r->id, d->git_hedef);
            r->hedef_dugum = d->git_hedef;
            (void)planla(d, r, 0U);
            sinir = duz_parca_sonu(d, d->yol_ind);
        }
        else
        {
            uint16_t i;

            for (i = (uint16_t)(d->yol_ind + 1U); i <= son; i++)
            {
                if (harita_tur(d->yol[i]) == HRT_RAMPA)
                {
                    sinir = (uint16_t)(i - 1U);
                    break;
                }
            }
        }
    }
    return sinir;
}

/* GIT islemi. 1: hedefe varildi. *sonuc: basarisizlikta IS_SONUC_*. */
static uint32_t git_yurut(davranis_t *d, robot_t *r, const dv_op_t *op, uint16_t etkin,
                          uint32_t dt_ms, uint8_t *sonuc)
{
    dv_tip_t const t = davranis_tip(r->type);
    uint32_t varildi = 0U;

    if (d->op_basladi == 0U)
    {
        d->op_basladi = 1U;
        d->git_hedef = git_hedefi(d, r, op);
        d->geri_cekiliyor = 0U;
        d->mola_ms = 0U;
        d->bekleme_ms = 0U;
        d->git_ms = 0U;
        rez_hedef_yaz(r->id, d->git_hedef);
        r->hedef_dugum = d->git_hedef;
        if (planla(d, r, 0U) == 0U)
        {
            *sonuc = IS_SONUC_YOL_YOK;      /* hedef haritada ulasilmaz */
        }
    }

    if (*sonuc != SONUC_YOK)
    {
        /* basarisiz */
    }
    else if (d->mola_ms > 0U)
    {
        /* geri cekildikten sonra rastgele bekle, sonra asil hedefe planla */
        hiz_sifirla(r);
        d->mola_ms = (d->mola_ms > dt_ms) ? (d->mola_ms - dt_ms) : 0U;
        if (d->mola_ms == 0U)
        {
            (void)planla(d, r, 0U);
        }
    }
    else if (d->yol_boyu == 0U)
    {
        hiz_sifirla(r);
        d->git_ms += dt_ms;
        (void)planla(d, r, 0U);
    }
    else if ((d->parca_aktif == 0U) && (((uint32_t)d->yol_ind + 1U) >= (uint32_t)d->yol_boyu))
    {
        /* Varis hucre merkezinde: son hucreye girmek yetmez, parca biter
         * (yoksa robot tam hizdan tek adimda durur ve sonraki hareket
         * merkez disindan, capraz baslar). */
        hiz_sifirla(r);
        if (d->geri_cekiliyor != 0U)
        {
            d->geri_cekiliyor = 0U;
            d->mola_ms = MOLA_ASGARI_MS + rastgele(&d->rng, MOLA_ARALIK_MS);
        }
        else
        {
            rez_bekleme_sil(r->id);
            varildi = 1U;
        }
    }
    else if ((((etkin & HNG_CAP_MOVE) == 0U) || (r->battery_pct == 0U)) && (d->parca_aktif == 0U))
    {
        /* MOVE geri alindi (F5: SIZINTI / BAKIM / CAPS_OVERRIDE) ya da
         * batarya bitti: hucre merkezinde bekle */
        hiz_sifirla(r);
    }
    else
    {
        /* Parca suruyorsa MOVE'suz robot a_max ile yavaslayarak durur
         * (asagida v_max 0); parca yarim kalir, MOVE gelince surer. */
        uint32_t const v_max = (((etkin & HNG_CAP_MOVE) == 0U) || (r->battery_pct == 0U)) ? 0U : t.v_yatay;

        uint16_t const son = (d->parca_aktif == 0U) ?
                             rampa_kapisi(d, r, op, duz_parca_sonu(d, d->yol_ind)) : 0U;

        if ((d->parca_aktif == 0U) && (son <= d->yol_ind))
        {
            /* Rampa yuvasi bekleniyor: robot bir robotu degil semaforu
             * bekler (bekleme zincirinde yer almaz). Rampanin onu dar
             * olabilir: hucremi bekleyen biri varsa (rampadan cikan robot)
             * 2 s sonra yolundan cekilirim, yoksa o cikamaz, yuvayi tutan
             * robot da rampaya giremez (yuva hic bosalmaz). */
            hiz_sifirla(r);
            rez_bekleme_sil(r->id);
            d->engelleyen = REZ_BOS;
            if (d->geri_cekiliyor != 0U)
            {
                d->geri_cekiliyor = 0U; /* geri cekilme yolu rampadan geciyordu */
                (void)planla(d, r, 0U);
            }
            else if (beni_bekleyen(r) == REZ_BOS)
            {
                d->bekleme_ms = 0U;
            }
            else
            {
                d->bekleme_ms += dt_ms;
                if (d->bekleme_ms >= DV_YENIDEN_PLAN_MS)
                {
                    d->bekleme_ms = 0U;
                    (void)geri_cekil(d, r, REZ_BOS);
                }
            }
        }
        else if (d->parca_aktif == 0U)
        {
            uint8_t engelleyen = REZ_BOS;
            uint16_t const n = rez_yol_al(r->id, d->katman, d->yol, d->yol_ind, son, &engelleyen);

            if (n == 0U)
            {
                d->engelleyen = engelleyen;
                hiz_sifirla(r);
                d->bekleme_ms += dt_ms;
                d->git_ms += dt_ms;
                if (d->mod == DV_MOD_TAHLIYE)
                {
                    d->tahliye_bekleme_ms += dt_ms;
                    if (d->tahliye_bekleme_ms >= DV_TAHLIYE_BEKLEME_MS)
                    {
                        *sonuc = IS_SONUC_YOL_YOK;  /* kapi dolu: oldugu yerde bekler */
                    }
                }
                if (*sonuc != SONUC_YOK)
                {
                    /* tahliye bitti */
                }
                else if (d->bekleme_ms >= DV_YENIDEN_PLAN_MS)
                {
                    d->bekleme_ms = 0U;
                    tikanma_coz(d, r);
                }
            }
            else
            {
                pos_t hedef = harita_merkez(d->yol[d->yol_ind + n]);

                d->parca_son = (uint16_t)(d->yol_ind + n);
                d->parca_aktif = 1U;
                d->bekleme_ms = 0U;
                d->git_ms = 0U;
                hedef.z_mm = r->pos.z_mm;
                kin_parca_baslat(&d->parca, r->pos, hedef);
            }
        }

        if (d->parca_aktif != 0U)
        {
            uint32_t const sona = parca_sur(d, r, v_max, dt_ms);
            dugum_t const simdi = (sona != 0U) ? d->yol[d->parca_son] : harita_konumdan(r->pos);
            uint16_t i;

            /* Gecilen hucreleri birak: robotun merkezi yeni hucreye girdi. */
            for (i = (uint16_t)(d->yol_ind + 1U); i <= d->parca_son; i++)
            {
                if (d->yol[i] == simdi)
                {
                    uint16_t k;

                    for (k = d->yol_ind; k < i; k++)
                    {
                        rez_birak(r->id, d->katman, d->yol[k]);
                    }
                    d->yol_ind = i;
                    konum_guncelle(d, r, simdi);
                    tara(d, r, etkin);
                    break;
                }
            }
            if (sona != 0U)
            {
                d->parca_aktif = 0U;
            }
        }
    }

    /* Urun alinmadan once sonsuz beklenmez; alindiktan sonra is birakilmaz. */
    if ((varildi == 0U) && (*sonuc == SONUC_YOK) && (d->git_ms >= DV_YOL_ZAMAN_ASIMI_MS) &&
        (d->urun_alindi == 0U))
    {
        *sonuc = IS_SONUC_YOL_YOK;
    }
    if ((varildi != 0U) || (*sonuc != SONUC_YOK))
    {
        r->hedef_dugum = 0xFFFFU;
    }
    return varildi;
}

/* ---- Islemler ---------------------------------------------------------- */

static uint32_t z_yurut(davranis_t *d, robot_t *r, int32_t z, uint32_t dt_ms)
{
    dv_tip_t const t = davranis_tip(r->type);

    if (d->op_basladi == 0U)
    {
        pos_t hedef = r->pos;

        hedef.z_mm = (z > t.z_azami) ? t.z_azami : ((z < 0) ? 0 : z);
        kin_parca_baslat(&d->parca, r->pos, hedef);
        d->op_basladi = 1U;
    }
    return parca_sur(d, r, t.v_dikey, dt_ms);
}

/* Drone kalkis/inis: hedef katmanda bulundugu hucreyi alir, z'yi degistirir,
 * eski katmandaki hucreyi birakir. */
static uint32_t katman_degistir(davranis_t *d, robot_t *r, uint8_t yeni_katman, uint32_t dt_ms)
{
    uint32_t bitti = 0U;

    if (d->katman == yeni_katman)
    {
        bitti = 1U;
    }
    else if ((d->op_basladi == 0U) && (rez_al(r->id, yeni_katman, d->dugum) == 0U))
    {
        hiz_sifirla(r);         /* hedef katmanda hucre dolu: bekle */
    }
    else if (z_yurut(d, r, (yeni_katman == REZ_KATMAN_HAVA) ? DV_UCUS_Z_MM : 0, dt_ms) != 0U)
    {
        rez_birak(r->id, d->katman, d->dugum);
        d->katman = yeni_katman;
        bitti = 1U;
    }
    else
    {
        /* z degisiyor */
    }
    return bitti;
}

static uint32_t al_yurut(davranis_t *d, robot_t *r, const dv_op_t *op, uint8_t *sonuc)
{
    uint32_t bitti = 0U;

    if (env_al(d->is.urun, r->id, op->dugum) != 0U)
    {
        d->urun_alindi = 1U;
        r->pkg_id = d->is.urun;
        move_gonder(d, r, BUS_MOVE_AL, op->dugum);
        bitti = 1U;
    }
    else
    {
        d->deneme++;
        if (d->deneme >= DENEME_AZAMI)
        {
            *sonuc = IS_SONUC_URUN_YOK;
        }
    }
    return bitti;
}

static uint32_t birak_yurut(davranis_t *d, robot_t *r, const dv_op_t *op)
{
    uint32_t tamam;

    switch (op->yer)
    {
    case DV_YER_RAF:     tamam = env_birak_raf(d->is.urun, r->id, op->dugum); break;
    case DV_YER_KONTROL: tamam = env_birak_kontrol(d->is.urun, r->id); break;
    case DV_YER_RAMPA:   tamam = env_birak_rampa(d->is.urun, r->id); break;
    default:             tamam = env_birak_iade(d->is.urun, r->id); break;
    }

    if (tamam != 0U)
    {
        d->urun_alindi = 0U;
        r->pkg_id = 0U;
        move_gonder(d, r, BUS_MOVE_BIRAK,
                    (op->yer == DV_YER_RAMPA) ? harita_rampa(d->rampa) : op->dugum);
        if (op->yer == DV_YER_IADE)
        {
            env_gonder(d, r, d->is.urun, BUS_ENV_IADE, op->dugum);
        }
        if (op->yer == DV_YER_RAMPA)
        {
            d->dock_alindi = 0U;    /* DockSem'i YUKLEYICI geri verir */
        }
    }
    else
    {
        /* Urun robotta: is birakilmaz, tekrar denenir (kilit zaman asimi). */
        if (d->deneme == 0U)
        {
            d->sayac.hata++;
        }
        d->deneme = (d->deneme < 0xFFU) ? (uint8_t)(d->deneme + 1U) : d->deneme;
    }
    return tamam;
}

static uint32_t kontrol_yurut(davranis_t *d, const robot_t *r, uint8_t *sonuc)
{
    uint32_t bitti = 0U;
    uint32_t const k = env_kontrol(d->is.urun);

    if (k <= 1U)
    {
        d->is_sonuc = (k == 1U) ? IS_SONUC_HASARLI : IS_SONUC_TAMAM;
        if (k == 1U)
        {
            env_gonder(d, r, d->is.urun, BUS_ENV_KONTROL_BOZUK, harita_kontrol());
        }
        bitti = 1U;
    }
    else
    {
        d->deneme++;
        if (d->deneme >= DENEME_AZAMI)
        {
            *sonuc = IS_SONUC_URUN_YOK;
        }
    }
    return bitti;
}

static uint32_t sevk_yurut(davranis_t *d, const robot_t *r, const dv_op_t *op, uint8_t *sonuc)
{
    uint32_t bitti = 0U;
    uint8_t const kargo = env_sevk(d->is.urun, d->is.km);

    if (kargo != KARGO_YOK)
    {
        kaynak_ver(KAYNAK_RAMPA);
        env_gonder(d, r, d->is.urun,
                   (kargo == KARGO_ARDA) ? BUS_ENV_SEVK_ARDA : BUS_ENV_SEVK_BASKA, op->dugum);
        bitti = 1U;
    }
    else
    {
        d->deneme++;
        if (d->deneme >= DENEME_AZAMI)
        {
            *sonuc = IS_SONUC_URUN_YOK;
        }
    }
    return bitti;
}

static uint32_t sarj_yurut(davranis_t *d, robot_t *r, uint32_t dt_ms)
{
    uint32_t bitti = 0U;
    uint32_t tur;

    hiz_sifirla(r);
    d->sure_ms += dt_ms;
    for (tur = 0U; (tur < 100U) && (d->sure_ms >= DV_SARJ_MS_YUZDE) && (r->battery_pct < 100U); tur++)
    {
        d->sure_ms -= DV_SARJ_MS_YUZDE;
        r->battery_pct++;
    }
    if (r->battery_pct >= 100U)
    {
        if (d->sarj_alindi != 0U)
        {
            kaynak_ver((kaynak_id_t)(KAYNAK_SARJ_A + d->sarj_depo));
            d->sarj_alindi = 0U;
        }
        bitti = 1U;
    }
    return bitti;
}

/* Aktif islemi bir adim yurutur. 1: islem bitti. */
static uint32_t op_yurut(davranis_t *d, robot_t *r, const dv_op_t *op, uint16_t etkin,
                         uint32_t dt_ms, uint8_t *sonuc)
{
    uint32_t bitti = 0U;

    switch (op->tur)
    {
    case DV_OP_GIT:
        bitti = git_yurut(d, r, op, etkin, dt_ms, sonuc);
        break;
    case DV_OP_Z:
        bitti = z_yurut(d, r, op->deger, dt_ms);
        break;
    case DV_OP_KALK:
        bitti = katman_degistir(d, r, REZ_KATMAN_HAVA, dt_ms);
        break;
    case DV_OP_IN:
        bitti = katman_degistir(d, r, REZ_KATMAN_YER, dt_ms);
        break;
    case DV_OP_AL:
        hiz_sifirla(r);
        bitti = al_yurut(d, r, op, sonuc);
        break;
    case DV_OP_BIRAK:
        hiz_sifirla(r);
        bitti = birak_yurut(d, r, op);
        break;
    case DV_OP_KONTROL:
        bitti = kontrol_yurut(d, r, sonuc);
        break;
    case DV_OP_SEVK:
        bitti = sevk_yurut(d, r, op, sonuc);
        break;
    case DV_OP_SARJ:
        bitti = sarj_yurut(d, r, dt_ms);
        break;
    default:    /* DV_OP_BEKLE */
        hiz_sifirla(r);
        d->sure_ms += dt_ms;
        if (d->sure_ms >= (uint32_t)op->deger)
        {
            bitti = 1U;
        }
        break;
    }
    return bitti;
}

/* ---- Modlar ------------------------------------------------------------ */

static void is_sonlandir(davranis_t *d, robot_t *r)
{
    uint8_t const sonuc = d->is_sonuc;

    if ((sonuc != IS_SONUC_TAMAM) && (sonuc != IS_SONUC_HASARLI) && (d->dock_alindi != 0U))
    {
        /* TRANSFER urunu rampaya birakamadan bitti: yuva ve DockSem geri */
        env_rampa_birak(d->is.urun);
        kaynak_ver(KAYNAK_RAMPA);
        d->dock_alindi = 0U;
    }

    if ((is_bitir(d->is.is_id, d->is.epoch, r->id, sonuc) != 0U) ||
        (d->bitis_bekliyor >= DENEME_AZAMI))
    {
        done_gonder(d, r, sonuc);
        if ((sonuc == IS_SONUC_TAMAM) || (sonuc == IS_SONUC_HASARLI))
        {
            d->sayac.biten_is++;
        }
        else
        {
            d->sayac.basarisiz_is++;
        }
        d->is_var = 0U;
        d->bitis_bekliyor = 0U;
        r->job_id = 0U;
        program_temizle(d, DV_MOD_BOS);
        d->bos_ms = 0U;
    }
    else
    {
        d->bitis_bekliyor++;     /* kilit alinamadi: sonraki adimda tekrar */
    }
}

/* Bulunulan hucre disindaki rezervasyonlar (yol, onceden alinan hedef);
 * iki katmanda da (havadaki drone yerde park yeri ayirmis olabilir). */
static void fazla_rezervasyonu_birak(const davranis_t *d, const robot_t *r)
{
    rez_robotu_birak(r->id, REZ_KATMAN_YER,
                     (d->katman == REZ_KATMAN_YER) ? d->dugum : (dugum_t)HRT_YOK);
    rez_robotu_birak(r->id, REZ_KATMAN_HAVA,
                     (d->katman == REZ_KATMAN_HAVA) ? d->dugum : (dugum_t)HRT_YOK);
}

/* Program yarida kesildi (basarisiz islem ya da zaman asimi). */
static void program_iptal(davranis_t *d, robot_t *r, uint8_t sonuc)
{
    fazla_rezervasyonu_birak(d, r);
    rez_bekleme_sil(r->id);
    hiz_sifirla(r);
    r->hedef_dugum = 0xFFFFU;

    if (d->mod == DV_MOD_IS)
    {
        d->is_sonuc = sonuc;
        is_sonlandir(d, r);
    }
    else
    {
        if (d->mod == DV_MOD_TAHLIYE)
        {
            d->tahliye_bitti = 1U;      /* kapiya yol yok: oldugu yerde bekler */
        }
        if ((d->mod == DV_MOD_SARJ) && (d->sarj_alindi != 0U))
        {
            kaynak_ver((kaynak_id_t)(KAYNAK_SARJ_A + d->sarj_depo));
            d->sarj_alindi = 0U;
        }
        program_temizle(d, DV_MOD_BOS);
        d->bos_ms = 0U;
    }
}

/* Is birakilabilir mi: hucre merkezinde (parca yok), yer robotunda catal
 * asagida; is programinda GIT arasinda ya da islem baslamadan once (Z, AL
 * yarida kesilmez). Program kurulmadiysa (park yolunda bekleyen is) parca
 * bitince. */
static uint32_t guvenli_nokta(const davranis_t *d, const robot_t *r)
{
    uint32_t guvenli = 0U;

    if ((d->parca_aktif == 0U) && ((ucan(r) != 0U) || (r->pos.z_mm == 0)))
    {
        if ((d->mod == DV_MOD_IS) && (d->op_ind < d->op_sayisi))
        {
            guvenli = ((d->op_basladi == 0U) || (d->program[d->op_ind].tur == DV_OP_GIT)) ? 1U : 0U;
        }
        else
        {
            guvenli = 1U;
        }
    }
    return guvenli;
}

/* Is askiya alindi: urun alinmamis, DockSem tutulmuyor. Robot yol
 * rezervasyonlarini birakir ve bos kalir (park yolundaysa parka devam). */
static void askiya_birak(davranis_t *d, robot_t *r)
{
    done_gonder(d, r, IS_SONUC_ASKIYA);     /* bilgi (5002 aynasi) */
    d->is_var = 0U;
    d->is_bekliyor = 0U;
    d->bitis_bekliyor = 0U;
    r->job_id = 0U;
    if (d->mod != DV_MOD_PARK)
    {
        fazla_rezervasyonu_birak(d, r);
        rez_bekleme_sil(r->id);
        hiz_sifirla(r);
        r->hedef_dugum = 0xFFFFU;
        r->state = HNG_RDURUM_IDLE;
        program_temizle(d, DV_MOD_BOS);
        d->bos_ms = 0U;     /* hemen parka gitmesin: yeni is gelecek */
    }
}

static void askiya_denetle(davranis_t *d, robot_t *r)
{
    if ((d->is_var == 0U) || (d->bitis_bekliyor != 0U))
    {
        d->askiya_istendi = 0U;     /* is yok ya da bitiyor: eski tetik */
    }
    else if ((d->urun_alindi != 0U) || (d->dock_alindi != 0U))
    {
        (void)is_askiya_reddet(d->is.is_id, d->is.epoch, r->id);
        d->askiya_istendi = 0U;
        d->sayac.askiya_red++;
    }
    else if (guvenli_nokta(d, r) != 0U)
    {
        if (is_askiya_al(d->is.is_id, d->is.epoch, r->id, d->op_ind) != 0U)
        {
            askiya_birak(d, r);
            d->sayac.askiya++;
        }
        d->askiya_istendi = 0U;
    }
    else
    {
        /* parca suruyor: hucre merkezinde yeniden bakilir */
    }
}

/* ---- Depo modlari (F5) -------------------------------------------------- */

static uint32_t yangin_var(const davranis_t *d)
{
    uint32_t var = 0U;
    uint32_t i;

    for (i = 0U; i < HNG_DEPO_SAYISI; i++)
    {
        if (d->depo_modu[i] == HNG_MOD_YANGIN)
        {
            var = 1U;
        }
    }
    return var;
}

/* Bulundugu depo YANGIN'da olan, hareket edebilen tasiyici. */
static uint32_t yangin_tasiyicisi(const davranis_t *d, const robot_t *r)
{
    uint8_t const depo = harita_depo(d->dugum);

    return ((depo < HNG_DEPO_SAYISI) && (d->depo_modu[depo] == HNG_MOD_YANGIN) &&
            ((r->caps & HNG_CAP_CARRY) != 0U) && (davranis_sabit(r->type) == 0U)) ? 1U : 0U;
}

/* Hucre merkezinde, yer robotunda catal asagida, drone yerde. */
static uint32_t duragan(const davranis_t *d, const robot_t *r)
{
    return ((d->parca_aktif == 0U) && (r->pos.z_mm == 0)) ? 1U : 0U;
}

static void tahliye_baslat(davranis_t *d, robot_t *r)
{
    fazla_rezervasyonu_birak(d, r);
    rez_bekleme_sil(r->id);
    if ((d->mod == DV_MOD_SARJ) && (d->sarj_alindi != 0U))
    {
        kaynak_ver((kaynak_id_t)(KAYNAK_SARJ_A + d->sarj_depo));
        d->sarj_alindi = 0U;
    }
    program_temizle(d, DV_MOD_TAHLIYE);
    git_ekle(d, r, harita_giris(), 1U);
    d->tahliye_bekleme_ms = 0U;
    d->sayac.tahliye++;
}

/* Her adimin basinda. 1: bu adim baska bir sey yapilmasin (bekle). */
static uint32_t mod_denetle(davranis_t *d, robot_t *r, uint16_t etkin)
{
    uint32_t const yangin = yangin_tasiyicisi(d, r);
    uint32_t bekle = 0U;

    if ((d->is_var != 0U) && (d->mod == DV_MOD_IS) && (d->bitis_bekliyor == 0U))
    {
        uint32_t const yapamaz = ((etkin & d->is.req_caps) != d->is.req_caps) ? 1U : 0U;

        if ((yangin != 0U) && (d->urun_alindi != 0U) && (duragan(d, r) != 0U) &&
            ((d->op_basladi == 0U) || (d->program[d->op_ind].tur == DV_OP_GIT)))
        {
            /* YANGIN: urunu bulundugu hucreye birak, isi kes. */
            if (env_yere_birak(d->is.urun, r->id, d->dugum) != 0U)
            {
                d->urun_alindi = 0U;
                r->pkg_id = 0U;
                move_gonder(d, r, BUS_MOVE_BIRAK, d->dugum);
                d->sayac.yere_birakma++;
                d->sayac.mod_kesti++;
                program_iptal(d, r, IS_SONUC_MOD);
            }
        }
        else if (((yapamaz != 0U) || (yangin != 0U)) && (d->urun_alindi == 0U) &&
                 (d->dock_alindi == 0U) && (guvenli_nokta(d, r) != 0U))
        {
            d->sayac.mod_kesti++;
            program_iptal(d, r, IS_SONUC_MOD);
        }
        else
        {
            /* urun robotta (YANGIN degil) ya da guvenli nokta bekleniyor */
        }
    }

    if ((yangin != 0U) && (d->is_var == 0U) && (d->mod != DV_MOD_TAHLIYE) &&
        (d->tahliye_bitti == 0U) && (duragan(d, r) != 0U) &&
        ((d->mod == DV_MOD_BOS) || (d->op_basladi == 0U) ||
         (d->program[d->op_ind].tur == DV_OP_GIT)))
    {
        tahliye_baslat(d, r);
    }

    if (yangin_var(d) == 0U)
    {
        d->tahliye_bitti = 0U;
        if ((d->mod == DV_MOD_TAHLIYE) && (duragan(d, r) != 0U))
        {
            fazla_rezervasyonu_birak(d, r);
            rez_bekleme_sil(r->id);
            program_temizle(d, DV_MOD_BOS);
            d->bos_ms = 0U;
        }
    }
    else if ((d->tahliye_bitti != 0U) && (d->mod == DV_MOD_BOS))
    {
        /* tahliye noktasinda (ya da ulasilamadiysa oldugu yerde) bekler */
        hiz_sifirla(r);
        r->state = HNG_RDURUM_IDLE;
        r->hedef_dugum = 0xFFFFU;
        bekle = 1U;
    }
    else
    {
        /* tahliye suruyor ya da robot etkilenmiyor */
    }
    return bekle;
}

static uint32_t park_baslat(davranis_t *d, const robot_t *r)
{
    uint8_t const adet = harita_park_sayisi();
    uint32_t tur;
    uint32_t basladi = 0U;

    /* En yakin bos park yeri; baskasi araya girerse sonraki. */
    for (tur = 0U; (tur < adet) && (basladi == 0U); tur++)
    {
        dugum_t en_iyi = (dugum_t)HRT_YOK;
        int32_t en_iyi_u = 0x7FFFFFFF;
        uint8_t i;

        for (i = 0U; i < adet; i++)
        {
            dugum_t const p = harita_park(i);

            if (rez_sahibi(REZ_KATMAN_YER, p) == REZ_BOS)
            {
                int32_t const u = harita_uzaklik_mm(d->dugum, p);

                if (u < en_iyi_u)
                {
                    en_iyi_u = u;
                    en_iyi = p;
                }
            }
        }
        if (en_iyi == (dugum_t)HRT_YOK)
        {
            break;
        }
        if (rez_al(r->id, REZ_KATMAN_YER, en_iyi) != 0U)
        {
            program_temizle(d, DV_MOD_PARK);
            git_ekle(d, r, en_iyi, 1U);
            basladi = 1U;
        }
    }
    return basladi;
}

static uint32_t sarj_baslat(davranis_t *d, const robot_t *r)
{
    uint8_t const simdiki = harita_depo(d->dugum);
    uint8_t const bas = (simdiki < HNG_DEPO_SAYISI) ? simdiki : HNG_DEPO_A;
    uint32_t mesafe;
    uint32_t basladi = 0U;

    /* Once bulunulan depo, sonra yakindan uzaga. */
    for (mesafe = 0U; (mesafe < HNG_DEPO_SAYISI) && (basladi == 0U); mesafe++)
    {
        uint32_t yon;

        for (yon = 0U; (yon < 2U) && (basladi == 0U); yon++)
        {
            int32_t const depo = (yon == 0U) ? ((int32_t)bas - (int32_t)mesafe) :
                                               ((int32_t)bas + (int32_t)mesafe);

            if ((depo < 0) || (depo >= (int32_t)HNG_DEPO_SAYISI) || ((mesafe == 0U) && (yon == 1U)))
            {
                continue;
            }
            if (kaynak_al((kaynak_id_t)((uint32_t)KAYNAK_SARJ_A + (uint32_t)depo)) != 0U)
            {
                uint8_t i;

                for (i = 0U; (i < HRT_SARJ_DEPO_BASINA) && (basladi == 0U); i++)
                {
                    dugum_t const s = harita_sarj((uint8_t)depo, i);

                    if (rez_al(r->id, REZ_KATMAN_YER, s) != 0U)
                    {
                        program_temizle(d, DV_MOD_SARJ);
                        git_ekle(d, r, s, 1U);
                        op_ekle(d, DV_OP_SARJ, HNG_RDURUM_CHARGING, s, 0, 0U);
                        d->sarj_alindi = 1U;
                        d->sarj_depo = (uint8_t)depo;
                        d->sayac.sarj++;
                        basladi = 1U;
                    }
                }
                if (basladi == 0U)
                {
                    kaynak_ver((kaynak_id_t)((uint32_t)KAYNAK_SARJ_A + (uint32_t)depo));
                }
            }
        }
    }
    return basladi;
}

static void bos_adim(davranis_t *d, robot_t *r, uint32_t dt_ms)
{
    hiz_sifirla(r);
    r->state = HNG_RDURUM_IDLE;
    r->hedef_dugum = 0xFFFFU;

    if (davranis_sabit(r->type) == 0U)
    {
        d->bos_ms += dt_ms;
        if (d->bos_ms >= DV_PARK_BEKLEME_MS)
        {
            if (r->battery_pct < DV_SARJ_ESIGI)
            {
                if (sarj_baslat(d, r) == 0U)
                {
                    d->bos_ms = 0U;     /* istasyon yok: 1 s sonra tekrar */
                }
            }
            else if ((d->katman != REZ_KATMAN_YER) || (harita_tur(d->dugum) != HRT_PARK))
            {
                if (park_baslat(d, r) == 0U)
                {
                    d->bos_ms = 0U;
                }
            }
            else
            {
                /* park yerinde bekliyor */
            }
        }
    }
}

/* ---- Genel arayuz ------------------------------------------------------- */

void davranis_baslat(davranis_t *d, robot_t *r, uint32_t tohum)
{
    if ((d != NULL) && (r != NULL))
    {
        (void)memset(d, 0, sizeof(*d));
        /* Robot basina farkli dizi: tohum ve kimlik karistirilir. */
        d->rng = tohum ^ ((uint32_t)r->id * 0x9E3779B1U);
        if (d->rng == 0U)
        {
            d->rng = XORSHIFT_SIFIR_YERINE;
        }
        d->mod = DV_MOD_BOS;
        d->katman = ((ucan(r) != 0U) && (r->pos.z_mm > 0)) ? REZ_KATMAN_HAVA : REZ_KATMAN_YER;
        d->son_taranan = (dugum_t)HRT_YOK;
        d->git_hedef = (dugum_t)HRT_YOK;
        d->rampa = ENV_YOK;
        /* Robotlar ayni anda parka kalkmasin. */
        d->bos_ms = rastgele(&d->rng, DV_PARK_BEKLEME_MS);

        rez_robotu_birak(r->id, REZ_KATMAN_YER, (dugum_t)HRT_YOK);
        rez_robotu_birak(r->id, REZ_KATMAN_HAVA, (dugum_t)HRT_YOK);
        rez_bekleme_sil(r->id);
        rez_hedef_yaz(r->id, (dugum_t)HRT_YOK);
        konum_guncelle(d, r, harita_konumdan(r->pos));
        if ((davranis_sabit(r->type) == 0U) && (d->dugum < HRT_DUGUM_SAYISI))
        {
            (void)rez_al(r->id, d->katman, d->dugum);
        }
        r->job_id = 0U;
        r->job_epoch = 0U;
        r->pkg_id = 0U;
        r->hedef_dugum = 0xFFFFU;
        hiz_sifirla(r);
    }
}

void davranis_mesaj(davranis_t *d, robot_t *r, uint16_t etkin_yetenek, const bus_mesaj_t *m)
{
    bus_gorev_t g;

    if ((d != NULL) && (r != NULL) && (bus_gorev_coz(m, &g) != 0U))
    {
        uint8_t neden = 0U;

        if ((d->is_var != 0U) && (g.is_id == d->is.is_id))
        {
            if (g.epoch == d->is.epoch)
            {
                ack_gonder(d, r, &g, 1U, 0U);   /* tekrar gonderim: yine kabul */
            }
            return;
        }

        if ((r->state == HNG_RDURUM_FAULT) || (r->state == HNG_RDURUM_STOPPED) ||
            (d->is_var != 0U) || (d->mod == DV_MOD_SARJ) || (d->mod == DV_MOD_TAHLIYE) ||
            (d->tahliye_bitti != 0U))
        {
            neden = IS_SONUC_MESGUL;
        }
        else if ((etkin_yetenek & g.req_caps) != g.req_caps)
        {
            neden = IS_SONUC_YETENEK;
        }
        else if ((g.tur == IS_TUR_INSPECT) && (d->dugum != harita_kontrol()))
        {
            neden = IS_SONUC_YETENEK;
        }
        else if ((g.tur == IS_TUR_LOAD) && (d->dugum != (dugum_t)g.hedef))
        {
            neden = IS_SONUC_YETENEK;
        }
        else if ((davranis_sabit(r->type) == 0U) && (r->battery_pct < DV_DUSUK_BATARYA))
        {
            neden = IS_SONUC_MESGUL;
        }
        else
        {
            /* kabul edilebilir */
        }

        if (neden != 0U)
        {
            (void)is_reddet(g.is_id, g.epoch, r->id, neden);
            ack_gonder(d, r, &g, 0U, neden);
            d->sayac.red++;
        }
        else if (is_kabul(g.is_id, g.epoch, r->id) == 0U)
        {
            /* Atama artik gecerli degil (epoch eskidi): sessizce birak. */
        }
        else
        {
            d->is = g;
            d->is_var = 1U;
            d->rampa = ENV_YOK;
            d->is_sonuc = IS_SONUC_TAMAM;
            d->urun_alindi = 0U;
            d->bitis_bekliyor = 0U;
            r->job_id = g.is_id;
            r->job_epoch = g.epoch;
            ack_gonder(d, r, &g, 1U, 0U);
            if (d->mod == DV_MOD_PARK)
            {
                d->is_bekliyor = 1U;    /* parca bitince park birakilir */
            }
            else
            {
                program_kur_is(d, r);
            }
        }
    }
}

void davranis_depo_modlari(davranis_t *d, const uint8_t modlar[HNG_DEPO_SAYISI])
{
    uint32_t i;

    for (i = 0U; (i < HNG_DEPO_SAYISI) && (d != NULL) && (modlar != NULL); i++)
    {
        d->depo_modu[i] = modlar[i];
    }
}

void davranis_askiya_iste(davranis_t *d)
{
    if (d != NULL)
    {
        d->askiya_istendi = 1U;
    }
}

void davranis_adim(davranis_t *d, robot_t *r, uint16_t etkin_yetenek,
                   uint32_t hareket_izni, uint32_t dt_ms)
{
    if ((d == NULL) || (r == NULL))
    {
        return;
    }

    if (r->state == HNG_RDURUM_FAULT)
    {
        /* Arizali robot hareket etmez (F5: ariza modeli). */
        kin_durdur(&d->parca);
        hiz_sifirla(r);
    }
    else if (hareket_izni == 0U)
    {
        kin_durdur(&d->parca);
        hiz_sifirla(r);
        r->state = HNG_RDURUM_STOPPED;
    }
    else if (d->bitis_bekliyor != 0U)
    {
        is_sonlandir(d, r);
    }
    else
    {
        if (d->askiya_istendi != 0U)
        {
            askiya_denetle(d, r);
        }

        if (mod_denetle(d, r, etkin_yetenek) != 0U)
        {
            return;     /* F5: YANGIN tahliyesi bitti, bekliyor */
        }

        if ((d->mod == DV_MOD_PARK) && (d->is_bekliyor != 0U) && (d->parca_aktif == 0U) &&
            ((d->op_basladi == 0U) || (d->program[d->op_ind].tur == DV_OP_GIT)))
        {
            /* Park yarida birakilir: hucre merkezindeyiz. */
            fazla_rezervasyonu_birak(d, r);
            d->is_bekliyor = 0U;
            program_kur_is(d, r);
        }

        if ((d->mod == DV_MOD_BOS) && (d->is_var != 0U))
        {
            /* Park/sarj programi bitti ya da kesildi, kabul edilmis is var. */
            fazla_rezervasyonu_birak(d, r);
            d->is_bekliyor = 0U;
            program_kur_is(d, r);
        }

        if (d->mod == DV_MOD_BOS)
        {
            bos_adim(d, r, dt_ms);
        }
        else if (d->op_ind < d->op_sayisi)
        {
            dv_op_t const *op = &d->program[d->op_ind];
            uint8_t sonuc = SONUC_YOK;

            r->state = op->durum;
            if (op_yurut(d, r, op, etkin_yetenek, dt_ms, &sonuc) != 0U)
            {
                if (d->mod == DV_MOD_IS)
                {
                    progress_gonder(d, r, op);
                    (void)is_ilerleme(d->is.is_id, d->is.epoch, r->id, (uint16_t)(d->op_ind + 1U));
                }
                d->op_ind++;
                d->op_basladi = 0U;
                d->sure_ms = 0U;
                d->deneme = 0U;
                if (d->op_ind >= d->op_sayisi)
                {
                    if (d->mod == DV_MOD_IS)
                    {
                        is_sonlandir(d, r);
                    }
                    else if (d->mod == DV_MOD_TAHLIYE)
                    {
                        program_temizle(d, DV_MOD_BOS);
                        d->tahliye_bitti = 1U;      /* kapida: YANGIN bitene kadar */
                    }
                    else
                    {
                        program_temizle(d, DV_MOD_BOS);
                        d->bos_ms = DV_PARK_BEKLEME_MS;     /* hemen karar ver */
                    }
                }
            }
            else if (sonuc != SONUC_YOK)
            {
                program_iptal(d, r, sonuc);
            }
            else
            {
                /* islem suruyor */
            }
        }
        else if (d->mod == DV_MOD_IS)
        {
            is_sonlandir(d, r);         /* bos program: olmamali */
        }
        else
        {
            program_temizle(d, DV_MOD_BOS);
        }
    }
}
