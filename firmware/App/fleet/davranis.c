/*
 * davranis.c - robot davranisi (F3: devriye)
 */
#include "davranis.h"

#include <stddef.h>
#include <string.h>

#define HUCRE_DEPO          (HNG_IZGARA_KENAR * HNG_IZGARA_KENAR)   /* 36 */
#define UCUS_Z_MM           6000    /* drone raflarin ustunden gecer */
#define RAF_ADIMI_MM        1500    /* raf seviyeleri 0, 1500, 3000, 4500 */
#define RAF_SEVIYE_SAYISI   3U      /* 0 disindakiler */
#define CALISMA_MS          1000
#define DENETIM_MS          2000    /* KONTROL: sabit denetim */
#define BEKLE_ASGARI_MS     2000U
#define BEKLE_ARALIK_MS     3001U   /* 2 .. 5 s */
#define ILK_BEKLE_ARALIK_MS 3001U   /* robotlar ayni anda kalkmasin */
#define UM_YUZDE            ((uint32_t)DV_MESAFE_BASINA_YUZDE * 1000U)
#define XORSHIFT_SIFIR_YERINE 0x9E3779B9U

static const dv_tip_t tipler[HNG_ROBOT_TIP_SAYISI] =
{
    { 2000U,    0U,    0 },     /* GEZGIN                         */
    { 1500U,  500U, 4500 },     /* TASIYICI (catal)               */
    {  800U,  500U, 3000 },     /* AGIR TASIYICI                  */
    { 1000U,  500U, 3000 },     /* HAZMAT                         */
    { 2500U, 1000U, 6000 },     /* SAYIM (drone)                  */
    {    0U,    0U,    0 },     /* KONTROL (sabit)                */
    {  500U,  500U, 1500 }      /* YUKLEYICI (rampada; MOVE yok)  */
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

static void op_ekle(davranis_t *d, uint8_t tur, uint8_t durum, int32_t deger)
{
    if (d->op_sayisi < DV_PROGRAM_AZAMI)
    {
        dv_op_t *op = &d->program[d->op_sayisi];

        (void)memset(op, 0, sizeof(*op));
        op->tur = tur;
        op->durum = durum;
        op->deger = deger;
        d->op_sayisi++;
    }
}

static void rastgele_bekle(davranis_t *d)
{
    op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_IDLE,
            (int32_t)(BEKLE_ASGARI_MS + rastgele(&d->rng, BEKLE_ARALIK_MS)));
}

/* Tipin cikabildigi rastgele raf seviyesi (1500 .. z_azami). */
static int32_t raf_sec(davranis_t *d, int32_t z_azami)
{
    uint32_t seviye_sayisi = (uint32_t)(z_azami / RAF_ADIMI_MM);
    int32_t z = 0;

    if (seviye_sayisi > RAF_SEVIYE_SAYISI)
    {
        seviye_sayisi = RAF_SEVIYE_SAYISI;
    }
    if (seviye_sayisi > 0U)
    {
        z = (int32_t)(1U + rastgele(&d->rng, seviye_sayisi)) * RAF_ADIMI_MM;
    }
    return z;
}

/* Kendi deposunda bulunulan hucreden farkli rastgele hucre. */
static uint8_t hedef_sec(davranis_t *d, uint8_t depo, uint8_t simdiki)
{
    uint32_t h = rastgele(&d->rng, HUCRE_DEPO);
    uint8_t hedef = (uint8_t)((depo * HUCRE_DEPO) + h);

    if (hedef == simdiki)
    {
        h = (h + 1U) % HUCRE_DEPO;
        hedef = (uint8_t)((depo * HUCRE_DEPO) + h);
    }
    return hedef;
}

