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
#include "log_kayit.h"
#include "bfs_olcum.h"
#include "planlayici.h"

#include <stddef.h>
#include <string.h>

#define XORSHIFT_SIFIR_YERINE   0x9E3779B9U
#define UM_YUZDE                ((uint32_t)DV_MESAFE_BASINA_YUZDE * 1000U)
#define DENEME_AZAMI            20U     /* envanter/is tablosu cevabi tekrar */
#define SONUC_YOK               0xFFU

static const dv_tip_t tipler[HNG_ROBOT_TIP_SAYISI] =
{
    { 2000U,    0U,    0 },     /* GEZGIN                         */
    { 1500U, 1000U, 4500 },     /* TASIYICI (catal)               */
    {  800U,  750U, 3000 },     /* AGIR TASIYICI                  */
    { 1000U,  750U, 3000 },     /* HAZMAT                         */
    { 2500U, 1500U, 6000 },     /* SAYIM (drone)                  */
    {    0U,    0U,    0 },     /* KONTROL (sabit)                */
    {    0U,  500U, 1500 },     /* YUKLEYICI (teslim yerinde)     */
    { 1500U,    0U,    0 }      /* SERVIS (F6)                    */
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

static void progress_gonder(davranis_t *d, const robot_t *r, uint8_t op_tur)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_PROGRESS);
    bus_ekle16(&m, d->is.is_id);
    bus_ekle16(&m, d->is.epoch);
    bus_ekle8(&m, d->op_ind);
    bus_ekle8(&m, op_tur);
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

/* F6 FAULT_REPORT (bkz. BUS_ARIZA_YUK_BOYU). */
static void ariza_raporu_gonder(davranis_t *d, const robot_t *r, uint8_t kod)
{
    bus_mesaj_t m;

    mesaj_baslat(d, r, &m, HNG_TIP_FAULT_REPORT);
    bus_ekle8(&m, kod);
    bus_ekle8(&m, r->battery_pct);
    bus_ekle16(&m, r->job_id);
    bus_ekle16(&m, r->job_epoch);
    bus_ekle16(&m, r->pkg_id);
    bus_ekle16(&m, d->dugum);
    (void)bus_gonder(&m);
}

/* F6 SERVIS (bkz. BUS_SERVIS_YUK_BOYU): servis robotundan arizali robot k'ye
 * (dinleyen servis robotlari da alir). */
static void servis_gonder(davranis_t *d, const robot_t *r, uint8_t islem, uint8_t k)
{
    bus_mesaj_t m;
    uint8_t const hedef = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);

    bus_mesaj_baslat(&m, HNG_TIP_SERVIS, r->id, hedef, d->mesaj_sira);
    d->mesaj_sira++;
    bus_ekle8(&m, islem);
    bus_ekle8(&m, hedef);
    bus_ekle8(&m, d->sv.kod[k]);
    bus_ekle8(&m, 0U);
    bus_ekle16(&m, d->dugum);
    (void)bus_gonder(&m);
}

/* EVT_SERVIS: islem u8, robot u8, kod u8, rsv, sure_ms u16, dugum u16 */
static void servis_logu(const davranis_t *d, const robot_t *r, uint8_t islem, uint8_t k,
                        uint32_t sure_ms)
{
    uint8_t a[LOG_ARG_BOYU];
    uint32_t const ds = sure_ms / 100U;     /* 0.1 s: servis dakikalar surebilir */

    (void)memset(a, 0, sizeof(a));
    a[0] = islem;
    a[1] = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
    a[2] = d->sv.kod[k];
    log_arg16(a, 4U, (uint16_t)((ds > 0xFFFFU) ? 0xFFFFU : ds));
    log_arg16(a, 6U, d->dugum);
    log_olay(r->id, HNG_LOG_INFO, EVT_SERVIS, a, 8U);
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
    d->plan_bekliyor = 0U;     /* F8: gelecek sonuc eski programin: atilir */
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

/* Urunu hedefe birakma islemleri. Hedef isin turunu belirler: kontrol
 * istasyonu (PICK), iade rafi (IADE), raf (YERLESTIR), HRT_YOK: rampa
 * (TRANSFER). RESCUE isi asil isin hedefini tasir, ayni islemleri yapar. */
static void teslim_ekle(davranis_t *d, dugum_t hedef, int32_t hedef_z)
{
    if (hedef == (dugum_t)HRT_YOK)
    {
        /* Rampa yuvasi (DockSem) robot rampaya yaklasinca ayrilir (git_yurut):
         * yuva, robotun urunu almaya gidip gelmesi boyunca bos kalmasin. */
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, (dugum_t)HRT_YOK, 0, DV_YER_RAMPA);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, 0, DV_YER_RAMPA);
    }
    else if (hedef == harita_kontrol())
    {
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, hedef, 0, 0U);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, hedef, 0, DV_YER_KONTROL);
    }
    else if (hedef == harita_iade())
    {
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, hedef, 0, 0U);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, hedef, 0, DV_YER_IADE);
    }
    else
    {
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, hedef, 0, 0U);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, hedef_z, 0U);
        op_ekle(d, DV_OP_BIRAK, HNG_RDURUM_WORKING, hedef, 0, DV_YER_RAF);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, (dugum_t)HRT_YOK, 0, 0U);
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
        teslim_ekle(d, harita_kontrol(), 0);
        break;
    case IS_TUR_TRANSFER:
        alma_ekle(d, kaynak, g->kaynak_z);
        teslim_ekle(d, (dugum_t)HRT_YOK, 0);
        break;
    case IS_TUR_IADE:
        alma_ekle(d, kaynak, g->kaynak_z);
        teslim_ekle(d, harita_iade(), 0);
        break;
    case IS_TUR_YERLESTIR:
        alma_ekle(d, kaynak, g->kaynak_z);
        teslim_ekle(d, hedef, g->hedef_z);
        break;
    case IS_TUR_RESCUE:
        /* F6: urun arizali robotun ustunde (ya da onun indirdigi yerde):
         * hucreye girilmez, komsusuna yanasilir. */
        op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, kaynak, 0, DV_YER_YANAS);
        op_ekle(d, DV_OP_AL, HNG_RDURUM_WORKING, kaynak, 0, 0U);
        teslim_ekle(d, hedef, g->hedef_z);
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