static void program_kur(davranis_t *d, const robot_t *r, uint16_t etkin)
{
    dv_tip_t const t = davranis_tip(r->type);
    uint8_t const simdiki = yol_konumdan_dugum(r->pos);
    uint32_t const hareket = (((etkin & HNG_CAP_MOVE) != 0U) && (t.v_yatay > 0U) &&
                              (simdiki != YOL_GECERSIZ)) ? 1U : 0U;

    d->op_sayisi = 0U;
    d->op_ind = 0U;
    d->op_basladi = 0U;
    d->sure_ms = 0U;

    if (r->battery_pct < DV_DUSUK_BATARYA)
    {
        /* F4: sarj istasyonuna gider (ChargeSem). F3: yerinde bekler. */
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_IDLE, (int32_t)BEKLE_ASGARI_MS);
    }
    else if ((r->type == HNG_ROBOT_SAYIM) && (hareket != 0U))
    {
        uint8_t const hedef = hedef_sec(d, r->depot, simdiki);
        pos_t ucus = yol_dugum_konumu(hedef);

        ucus.z_mm = UCUS_Z_MM;
        op_ekle(d, DV_OP_Z, HNG_RDURUM_MOVING, UCUS_Z_MM);
        op_ekle(d, DV_OP_DUZ, HNG_RDURUM_MOVING, 0);
        d->program[d->op_sayisi - 1U].hedef = ucus;
        op_ekle(d, DV_OP_Z, HNG_RDURUM_MOVING, raf_sec(d, t.z_azami));
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_WORKING, CALISMA_MS);   /* sayim */
        op_ekle(d, DV_OP_Z, HNG_RDURUM_MOVING, 0);
        rastgele_bekle(d);
    }
    else if (hareket != 0U)
    {
        op_ekle(d, DV_OP_YOL, HNG_RDURUM_MOVING, 0);
        d->program[d->op_sayisi - 1U].hedef_dugum = hedef_sec(d, r->depot, simdiki);
        if (t.z_azami > 0)
        {
            op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, raf_sec(d, t.z_azami));
            op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_WORKING, CALISMA_MS);
            op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, 0);
        }
        rastgele_bekle(d);
    }
    else if (t.z_azami > 0)
    {
        /* YUKLEYICI: rampada yalnizca asansor */
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, raf_sec(d, t.z_azami));
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_WORKING, CALISMA_MS);
        op_ekle(d, DV_OP_Z, HNG_RDURUM_WORKING, 0);
        rastgele_bekle(d);
    }
    else
    {
        /* KONTROL: sabit denetim */
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_WORKING, DENETIM_MS);
        rastgele_bekle(d);
    }
}

void davranis_baslat(davranis_t *d, const robot_t *r, uint32_t tohum)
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
        op_ekle(d, DV_OP_BEKLE, HNG_RDURUM_IDLE,
                (int32_t)rastgele(&d->rng, ILK_BEKLE_ARALIK_MS));
    }
}

/* yol[bas]'tan ayni yonde gidilebilen son indeks. */
static uint8_t duz_parca_sonu(const davranis_t *d, uint8_t bas)
{
    uint8_t son = bas;

    if ((uint32_t)bas + 1U < (uint32_t)d->yol_boyu)
    {
        pos_t const p0 = yol_dugum_konumu(d->yol[bas]);
        pos_t const p1 = yol_dugum_konumu(d->yol[bas + 1U]);
        int32_t const yx = (p1.x_mm > p0.x_mm) ? 1 : ((p1.x_mm < p0.x_mm) ? -1 : 0);
        int32_t const yy = (p1.y_mm > p0.y_mm) ? 1 : ((p1.y_mm < p0.y_mm) ? -1 : 0);
        uint32_t i;

        son = (uint8_t)(bas + 1U);
        for (i = (uint32_t)bas + 2U; i < (uint32_t)d->yol_boyu; i++)
        {
            pos_t const a = yol_dugum_konumu(d->yol[i - 1U]);
            pos_t const b = yol_dugum_konumu(d->yol[i]);
            int32_t const bx = (b.x_mm > a.x_mm) ? 1 : ((b.x_mm < a.x_mm) ? -1 : 0);
            int32_t const by = (b.y_mm > a.y_mm) ? 1 : ((b.y_mm < a.y_mm) ? -1 : 0);

            if ((bx != yx) || (by != yy))
            {
                break;
            }
            son = (uint8_t)i;
        }
    }
    return son;
}

static void yol_parcasi_kur(davranis_t *d, const robot_t *r)
{
    pos_t hedef;

    d->parca_son = duz_parca_sonu(d, d->yol_ind);
    hedef = yol_dugum_konumu(d->yol[d->parca_son]);
    hedef.z_mm = r->pos.z_mm;
    kin_parca_baslat(&d->parca, r->pos, hedef);
}