/* ---- F8: yol planlayicisina istek (plan_is.h) ----------------------------
 * Robot BFS yapmaz: yol gerektiginde istegi kendi yuvasina birakir ve
 * sonuc gelene kadar yerinde bekler (butun planlama noktalarinda parca
 * bitmistir: robot hucre merkezinde, hizi 0). Istekler numaralidir:
 * yalnizca beklenen son istegin sonucu alinir; program degisirse
 * (program_temizle) gelen sonuc atilir ve sayilir (yuvanin bayat sayaci). */

/* Istegin ortak alanlari; cagiran ture ozgu alanlari doldurur, sonra
 * plan_yolla. op: GIT islemi (NULL: yok). */
/* Yuvasi olmayan robot (gecersiz kimlik) icin: yol hic gelmez. */
static const dugum_t bos_yol[1] = { (dugum_t)HRT_YOK };

static plan_istek_t *plan_hazirla(davranis_t *d, const robot_t *r, uint8_t tur,
                                  const dv_op_t *op)
{
    plan_istek_t *const i = &d->plan_istek;

    (void)memset(i, 0, sizeof(*i));
    d->plan_sira++;
    i->tur = tur;
    i->robot = r->id;
    i->ucan = ucan(r);
    i->bas = d->dugum;
    i->git_hedef = d->git_hedef;
    i->op_dugum = (dugum_t)HRT_YOK;
    if (op != NULL)
    {
        i->op_dugum = op->dugum;
        i->op_yer = op->yer;
        /* yuva ayrilana kadar rampa bolgesine (ilk rampa) */
        i->rampa = (d->dock_alindi != 0U) ? d->rampa : (uint8_t)0U;
    }
    i->tampon = (uint8_t)((d->yol_tampon != 0U) ? 0U : 1U);    /* kullanmadigim tampon */
    i->sira = d->plan_sira;
    i->an = bfs_olcum_an();
    return i;
}

/* Bekleyen istegi, yuva bossa yuvaya koyar. */
static void plan_koy(davranis_t *d)
{
    plan_yuva_t *const y = planlayici_yuva(d->plan_k);

    if ((d->plan_bekliyor != 0U) && (d->plan_konuldu == 0U) && (y != NULL) &&
        (y->durum == PLAN_BOS))
    {
        y->istek = d->plan_istek;
        PLAN_BARIYER();
        y->durum = PLAN_ISTEK;
        d->plan_konuldu = 1U;
        planlayici_istek_bildir(d->plan_k);     /* PC senkron kipi: hemen cozer */
    }
}

/* Sonucu uygula: yol tamponu (tutamac), hedef. */
static void plan_uygula(davranis_t *d, robot_t *r, const plan_yuva_t *y, uint8_t *sonuc)
{
    plan_sonuc_t const *const s = &y->sonuc;

    d->yol_tampon = d->plan_istek.tampon;
    d->yol = y->yol[d->yol_tampon];
    d->yol_boyu = s->yol_boyu;
    d->yol_ind = 0U;
    d->parca_aktif = 0U;

    if (d->plan_istek.tur == PLAN_GIT)
    {
        d->git_hedef = s->git_hedef;
        rez_hedef_yaz(r->id, d->git_hedef);
        r->hedef_dugum = d->git_hedef;
        if ((d->yol_boyu == 0U) && (sonuc != NULL))
        {
            *sonuc = IS_SONUC_YOL_YOK;      /* hedef haritada ulasilmaz */
        }
    }
    else
    {
        /* PLAN_YOL: hedef ayni */
    }
}

/* Yuvada sonuc varsa: bekledigim istegin sonucuysa uygular (1), degilse
 * atar. Sonra bekleyen istegi yuvaya koyar. */
static uint32_t plan_al(davranis_t *d, robot_t *r, uint8_t *sonuc)
{
    plan_yuva_t *const y = planlayici_yuva(d->plan_k);
    uint32_t alindi = 0U;

    if ((y != NULL) && (y->durum == PLAN_HAZIR))
    {
        PLAN_BARIYER();                 /* sonuc bayraktan sonra okunur */
        if ((d->plan_bekliyor != 0U) && (d->plan_konuldu != 0U) && (r != NULL) &&
            (y->sonuc.sira == d->plan_sira))
        {
            plan_uygula(d, r, y, sonuc);
            d->plan_bekliyor = 0U;
            alindi = 1U;
        }
        else
        {
            y->bayat++;                 /* program degisti: sonuc eski */
        }
        PLAN_BARIYER();
        y->durum = PLAN_BOS;
    }
    return alindi;
}

/* Bekleyen istek varken her adimda: sonucu al, yoksa istegi yuvaya koy.
 * Senkron kipte (PC testi) istek konunca sonuc hemen gelir. 1: alindi. */
static uint32_t plan_teslim(davranis_t *d, robot_t *r, uint8_t *sonuc)
{
    uint32_t alindi = plan_al(d, r, sonuc);

    if ((alindi == 0U) && (d->plan_bekliyor != 0U) && (d->plan_konuldu == 0U))
    {
        plan_koy(d);
        alindi = plan_al(d, r, sonuc);
    }
    return alindi;
}

/* Hazirlanan istegi gonderir. 1: sonuc hemen geldi (yalnizca senkron kip). */
static uint32_t plan_yolla(davranis_t *d, robot_t *r, uint8_t *sonuc)
{
    d->plan_bekliyor = 1U;
    d->plan_konuldu = 0U;
    return plan_teslim(d, r, sonuc);
}

/* Robot istek beklemiyorken: eski sonuc varsa atar. */
static void plan_bakim(davranis_t *d)
{
    if (d->plan_bekliyor == 0U)
    {
        (void)plan_al(d, NULL, NULL);
    }
}