/* Parcayi bir adim surer; konum, hiz ve batarya icin yol guncellenir.
 * 1: parcanin sonuna varildi. */
static uint32_t parca_sur(davranis_t *d, robot_t *r, uint32_t v_max, uint32_t dt_ms)
{
    uint32_t const once = d->parca.yol_um;
    uint32_t const varildi = kin_adim(&d->parca, v_max, KIN_A_MAX, dt_ms);

    d->mesafe_um += d->parca.yol_um - once;
    while (d->mesafe_um >= UM_YUZDE)
    {
        d->mesafe_um -= UM_YUZDE;
        if (r->battery_pct > 0U)
        {
            r->battery_pct--;
        }
    }
    r->pos = kin_konum(&d->parca);
    kin_hiz_vektoru(&d->parca, &r->vx, &r->vy, &r->vz);
    return varildi;
}

static void hiz_sifirla(robot_t *r)
{
    r->vx = 0;
    r->vy = 0;
    r->vz = 0;
}

/* Aktif adimi bir adim yurutur. 1: adim bitti. */
static uint32_t op_yurut(davranis_t *d, robot_t *r, const dv_op_t *op,
                         uint16_t etkin, uint32_t dt_ms)
{
    dv_tip_t const t = davranis_tip(r->type);
    uint32_t bitti = 0U;

    switch (op->tur)
    {
    case DV_OP_YOL:
        if (d->op_basladi == 0U)
        {
            d->yol_boyu = yol_bul(yol_konumdan_dugum(r->pos), op->hedef_dugum, NULL, d->yol);
            d->yol_ind = 0U;
            d->op_basladi = 1U;
            if (d->yol_boyu > 1U)
            {
                yol_parcasi_kur(d, r);
            }
        }
        if (d->yol_boyu <= 1U)
        {
            bitti = 1U;
        }
        else if ((etkin & HNG_CAP_MOVE) == 0U)
        {
            /* MOVE yetenegi geri alindi: yerinde bekle (F5 caps override) */
            kin_durdur(&d->parca);
            hiz_sifirla(r);
        }
        else if (parca_sur(d, r, t.v_yatay, dt_ms) != 0U)
        {
            d->yol_ind = d->parca_son;
            if (((uint32_t)d->yol_ind + 1U) >= (uint32_t)d->yol_boyu)
            {
                bitti = 1U;
            }
            else
            {
                yol_parcasi_kur(d, r);
            }
        }
        else
        {
            /* parca suruyor */
        }
        break;

    case DV_OP_DUZ:
    case DV_OP_Z:
    {
        uint32_t const v = (op->tur == DV_OP_DUZ) ? t.v_yatay : t.v_dikey;

        if (d->op_basladi == 0U)
        {
            pos_t hedef = op->hedef;

            if (op->tur == DV_OP_Z)
            {
                hedef = r->pos;
                hedef.z_mm = op->deger;
            }
            else
            {
                hedef.z_mm = r->pos.z_mm;
            }
            kin_parca_baslat(&d->parca, r->pos, hedef);
            d->op_basladi = 1U;
        }
        if ((op->tur == DV_OP_DUZ) && ((etkin & HNG_CAP_MOVE) == 0U))
        {
            kin_durdur(&d->parca);
            hiz_sifirla(r);
        }
        else
        {
            bitti = parca_sur(d, r, v, dt_ms);
        }
        break;
    }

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

void davranis_adim(davranis_t *d, robot_t *r, uint16_t etkin_yetenek,
                   uint32_t hareket_izni, uint32_t dt_ms)
{
    if ((d != NULL) && (r != NULL))
    {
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
        else
        {
            if (d->op_ind >= d->op_sayisi)
            {
                program_kur(d, r, etkin_yetenek);
            }
            if (d->op_ind < d->op_sayisi)
            {
                dv_op_t const *op = &d->program[d->op_ind];

                r->state = op->durum;
                if (op_yurut(d, r, op, etkin_yetenek, dt_ms) != 0U)
                {
                    d->op_ind++;
                    d->op_basladi = 0U;
                    d->sure_ms = 0U;
                }
            }
        }
    }
}