/* Gidilecek hucreye yol. */
static uint32_t yol_iste(davranis_t *d, robot_t *r)
{
    (void)plan_hazirla(d, r, PLAN_YOL, NULL);
    return plan_yolla(d, r, NULL);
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

        if ((d->yol_boyu > 0U) &&
            (harita_tur(d->yol[d->yol_boyu - 1U]) == HRT_RAMPA) &&
            (kalan <= DV_RAMPA_AYIR_HUCRE) && (rampa_ayir(d) != 0U))
        {
            d->git_hedef = harita_rampa(d->rampa);
            rez_hedef_yaz(r->id, d->git_hedef);
            r->hedef_dugum = d->git_hedef;
            /* F8: yol planlayicidan gelene kadar bekle (git_yurut) */
            sinir = (yol_iste(d, r) != 0U) ? duz_parca_sonu(d, d->yol_ind) : d->yol_ind;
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

/* Duraksiz duz gidis: parca suruyor ve kalan yol uzatma esigine indiyse,
 * yoldaki bir sonraki hucre ayni dogrultudaysa parcayi uzatir; robot hiz
 * kesmeden surer. Robotlar birbirinin uzerinden gecer: hucre ayrilmaz.
 * Rampa hucresine yuva (DockSem) alinmadan girilmez (rampa_kapisi robot
 * durunca yuvayi ayirir). */
static void parca_uzat(davranis_t *d, const dv_op_t *op, uint32_t dt_ms)
{
    uint16_t const sonraki = (uint16_t)(d->parca_son + 1U);

    if ((uint32_t)sonraki < (uint32_t)d->yol_boyu)
    {
        uint32_t const boy_um = d->parca.boy_mm * 1000U;
        uint32_t const kalan_um = (d->parca.yol_um < boy_um) ? (boy_um - d->parca.yol_um) : 0U;
        uint32_t const rampa_kapali = ((op->yer == DV_YER_RAMPA) && (d->dock_alindi == 0U) &&
                                       (harita_tur(d->yol[sonraki]) == HRT_RAMPA)) ? 1U : 0U;

        if ((kalan_um > 0U) && (rampa_kapali == 0U) &&
            (kalan_um <= kin_uzatma_esigi_um(&d->parca, KIN_A_MAX, dt_ms)))
        {
            kin_parca_t uzun = d->parca;
            pos_t hedef = harita_merkez(d->yol[sonraki]);

            hedef.z_mm = d->parca.son.z_mm;
            if (kin_parca_uzat(&uzun, hedef) != 0U)
            {
                d->parca = uzun;
                d->parca_son = sonraki;
                d->sayac.uzatma++;
            }
        }
    }
}

/* GIT islemi. 1: hedefe varildi. *sonuc: basarisizlikta IS_SONUC_*. */
static uint32_t git_yurut(davranis_t *d, robot_t *r, const dv_op_t *op, uint16_t etkin,
                          uint32_t dt_ms, uint8_t *sonuc)
{
    dv_tip_t const t = davranis_tip(r->type);
    uint32_t varildi = 0U;

    if (d->op_basladi == 0U)
    {
        /* Gidilecek hucre (yanasma yeri) ve yol planlayicidan (PLAN_GIT);
         * sonuc gelince hedef yazilir, yol yoksa is YOL_YOK. */
        d->op_basladi = 1U;
        d->git_ms = 0U;
        (void)plan_hazirla(d, r, PLAN_GIT, op);
        (void)plan_yolla(d, r, sonuc);
    }
    else if (d->plan_bekliyor != 0U)
    {
        (void)plan_teslim(d, r, sonuc);
    }
    else
    {
        /* yol elde */
    }

    if (*sonuc != SONUC_YOK)
    {
        /* basarisiz */
    }
    else if (d->plan_bekliyor != 0U)
    {
        hiz_sifirla(r);                     /* F8: yol planlayicida */
    }
    else if (d->yol_boyu == 0U)
    {
        hiz_sifirla(r);
        d->git_ms += dt_ms;
        (void)yol_iste(d, r);
    }
    else if ((d->parca_aktif == 0U) && (((uint32_t)d->yol_ind + 1U) >= (uint32_t)d->yol_boyu))
    {
        /* Varis hucre merkezinde: son hucreye girmek yetmez, parca biter
         * (yoksa robot tam hizdan tek adimda durur ve sonraki hareket
         * merkez disindan, capraz baslar). */
        hiz_sifirla(r);
        varildi = 1U;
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

        if ((d->parca_aktif == 0U) && (d->plan_bekliyor != 0U))
        {
            hiz_sifirla(r);                 /* F8: rampa yuvasina yol planlayicida */
        }
        else if ((d->parca_aktif == 0U) && (son <= d->yol_ind))
        {
            /* Rampa yuvasi bekleniyor (DockSem; YUKLEYICI yukleyince
             * bosalir): rampanin onunde dur. Robotlar birbirinin uzerinden
             * gectigi icin kimsenin yolunu kesmez. */
            hiz_sifirla(r);
        }
        else if (d->parca_aktif == 0U)
        {
            /* Robotlar birbirinin uzerinden gecer: duz parcanin sonuna
             * kadar beklemeden surulur. */
            pos_t hedef = harita_merkez(d->yol[son]);

            d->parca_son = son;
            d->parca_aktif = 1U;
            d->git_ms = 0U;
            hedef.z_mm = r->pos.z_mm;
            kin_parca_baslat(&d->parca, r->pos, hedef);
        }
        else
        {
            /* parca suruyor */
        }

        if (d->parca_aktif != 0U)
        {
            uint32_t sona;
            dugum_t simdi;
            uint16_t i;

            if (v_max != 0U)
            {
                parca_uzat(d, op, dt_ms);
            }
            sona = parca_sur(d, r, v_max, dt_ms);
            simdi = (sona != 0U) ? d->yol[d->parca_son] : harita_konumdan(r->pos);

            /* Gecilen hucreleri birak (baslangic hucresi, ayrilmis park /
             * sarj yeri): robotun merkezi yeni hucreye girdi. */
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

/* Drone kalkis/inis: hedef katmanda bulundugu hucreyi alir (bekleme yok:
 * robotlar birbirinin uzerinden gecer), z'yi degistirir, eski katmandaki
 * hucreyi birakir. */
static uint32_t katman_degistir(davranis_t *d, robot_t *r, uint8_t yeni_katman, uint32_t dt_ms)
{
    uint32_t bitti = 0U;

    if (d->katman == yeni_katman)
    {
        bitti = 1U;
    }
    else
    {
        if (d->op_basladi == 0U)
        {
            (void)rez_al(r->id, yeni_katman, d->dugum);     /* doluysa da kalkar / iner */
        }
        bitti = z_yurut(d, r, (yeni_katman == REZ_KATMAN_HAVA) ? DV_UCUS_Z_MM : 0, dt_ms);
    }
    if ((bitti != 0U) && (d->katman != yeni_katman))
    {
        rez_birak(r->id, d->katman, d->dugum);
        d->katman = yeni_katman;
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
/* F6 servis: arizali robotun yaninda onarim. Baslarken SERVIS BASLA,
 * sure dolunca SERVIS BITTI (arizali robot onarilir). */
static uint32_t onar_yurut(davranis_t *d, const robot_t *r, const dv_op_t *op, uint32_t dt_ms)
{
    dv_servis_t *const s = &d->sv;
    uint8_t const k = s->hedef;
    uint32_t bitti = 0U;

    if (k >= HNG_AZAMI_ROBOT)
    {
        bitti = 1U;
    }
    else
    {
        if (d->op_basladi == 0U)
        {
            d->op_basladi = 1U;
            d->sure_ms = 0U;
            servis_gonder(d, r, HNG_SERVIS_BASLA, k);
            servis_logu(d, r, HNG_SERVIS_BASLA, k, s->simdi_ms - s->talep_ms[k]);
        }
        d->sure_ms += dt_ms;
        if (d->sure_ms >= (uint32_t)op->deger)
        {
            uint32_t const sure = s->simdi_ms - s->talep_ms[k];

            servis_gonder(d, r, HNG_SERVIS_BITTI, k);
            servis_logu(d, r, HNG_SERVIS_BITTI, k, sure);
            d->sayac.servis_onarim++;
            if (sure > d->sayac.en_uzun_servis_ms)
            {
                d->sayac.en_uzun_servis_ms = sure;
            }
            s->durum[k] = DV_SV_SAGLAM;
            s->kod[k] = HNG_ARIZA_YOK;
            s->ustlenen[k] = 0U;
            s->hedef = DV_SV_YOK;
            s->iptal = 0U;
            bitti = 1U;
        }
    }
    return bitti;
}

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
    case DV_OP_ONAR:
        hiz_sifirla(r);
        bitti = onar_yurut(d, r, op, dt_ms);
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

static void fazla_rezervasyonu_birak(const davranis_t *d, const robot_t *r);

/* F6: is tablosu robotun yazmasini reddetti (is baska robota devredildi).
 * Zombi robot eski isine donmez: urun ustunde ARIZADA duruyorsa bulundugu
 * hucreye indirilir (kurtarici oradan alir), DockSem geri verilir (rampa
 * yuvasi urunundur, kurtarici kullanir), robot bos kalir. */
static void is_elden_cikti(davranis_t *d, robot_t *r)
{
    if (d->urun_alindi != 0U)
    {
        (void)env_arizadan_indir(d->is.urun, r->id, d->dugum);
        d->urun_alindi = 0U;
    }
    if (d->dock_alindi != 0U)
    {
        kaynak_ver(KAYNAK_RAMPA);
        d->dock_alindi = 0U;
    }
    fazla_rezervasyonu_birak(d, r);
    kin_durdur(&d->parca);
    hiz_sifirla(r);
    r->hedef_dugum = 0xFFFFU;
    r->job_id = 0U;
    r->job_epoch = 0U;
    r->pkg_id = 0U;
    d->is_var = 0U;
    d->is_bekliyor = 0U;
    d->bitis_bekliyor = 0U;
    d->askiya_istendi = 0U;
    if ((d->mod == DV_MOD_IS) || (d->mod == DV_MOD_PARK))
    {
        program_temizle(d, DV_MOD_BOS);
    }
    if (r->state != HNG_RDURUM_FAULT)
    {
        r->state = HNG_RDURUM_IDLE;
    }
    d->bos_ms = 0U;
    d->sayac.zombi++;
}

/* F6: PROGRESS + is_ilerleme (checkpoint ve kira). 0: is artik robotun
 * degil, birakildi. */
static uint32_t ilerleme_yaz(davranis_t *d, robot_t *r, uint8_t op_tur, uint16_t adim)
{
    uint32_t devam = 1U;

    progress_gonder(d, r, op_tur);
    if (is_ilerleme(d->is.is_id, d->is.epoch, r->id, adim) == IS_YAZ_RED)
    {
        is_elden_cikti(d, r);
        devam = 0U;
    }
    d->kira_ms = 0U;
    return devam;
}

/* Kira: isi olan, arizasiz robot her DV_KIRA_YENILEME_MS'de bir (E-STOP'ta
 * da: robot yasiyor). 0: is birakildi. */
static uint32_t kira_denetle(davranis_t *d, robot_t *r, uint32_t dt_ms)
{
    uint32_t devam = 1U;

    if ((d->is_var != 0U) && (d->bitis_bekliyor == 0U))
    {
        d->kira_ms += dt_ms;
        if (d->kira_ms >= DV_KIRA_YENILEME_MS)
        {
            uint8_t const tur = ((d->mod == DV_MOD_IS) && (d->op_ind < d->op_sayisi)) ?
                                d->program[d->op_ind].tur : 0U;

            d->sayac.kira++;
            devam = ilerleme_yaz(d, r, tur, (d->mod == DV_MOD_IS) ? d->op_ind : 0U);
        }
    }
    else
    {
        d->kira_ms = 0U;
    }
    return devam;
}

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

    uint32_t const yaz = is_bitir(d->is.is_id, d->is.epoch, r->id, sonuc);

    if (yaz == IS_YAZ_RED)
    {
        /* F6: is devredilmis (eski epoch); TASK_DONE yine gider, tablo
         * reddetti (STALE_EPOCH). Urun hala robottaysa birakilir. */
        done_gonder(d, r, sonuc);
        is_elden_cikti(d, r);
    }
    else if ((yaz == IS_YAZ_TAMAM) || (d->bitis_bekliyor >= DENEME_AZAMI))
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
        if ((d->mod == DV_MOD_SERVIS) && (d->sv.hedef < HNG_AZAMI_ROBOT))
        {
            /* F6: arizali robota yol yok (haritada ulasilmaz): birak,
             * bir sure atla; baskasi dener. */
            d->sv.ustlenen[d->sv.hedef] = 0U;
            d->sv.yolsuz_ms[d->sv.hedef] = d->sv.simdi_ms + DV_SV_YOLSUZ_MS;
            servis_gonder(d, r, HNG_SERVIS_BIRAK, d->sv.hedef);
            servis_logu(d, r, HNG_SERVIS_BIRAK, d->sv.hedef, 0U);
            d->sv.hedef = DV_SV_YOK;
            d->sv.iptal = 0U;
            d->sayac.servis_birakma++;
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

/* Tahliye noktasi: robota en yakin giris kapisi (esitlikte kucuk indeks). */
static dugum_t en_yakin_giris(const robot_t *r)
{
    dugum_t const burasi = harita_konumdan(r->pos);
    dugum_t sonuc = harita_giris(0U);
    int32_t en_az = 0x7FFFFFFF;
    uint8_t g;

    for (g = 0U; g < HRT_GIRIS_SAYISI; g++)
    {
        int32_t const u = harita_uzaklik_mm(burasi, harita_giris(g));

        if (u < en_az)
        {
            en_az = u;
            sonuc = harita_giris(g);
        }
    }
    return sonuc;
}

static void tahliye_baslat(davranis_t *d, robot_t *r)
{
    fazla_rezervasyonu_birak(d, r);
    if ((d->mod == DV_MOD_SARJ) && (d->sarj_alindi != 0U))
    {
        kaynak_ver((kaynak_id_t)(KAYNAK_SARJ_A + d->sarj_depo));
        d->sarj_alindi = 0U;
    }
    program_temizle(d, DV_MOD_TAHLIYE);
    git_ekle(d, r, en_yakin_giris(r), 1U);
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

            /* F6: servis robotu yalnizca kendi park yerine, digerleri
             * servis park yerlerine gitmez. */
            if ((r->type == HNG_ROBOT_SERVIS) ? (p != d->sv.ev) : (harita_servis_parki_mi(p) != 0U))
            {
                continue;
            }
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
            else if ((d->katman != REZ_KATMAN_YER) || (harita_tur(d->dugum) != HRT_PARK) ||
                     ((r->type == HNG_ROBOT_SERVIS) && (d->dugum != d->sv.ev)))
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

/* ---- F6: servis robotu (hat dinleme, ustlenme) ------------------------- */

static void sv_talep_kapat(davranis_t *d, uint8_t k)
{
    dv_servis_t *const s = &d->sv;

    s->durum[k] = DV_SV_SAGLAM;
    s->kod[k] = HNG_ARIZA_YOK;
    s->ustlenen[k] = 0U;
    if (s->aday == k)
    {
        s->aday = DV_SV_YOK;
    }
    if (s->hedef == k)
    {
        s->iptal = 1U;      /* robot baska yoldan duzeldi: yoldan don */
    }
}

static void sv_talep_ac(davranis_t *d, uint8_t k, uint8_t kod, dugum_t dugum)
{
    dv_servis_t *const s = &d->sv;
    uint8_t const kimlik = (uint8_t)(HNG_DUGUM_ROBOT_ILK + k);
    uint8_t i;

    if (s->durum[k] != DV_SV_TALEP)
    {
        s->durum[k] = DV_SV_TALEP;
        s->talep_ms[k] = s->simdi_ms;
    }
    s->kod[k] = kod;
    if (dugum < HRT_DUGUM_SAYISI)
    {
        s->dugum[k] = dugum;
    }
    /* Arizalanan bir servis robotuysa ustlendigi talepler acikta kalir. */
    for (i = 0U; i < HNG_AZAMI_ROBOT; i++)
    {
        if (s->ustlenen[i] == kimlik)
        {
            s->ustlenen[i] = 0U;
        }
    }
}

/* Dinlenen mesaj: HEARTBEAT, FAULT_REPORT, SERVIS (gonderen baska robot). */
static void sv_dinle(davranis_t *d, const robot_t *r, const bus_mesaj_t *m)
{
    dv_servis_t *const s = &d->sv;
    uint8_t k;

    if ((m->kaynak < HNG_DUGUM_ROBOT_ILK) || (m->kaynak > HNG_DUGUM_ROBOT_SON) ||
        (m->kaynak == r->id))
    {
        return;
    }
    k = (uint8_t)(m->kaynak - HNG_DUGUM_ROBOT_ILK);
    s->son_ms[k] = s->simdi_ms;
    if (s->durum[k] == DV_SV_BILINMIYOR)
    {
        s->durum[k] = DV_SV_SAGLAM;
    }

    if (m->tip == HNG_TIP_HEARTBEAT)
    {
        uint8_t const durum = bus_oku8(m, 0U);
        uint8_t const kod = bus_oku8(m, 2U);
        dugum_t const dugum = (dugum_t)bus_oku16(m, 4U);

        if (dugum < HRT_DUGUM_SAYISI)
        {
            s->dugum[k] = dugum;
        }
        if ((durum == HNG_RDURUM_FAULT) && (kod != HNG_ARIZA_YOK))
        {
            sv_talep_ac(d, k, kod, dugum);
        }
        else if ((s->durum[k] == DV_SV_TALEP) && (kod == HNG_ARIZA_YOK))
        {
            sv_talep_kapat(d, k);       /* duzelmis (kendini toparladi, onarildi) */
        }
        else
        {
            /* saglam */
        }
    }
    else if (m->tip == HNG_TIP_FAULT_REPORT)
    {
        uint8_t const kod = bus_oku8(m, 0U);

        if (kod != HNG_ARIZA_YOK)
        {
            sv_talep_ac(d, k, kod, (dugum_t)bus_oku16(m, 8U));
        }
        else if (s->durum[k] == DV_SV_TALEP)
        {
            sv_talep_kapat(d, k);
        }
        else
        {
            /* onarildi bildirimi, talep yoktu */
        }
    }
    else    /* HNG_TIP_SERVIS: baska bir servis robotu */
    {
        uint8_t const islem = bus_oku8(m, 0U);
        uint8_t const hedef = bus_oku8(m, 1U);

        if ((hedef >= HNG_DUGUM_ROBOT_ILK) && (hedef <= HNG_DUGUM_ROBOT_SON))
        {
            uint8_t const x = (uint8_t)(hedef - HNG_DUGUM_ROBOT_ILK);

            if (islem == HNG_SERVIS_USTLEN)
            {
                /* Tahkim: ayni talebi ustlenenlerden kimligi kucuk olan kalir. */
                if ((s->ustlenen[x] == 0U) || (m->kaynak < s->ustlenen[x]))
                {
                    s->ustlenen[x] = m->kaynak;
                }
                if ((s->hedef == x) && (m->kaynak < r->id))
                {
                    s->iptal = 1U;
                }
                if (s->aday == x)
                {
                    s->aday = DV_SV_YOK;
                }
            }
            else if (islem == HNG_SERVIS_BITTI)
            {
                if (s->durum[x] == DV_SV_TALEP)
                {
                    sv_talep_kapat(d, x);
                }
            }
            else if (islem == HNG_SERVIS_BIRAK)
            {
                if (s->ustlenen[x] == m->kaynak)
                {
                    s->ustlenen[x] = 0U;
                }
            }
            else
            {
                /* BASLA: bilgi */
            }
        }
    }
}

/* Kendini toparlayamayan COMM robotu: heartbeat'i DV_SV_SESSIZ_MS gelmedi. */
static void sv_sessizlik(davranis_t *d)
{
    dv_servis_t *const s = &d->sv;
    uint8_t k;

    for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
    {
        if ((s->durum[k] == DV_SV_SAGLAM) && ((s->simdi_ms - s->son_ms[k]) >= DV_SV_SESSIZ_MS))
        {
            sv_talep_ac(d, k, HNG_ARIZA_COMM, (dugum_t)HRT_YOK);
        }
    }
}

static uint32_t sv_onarim_suresi(uint8_t kod)
{
    uint32_t sure = DV_SERVIS_DIGER_MS;

    if (kod == HNG_ARIZA_MOTOR)
    {
        sure = DV_SERVIS_MOTOR_MS;
    }
    else if (kod == HNG_ARIZA_BATARYA)
    {
        sure = DV_SERVIS_BATARYA_MS;
    }
    else
    {
        /* COMM, TAKILI */
    }
    return sure;
}

/* Ustlenilen robotun komsusuna yanas, onar. */
static void sv_program_kur(davranis_t *d)
{
    dv_servis_t *const s = &d->sv;
    uint8_t const k = s->hedef;

    program_temizle(d, DV_MOD_SERVIS);
    op_ekle(d, DV_OP_GIT, HNG_RDURUM_MOVING, s->dugum[k], 0, DV_YER_YANAS);
    op_ekle(d, DV_OP_ONAR, HNG_RDURUM_WORKING, s->dugum[k], (int32_t)sv_onarim_suresi(s->kod[k]), 0U);
    s->basla_bekliyor = 0U;
}

/* Hucre merkezinde mi (park ya da servis yolu kesilebilir). */
static uint32_t sv_kesilebilir(const davranis_t *d)
{
    return ((d->mod == DV_MOD_BOS) ||
            (((d->mod == DV_MOD_PARK) || (d->mod == DV_MOD_SERVIS)) && (d->parca_aktif == 0U) &&
             ((d->op_basladi == 0U) || (d->op_ind >= d->op_sayisi) ||
              (d->program[d->op_ind].tur == DV_OP_GIT) ||
              (d->program[d->op_ind].tur == DV_OP_ONAR)))) ? 1U : 0U;
}

static void sv_vazgec(davranis_t *d, robot_t *r)
{
    dv_servis_t *const s = &d->sv;

    if (s->hedef < HNG_AZAMI_ROBOT)
    {
        if (s->ustlenen[s->hedef] == r->id)
        {
            s->ustlenen[s->hedef] = 0U;
        }
        servis_gonder(d, r, HNG_SERVIS_BIRAK, s->hedef);
        servis_logu(d, r, HNG_SERVIS_BIRAK, s->hedef, 0U);
        d->sayac.servis_birakma++;
    }
    s->hedef = DV_SV_YOK;
    s->iptal = 0U;
    s->basla_bekliyor = 0U;
    if (d->mod == DV_MOD_SERVIS)
    {
        fazla_rezervasyonu_birak(d, r);
        hiz_sifirla(r);
        r->hedef_dugum = 0xFFFFU;
        program_temizle(d, DV_MOD_BOS);
        d->bos_ms = DV_PARK_BEKLEME_MS;     /* hemen eve */
    }
}

/* Servis robotunun karari (hareket izni varken, her adimda). */
static void sv_adim(davranis_t *d, robot_t *r, uint32_t dt_ms)
{
    dv_servis_t *const s = &d->sv;

    if (s->hedef < HNG_AZAMI_ROBOT)
    {
        if ((s->iptal != 0U) && (sv_kesilebilir(d) != 0U))
        {
            sv_vazgec(d, r);
        }
        else if ((s->basla_bekliyor != 0U) && (sv_kesilebilir(d) != 0U))
        {
            fazla_rezervasyonu_birak(d, r);
            sv_program_kur(d);
        }
        else
        {
            /* yolda ya da onariyor */
        }
    }
    else if (((d->mod != DV_MOD_BOS) && (d->mod != DV_MOD_PARK)) ||
             (r->battery_pct < DV_SARJ_ESIGI))
    {
        s->aday = DV_SV_YOK;
    }
    else
    {
        uint8_t aday = DV_SV_YOK;
        int32_t en_yakin = 0x7FFFFFFF;
        uint8_t k;

        for (k = 0U; k < HNG_AZAMI_ROBOT; k++)
        {
            if ((s->durum[k] == DV_SV_TALEP) && (s->ustlenen[k] == 0U) &&
                (s->dugum[k] < HRT_DUGUM_SAYISI) && (s->yolsuz_ms[k] <= s->simdi_ms))
            {
                int32_t const u = harita_uzaklik_mm(d->dugum, s->dugum[k]);

                if (u < en_yakin)
                {
                    en_yakin = u;
                    aday = k;
                }
            }
        }
        if (aday == DV_SV_YOK)
        {
            s->aday = DV_SV_YOK;
        }
        else if (aday != s->aday)
        {
            /* Yakin olan once davranir: bekleme uzaklikla orantili. */
            s->aday = aday;
            s->geri_sayim_ms = (uint32_t)en_yakin / DV_SV_MM_BASINA_MS;
        }
        else if (s->geri_sayim_ms > dt_ms)
        {
            s->geri_sayim_ms -= dt_ms;
        }
        else
        {
            s->hedef = aday;
            s->aday = DV_SV_YOK;
            s->ustlenen[aday] = r->id;
            s->iptal = 0U;
            s->basla_bekliyor = 1U;
            servis_gonder(d, r, HNG_SERVIS_USTLEN, aday);
            servis_logu(d, r, HNG_SERVIS_USTLEN, aday, s->simdi_ms - s->talep_ms[aday]);
            d->sayac.servis_ustlenme++;
            if (sv_kesilebilir(d) != 0U)
            {
                fazla_rezervasyonu_birak(d, r);
                sv_program_kur(d);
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
        /* F8: planlayici yuvasi (robot k); yuvadaki eski sonuc atilir. */
        d->plan_k = (uint8_t)(r->id - HNG_DUGUM_ROBOT_ILK);
        {
            plan_yuva_t const *const y = planlayici_yuva(d->plan_k);

            d->yol = (y != NULL) ? y->yol[0] : bos_yol;
        }
        d->katman = ((ucan(r) != 0U) && (r->pos.z_mm > 0)) ? REZ_KATMAN_HAVA : REZ_KATMAN_YER;
        d->son_taranan = (dugum_t)HRT_YOK;
        d->git_hedef = (dugum_t)HRT_YOK;
        d->rampa = ENV_YOK;
        /* Robotlar ayni anda parka kalkmasin. */
        d->bos_ms = rastgele(&d->rng, DV_PARK_BEKLEME_MS);

        rez_robotu_birak(r->id, REZ_KATMAN_YER, (dugum_t)HRT_YOK);
        rez_robotu_birak(r->id, REZ_KATMAN_HAVA, (dugum_t)HRT_YOK);
        rez_hedef_yaz(r->id, (dugum_t)HRT_YOK);
        konum_guncelle(d, r, harita_konumdan(r->pos));
        if ((davranis_sabit(r->type) == 0U) && (d->dugum < HRT_DUGUM_SAYISI))
        {
            (void)rez_al(r->id, d->katman, d->dugum);
        }
        /* F6: servis robotu filo uretiminde kendi park yerindedir. */
        d->sv.hedef = DV_SV_YOK;
        d->sv.aday = DV_SV_YOK;
        d->sv.ev = (r->type == HNG_ROBOT_SERVIS) ? d->dugum : (dugum_t)HRT_YOK;
        r->job_id = 0U;
        r->job_epoch = 0U;
        r->pkg_id = 0U;
        r->hedef_dugum = 0xFFFFU;
        hiz_sifirla(r);
    }
}

static void ariza_uygula(davranis_t *d, robot_t *r, uint8_t kod, uint8_t kalici, uint8_t onaran);

void davranis_mesaj(davranis_t *d, robot_t *r, uint16_t etkin_yetenek, const bus_mesaj_t *m)
{
    bus_gorev_t g;

    if ((d == NULL) || (r == NULL) || (m == NULL))
    {
        return;
    }
    if ((r->type == HNG_ROBOT_SERVIS) && (m->hedef != r->id) &&
        ((m->tip == HNG_TIP_HEARTBEAT) || (m->tip == HNG_TIP_FAULT_REPORT) ||
         (m->tip == HNG_TIP_SERVIS)))
    {
        if (d->ariza != HNG_ARIZA_COMM)
        {
            sv_dinle(d, r, m);          /* F6: hat dinleme */
        }
        return;
    }
    if (m->tip == HNG_TIP_SERVIS)
    {
        /* F6: servis robotu yaninda (COMM'da da: dogrudan baglanir). */
        uint8_t const islem = bus_oku8(m, 0U);

        if ((m->hedef == r->id) && (d->ariza != HNG_ARIZA_YOK))
        {
            if (islem == HNG_SERVIS_BASLA)
            {
                d->serviste = 1U;
            }
            else if (islem == HNG_SERVIS_BITTI)
            {
                ariza_uygula(d, r, HNG_ARIZA_YOK, 0U, HNG_ONARIM_SERVIS);
            }
            else
            {
                /* USTLEN, BIRAK: bilgi */
            }
        }
        return;
    }

    if ((d->ariza != HNG_ARIZA_COMM) && (bus_gorev_coz(m, &g) != 0U))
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
            (d->ariza != HNG_ARIZA_YOK) ||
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

/* EVT_ROBOT_ARIZA: kod u8, durum u8, is u16, epoch u16, urun u16 */
static void ariza_logu(const robot_t *r, uint8_t kod, uint8_t onaran)
{
    uint8_t a[LOG_ARG_BOYU];

    (void)memset(a, 0, sizeof(a));
    a[0] = kod;
    a[1] = r->state;
    log_arg16(a, 2U, r->job_id);
    log_arg16(a, 4U, r->job_epoch);
    log_arg16(a, 6U, r->pkg_id);
    a[8] = onaran;
    log_olay(r->id, (kod != HNG_ARIZA_YOK) ? HNG_LOG_WARN : HNG_LOG_INFO, EVT_ROBOT_ARIZA, a, 9U);
}

static void ariza_uygula(davranis_t *d, robot_t *r, uint8_t kod, uint8_t kalici, uint8_t onaran)
{
    if ((kod >= HNG_ARIZA_SAYISI) || (kod == d->ariza))
    {
        return;
    }

    d->toparla_ms = 0U;
    d->toparla_deneme = 0U;
    d->serviste = 0U;
    d->rapor_ms = 0U;
    if (kod != HNG_ARIZA_YOK)
    {
        d->kalici = kalici;
        if (d->ariza == HNG_ARIZA_BATARYA)
        {
            r->battery_pct = d->batarya_once;   /* tur degisti: once onar */
        }
        d->ariza = kod;
        d->sayac.ariza++;
        /* Duran robot kimsenin yolunu kesmez (robotlar birbirinin uzerinden
         * gecer). Onarilinca parca bastan, oldugu yerden kurulur. */
        d->parca_aktif = 0U;
        kin_durdur(&d->parca);
        hiz_sifirla(r);
        if (kod == HNG_ARIZA_BATARYA)
        {
            d->batarya_once = r->battery_pct;
            r->battery_pct = 0U;
        }
        if (kod != HNG_ARIZA_TAKILI)
        {
            r->state = HNG_RDURUM_FAULT;
            r->fault_code = kod;
        }
        ariza_logu(r, kod, 0U);
        if ((kod == HNG_ARIZA_MOTOR) || (kod == HNG_ARIZA_BATARYA))
        {
            ariza_raporu_gonder(d, r, kod);     /* oz bildirim */
        }
    }
    else
    {
        uint8_t const onceki = d->ariza;

        d->ariza = HNG_ARIZA_YOK;
        d->kalici = 0U;
        d->onaran = onaran;
        if (onceki == HNG_ARIZA_BATARYA)
        {
            r->battery_pct = 100U;      /* batarya degistirildi */
        }
        r->fault_code = HNG_ARIZA_YOK;
        if (r->state == HNG_RDURUM_FAULT)
        {
            r->state = HNG_RDURUM_IDLE;
        }
        ariza_logu(r, HNG_ARIZA_YOK, onaran);
        if ((onceki == HNG_ARIZA_MOTOR) || (onceki == HNG_ARIZA_BATARYA) ||
            (onceki == HNG_ARIZA_TAKILI))
        {
            ariza_raporu_gonder(d, r, HNG_ARIZA_YOK);   /* dinleyenler talebi kapatir */
        }
        if (r->type == HNG_ROBOT_SERVIS)
        {
            /* F6: onarilan servis robotu eski gorevine donmez, eve gider;
             * ustlendigi talebi birakir (digerleri MOTOR / BATARYA / COMM
             * arizasini duyup zaten bosa cikarmis olabilir). */
            if (d->sv.hedef < HNG_AZAMI_ROBOT)
            {
                d->sv.ustlenen[d->sv.hedef] = 0U;
                servis_gonder(d, r, HNG_SERVIS_BIRAK, d->sv.hedef);
                d->sayac.servis_birakma++;
            }
            d->sv.hedef = DV_SV_YOK;
            d->sv.iptal = 0U;
            d->sv.basla_bekliyor = 0U;
            if (d->mod == DV_MOD_SERVIS)
            {
                fazla_rezervasyonu_birak(d, r);
                program_temizle(d, DV_MOD_BOS);
                d->bos_ms = DV_PARK_BEKLEME_MS;
            }
        }
        /* Kendi kendini sinama: is hala robotun mu? Eski epoch'la PROGRESS
         * (COMM'da tamponda kalan mesaj). Devredildiyse tablo reddeder
         * (STALE_EPOCH), robot isi birakir; devredilmediyse surer. */
        if ((d->is_var != 0U) && (d->bitis_bekliyor == 0U))
        {
            uint8_t const tur = ((d->mod == DV_MOD_IS) && (d->op_ind < d->op_sayisi)) ?
                                d->program[d->op_ind].tur : 0U;

            (void)ilerleme_yaz(d, r, tur, (d->mod == DV_MOD_IS) ? d->op_ind : 0U);
        }
    }
}

void davranis_ariza(davranis_t *d, robot_t *r, uint8_t kod)
{
    if ((d != NULL) && (r != NULL))
    {
        ariza_uygula(d, r, (uint8_t)(kod & (uint8_t)~HNG_ARIZA_KALICI),
                     ((kod & HNG_ARIZA_KALICI) != 0U) ? 1U : 0U, HNG_ONARIM_ELLE);
    }
}

/* F6: COMM / TAKILI robot kendini toparlar (kalici degilse). */
static void toparla_adim(davranis_t *d, robot_t *r, uint32_t dt_ms)
{
    if (((d->ariza == HNG_ARIZA_COMM) || (d->ariza == HNG_ARIZA_TAKILI)) &&
        (d->toparla_deneme < DV_TOPARLA_DENEME))
    {
        uint32_t const sure = (d->ariza == HNG_ARIZA_COMM) ? DV_COMM_TOPARLA_MS : DV_TAKILI_TOPARLA_MS;

        d->toparla_ms += dt_ms;
        if (d->toparla_ms >= sure)
        {
            d->toparla_ms = 0U;
            d->toparla_deneme++;
            if (d->kalici == 0U)
            {
                d->sayac.toparlama++;
                ariza_uygula(d, r, HNG_ARIZA_YOK, 0U, HNG_ONARIM_KENDI);
            }
            else if ((d->toparla_deneme >= DV_TOPARLA_DENEME) && (d->ariza == HNG_ARIZA_TAKILI))
            {
                /* Watchdog da kurtaramadi: robot konusabiliyor, servis ister. */
                r->state = HNG_RDURUM_FAULT;
                r->fault_code = HNG_ARIZA_TAKILI;
                ariza_logu(r, HNG_ARIZA_TAKILI, 0U);
                ariza_raporu_gonder(d, r, HNG_ARIZA_TAKILI);
                d->rapor_ms = 0U;
            }
            else
            {
                /* kalici COMM: sessiz kalir, servis robotlari sessizligi duyar */
            }
        }
    }
}

/* F6: FAULT'taki robot servis gelene kadar raporunu tekrarlar. */
static void rapor_tekrar(davranis_t *d, const robot_t *r, uint32_t dt_ms)
{
    if ((r->state == HNG_RDURUM_FAULT) && (r->fault_code != HNG_ARIZA_YOK) &&
        (d->ariza != HNG_ARIZA_COMM) && (d->serviste == 0U))
    {
        d->rapor_ms += dt_ms;
        if (d->rapor_ms >= DV_RAPOR_TEKRAR_MS)
        {
            d->rapor_ms = 0U;
            ariza_raporu_gonder(d, r, r->fault_code);
        }
    }
}

uint32_t davranis_sessiz(const davranis_t *d)
{
    return ((d != NULL) && (d->ariza == HNG_ARIZA_COMM)) ? 1U : 0U;
}

void davranis_adim(davranis_t *d, robot_t *r, uint16_t etkin_yetenek,
                   uint32_t hareket_izni, uint32_t dt_ms)
{
    if ((d == NULL) || (r == NULL))
    {
        return;
    }

    plan_bakim(d);              /* F8: eski programin plan sonucu atilir */

    if (r->type == HNG_ROBOT_SERVIS)
    {
        d->sv.simdi_ms += dt_ms;
        if (d->ariza != HNG_ARIZA_COMM)
        {
            sv_sessizlik(d);
        }
    }

    if ((r->state == HNG_RDURUM_FAULT) || (d->ariza != HNG_ARIZA_YOK))
    {
        /* Arizali robot hareket etmez, kirayi yenilemez (F6: TAKILI'da
         * durum degismez ama program donar). F6: kendini toparlama ve
         * rapor tekrari. */
        kin_durdur(&d->parca);
        hiz_sifirla(r);
        toparla_adim(d, r, dt_ms);
        rapor_tekrar(d, r, dt_ms);
    }
    else if (kira_denetle(d, r, dt_ms) == 0U)
    {
        /* F6: is devredilmis, robot birakti (bu adim bos) */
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

        if (r->type == HNG_ROBOT_SERVIS)
        {
            sv_adim(d, r, dt_ms);       /* F6: talep ustlen / yoldan don */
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
                if ((d->mod == DV_MOD_IS) &&
                    (ilerleme_yaz(d, r, op->tur, (uint16_t)(d->op_ind + 1U)) == 0U))
                {
                    return;     /* F6: is devredilmis, birakildi */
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
