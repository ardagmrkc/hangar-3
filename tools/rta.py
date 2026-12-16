#!/usr/bin/env python3
"""HANGAR-3 F8: yanit suresi analizi (RTA) ve WCET raporu.

Sabit oncelikli kesintili zamanlama icin klasik RTA:
    R = C + B + sum_hp ceil(R / T_j) C_j + sum_ISR ceil(R / T_q) C_q
C baglam degisimi (+3 us) dahil, B en uzun engellenme (kilit), hp ayni ya da
yuksek oncelikli diger gorevler (FreeRTOS ayni oncelikte sirayla calistirir).

Iki model:
  --dokuman   Tasarim dokumanindaki tablo (s. 26-27): R = 77 ... 3334 us,
              U = %30,5, kirilma carpani ~3,4 (en dar Logger). Betigin
              kendi denetimi: bu degerleri yeniden uretmeli.
  --kart IP   Kartin zamanlama tablosunu (IN 1700-1819, F8) okur; olculen
              C_max'a %20 pay ve 3 us baglam degisimi ekleyip RTA yapar.
              Robotlar artik 2 ms'de bir adim atar (T = D = 2 ms); 16 robot
              tek grup: C = 16 x (C_robot + 3). NetTx de 500 Hz telemetri
              icin 2 ms'de bir uyanir.
Kabul (dokuman WCS): kacirma 0, R_olculen <= R_RTA <= D, CPU <= %60,
yigin payi >= %25, en az 10^5 is.

Ornek:
    python tools/rta.py --dokuman
    python tools/rta.py --kart 192.168.10.2 --rapor wcet_rapor.md
    python tools/rta.py --kart 192.168.10.2 --sifirla     (tabloyu sifirla)
Cikis kodu: 0 = butun denetimler gecti, 1 = en az biri basarisiz,
2 = baglanti hatasi.
"""
import argparse
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

# ---- ICD (firmware/App/net/regmap.h, diag/wcet_cekirdek.h ile ayni) -------
IN_CPU = 8
IN_ZT, ZT_BOYU, ZT_SATIR = 1700, 120, 5
ZT_C, ZT_R, ZT_KACIRMA, ZT_ASIM = 0, 1, 3, 4
ZT_IS, ZT_YIGIN, ZT_SURE, ZT_CPU_MAX, ZT_SIFIRLAMA, ZT_SOGUK = 65, 91, 104, 105, 106, 107
ZT_BFS_MAX, ZT_IS_BFS_MAX, ZT_BFS_CAGRI = 108, 109, 110
ZT_PLAN_SUNULAN, ZT_PLAN_BEKLEME, ZT_PLAN_BIRIKME = 112, 114, 115
ZT_PLAN_BAYAT, ZT_PLAN_YOLSUZ, ZT_PLAN_GEC, ZT_PLAN_PARAM = 116, 117, 118, 119
SYS_ZAMANLAMA_SIFIRLA = 7

BAGLAM_US = 3           # baglam degisimi (dokuman)
PAY = 1.20              # olculen WCET payi (+%20)
ROBOT_SAYISI = 16
CPU_SINIRI = 600        # binde
YIGIN_PAYI = 0.25
IS_ALT_SINIRI = 100000

# Kesmeler: (ad, T veya MIT us, C us), dokuman s. 26
KESMELER = [("SysTick", 1000, 3), ("ETH", 1000, 4), ("EXTI (buton)", 50000, 2)]

# Dokuman tablosu: (ad, oncelik, C, B, T, D), us
DOKUMAN = [
    ("Safety", 12, 63, 5, 50000, 2000),
    ("NetStack", 11, 63, 5, 1000, 1000),
    ("TmrSvc", 9, 13, 5, 1000, 5000),
    ("ModbusSrv", 8, 253, 40, 10000, 10000),
    ("BusRouter", 7, 53, 5, 2000, 10000),
    ("NetTx", 6, 703, 20, 10000, 10000),
    ("Dispatcher", 5, 403, 40, 5000, 20000),
    ("Robot x16", 4, 643, 20, 50000, 50000),
    ("WdgMgr", 3, 23, 5, 100000, 100000),
    ("Logger", 2, 503, 5, 100000, 100000),
    ("Monitor", 1, 303, 0, 1000000, 1000000),
]
DOKUMAN_R = [77, 140, 153, 441, 459, 1260, 1683, 2442, 2450, 2953, 3334]

# Kart modeli: zamanlama tablosunun satir sirasi (WCET_*). (ad, oncelik, B, T,
# D, butce_us, yigin_kelime). B dokumandan; T guncel periyotlar.
# F8: deadline-monotonic sira (gorev_tablosu.h). Robot B: alt oncelikli bir
# gorevin (Planlayici, Dispatcher, ModbusSrv) rezervasyon kilidini tuttugu en
# uzun sure; kilit icinde yalniz 384 B kopya / tablo guncellemesi var.
SINIFLAR = [
    ("Safety", 13, 5, 50000, 2000, 60, 256),
    ("EMAC", 12, 5, 1000, 1000, 60, 1024),
    ("IP-task", 11, 5, 1000, 1000, 60, 768),
    ("TmrSvc", 7, 5, 1000, 5000, 10, 384),
    ("ModbusSrv", 6, 40, 10000, 10000, 250, 1024),
    ("BusRouter", 5, 5, 2000, 10000, 50, 384),
    ("NetTx", 9, 20, 2000, 2000, 700, 1024),
    ("Dispatcher", 4, 40, 5000, 20000, 650, 768),     # dokumanda 400; F8 olcumuyle
    ("Robot", 10, 20, 2000, 2000, 40, 384),
    ("WdgMgr", 3, 5, 100000, 100000, 20, 256),
    ("Logger", 2, 5, 100000, 100000, 500, 512),
    ("Monitor", 1, 0, 1000000, 1000000, 300, 256),
    ("Planlayici", 8, 20, 2000, 2000, 600, 256),
]
ROBOT = 8
# Henuz kartta olmayabilen gorevler: is olculmediyse RTA'ya girmez (hata degil).
ISTEGE_BAGLI = {"Planlayici"}


def rta(gorevler, kesmeler):
    """gorevler: [(ad, oncelik, C, B, T, D)]; R listesi (D'yi 10 kat asarsa
    yakinsama durdurulur, R > D kalir)."""
    sonuc = []
    for i, (_, p, c, b, _, d) in enumerate(gorevler):
        hp = [g for j, g in enumerate(gorevler) if j != i and g[1] >= p]
        r = c + b
        while True:
            n = c + b + sum(math.ceil(r / g[4]) * g[2] for g in hp) \
                + sum(math.ceil(r / t) * q for _, t, q in kesmeler)
            if n == r or n > 10 * d:
                r = n
                break
            r = n
        sonuc.append(r)
    return sonuc


def kullanim(gorevler, kesmeler):
    return sum(g[2] / g[4] for g in gorevler) + sum(q / t for _, t, q in kesmeler)


def kirilma(gorevler, kesmeler):
    """Gorevlerin net C'si (baglam degisimi haric) en fazla kac kat buyuyebilir;
    (carpan, o carpanda en dar gorev, onun R'si). Kesmeler ve B sabit
    (dokumandaki yontem: 3,4'te Logger R ~ D)."""
    def olcekli(k):
        return [(a, p, (c - BAGLAM_US) * k + BAGLAM_US, b, t, d) for a, p, c, b, t, d in gorevler]

    k = 1.0
    while k < 100:
        g = olcekli(k + 0.01)
        if any(y > x[5] for x, y in zip(g, rta(g, kesmeler))):
            break
        k += 0.01
    g = olcekli(k)
    r = rta(g, kesmeler)
    i = max(range(len(g)), key=lambda j: r[j] / g[j][5])
    return round(k, 2), g[i][0], round(r[i])


def dokuman_denetimi():
    print("Dokuman modeli (s. 26-27)")
    r = rta(DOKUMAN, KESMELER)
    print(f"  {'Gorev':<11} {'C':>5} {'B':>4} {'T':>8} {'D':>8} {'R':>6} {'dokuman':>8}")
    for g, x, y in zip(DOKUMAN, r, DOKUMAN_R):
        print(f"  {g[0]:<11} {g[2]:>5} {g[3]:>4} {g[4]:>8} {g[5]:>8} {x:>6} {y:>8}")
    u = kullanim(DOKUMAN, KESMELER)
    k, dar, dar_r = kirilma(DOKUMAN, KESMELER)
    print(f"  U = %{100 * u:.1f}   kirilma carpani = {k:.2f} (en dar: {dar}, R = {dar_r})")
    tamam = (r == DOKUMAN_R) and round(1000 * u) == 305 and round(k, 1) == 3.4 and dar == "Logger"
    print("  [OK]   dokuman degerleri yeniden uretildi" if tamam
          else "  [HATA] dokuman degerleri tutmadi")
    return tamam


# ---- kart ------------------------------------------------------------------
def tablo_oku(m):
    z = m.input_oku(IN_ZT, ZT_BOYU)
    satirlar = []
    for s in range(len(SINIFLAR)):
        b = z[s * ZT_SATIR:(s + 1) * ZT_SATIR]
        satirlar.append({
            "c_max": b[ZT_C], "r_max": (b[ZT_R] << 16) | b[ZT_R + 1],
            "kacirma": b[ZT_KACIRMA], "asim": b[ZT_ASIM],
            "is": (z[ZT_IS + 2 * s] << 16) | z[ZT_IS + 2 * s + 1],
            "yigin": z[ZT_YIGIN + s],
        })
    plan = {
        "bfs_max": z[ZT_BFS_MAX], "is_bfs_max": z[ZT_IS_BFS_MAX],
        "bfs_cagri": (z[ZT_BFS_CAGRI] << 16) | z[ZT_BFS_CAGRI + 1],
        "sunulan": (z[ZT_PLAN_SUNULAN] << 16) | z[ZT_PLAN_SUNULAN + 1],
        "bekleme_max": z[ZT_PLAN_BEKLEME], "birikme_max": z[ZT_PLAN_BIRIKME],
        "bayat": z[ZT_PLAN_BAYAT], "yolsuz": z[ZT_PLAN_YOLSUZ], "gec": z[ZT_PLAN_GEC],
        "t_ms": z[ZT_PLAN_PARAM] >> 8, "parti": z[ZT_PLAN_PARAM] & 0xFF,
    }
    return {"satirlar": satirlar, "sure_s": z[ZT_SURE], "cpu_max": z[ZT_CPU_MAX],
            "sifirlama": z[ZT_SIFIRLAMA], "soguk": z[ZT_SOGUK], "plan": plan,
            "cpu": m.input_oku(IN_CPU, 1)[0]}


def plan_metni(p):
    """Yol planlama satiri (BFS olcumu; planlayici varsa sayaclari)."""
    s = (f"BFS: tek arama en kotu {p['bfs_max']} us, bir iste en cok {p['is_bfs_max']} arama, "
         f"toplam {p['bfs_cagri']} arama")
    if p["t_ms"]:
        s += (f"; planlayici {p['t_ms']} ms / {p['parti']} arama: planlanan {p['sunulan']}, "
              f"en uzun bekleme {p['bekleme_max']} us, ayni anda en cok {p['birikme_max']} istek, "
              f"bayat {p['bayat']}, yolsuz {p['yolsuz']}, gec {p['gec']}")
    else:
        s += "; planlayici yok (arama robotun kontrol adiminda)"
    return s


def secili(t):
    """RTA'ya giren siniflar: istege bagli olup hic is olculmeyenler disarida."""
    return [i for i, (ad, *_) in enumerate(SINIFLAR)
            if not (ad in ISTEGE_BAGLI and t["satirlar"][i]["is"] == 0)]


def kart_modeli(t):
    """Olculen C_max -> butce: ceil(1,2 x C) + 3 us; robot grubu 16 x."""
    gorevler = []
    for i in secili(t):
        ad, p, b, per, d, _, _ = SINIFLAR[i]
        s = t["satirlar"][i]
        c = math.ceil(PAY * s["c_max"]) + BAGLAM_US
        if ad == "Robot":
            ad, c = f"Robot x{ROBOT_SAYISI}", ROBOT_SAYISI * c
        gorevler.append((ad, p, c, b, per, d))
    return gorevler


def rapor(t, dosya=None):
    gorevler = kart_modeli(t)
    r = rta(gorevler, KESMELER)
    u = kullanim(gorevler, KESMELER)
    k, dar, dar_r = kirilma(gorevler, KESMELER)
    hatalar = []
    satirlar = []
    toplam_is = 0

    print(f"Zamanlama tablosu: {t['sure_s']} s, sifirlama {t['sifirlama']}, "
          f"{'SOGUK cache (WCET derlemesi)' if t['soguk'] else 'sicak cache'}, "
          f"CPU simdi %{t['cpu'] / 10:.1f}, en yuksek %{t['cpu_max'] / 10:.1f}")
    bas = (f"  {'Gorev':<11} {'C_olc':>6} {'C_btc':>6} {'C_dok':>6} {'R_olc':>7} {'R_RTA':>7} "
           f"{'D':>8} {'is':>10} {'kacir':>5} {'asim':>5} {'yigin':>6}")
    print(bas)
    for i, g, rr in zip(secili(t), gorevler, r):
        ad, _, _, _, d, butce, yigin = SINIFLAR[i]
        s = t["satirlar"][i]
        toplam_is += s["is"]
        pay = (s["yigin"] / yigin) if s["yigin"] != 0xFFFF else None
        c_btc = math.ceil(PAY * s["c_max"])
        pay_y = "-" if pay is None else f"%{100 * pay:.0f}"
        print(f"  {ad:<11} {s['c_max']:>6} {c_btc:>6} {butce:>6} {s['r_max']:>7} {rr:>7} {d:>8} "
              f"{s['is']:>10} {s['kacirma']:>5} {s['asim']:>5} {pay_y:>6}")
        satirlar.append((ad, s, c_btc, butce, rr, d, pay_y))
        if s["is"] == 0:
            hatalar.append(f"{ad}: hic is olculmedi")
            continue
        if s["kacirma"]:
            hatalar.append(f"{ad}: {s['kacirma']} deadline kacirma")
        # Robot grubunun R_RTA'si grubun en kotu robotu icindir; tek robotun
        # olculen R'si de ona gore karsilastirilir.
        if s["r_max"] > rr:
            hatalar.append(f"{ad}: R_olculen {s['r_max']} > R_RTA {rr}")
        if rr > d:
            hatalar.append(f"{ad}: R_RTA {rr} > D {d}")
        if pay is not None and pay < YIGIN_PAYI:
            hatalar.append(f"{ad}: yigin payi %{100 * pay:.0f} < %25")
    print(f"  U (butce modeli) = %{100 * u:.1f}   kirilma carpani = {k:.2f} (en dar: {dar}, R = {dar_r})")
    if t["cpu_max"] > CPU_SINIRI:
        hatalar.append(f"CPU en yuksek %{t['cpu_max'] / 10:.1f} > %60")
    if 1000 * u > CPU_SINIRI:
        hatalar.append(f"butce modeli U %{100 * u:.1f} > %60")
    if toplam_is < IS_ALT_SINIRI:
        hatalar.append(f"toplam is {toplam_is} < 10^5")
    print(f"  toplam is {toplam_is}")
    print(f"  {plan_metni(t['plan'])}")
    for h in hatalar:
        print(f"  [HATA] {h}")
    if not hatalar:
        print("  [OK]   kacirma 0, R_olculen <= R_RTA <= D, CPU <= %60, yigin payi >= %25")

    if dosya:
        with open(dosya, "w", encoding="utf-8") as f:
            f.write("# HANGAR-3 F8 WCET / RTA raporu\n\n")
            f.write(f"- Tarih: {time.strftime('%Y-%m-%d %H:%M')}\n")
            f.write(f"- Süre: {t['sure_s']} s (son ZAMANLAMA_SIFIRLA'dan beri), "
                    f"{'soğuk cache (WCET derlemesi)' if t['soguk'] else 'sıcak cache'}\n")
            f.write(f"- CPU en yüksek: %{t['cpu_max'] / 10:.1f}; bütçe modeli U: %{100 * u:.1f}; "
                    f"kırılma çarpanı: {k:.2f} (en dar: {dar}, R = {dar_r} µs)\n")
            f.write(f"- Toplam iş: {toplam_is}\n")
            f.write(f"- Yol planlama: {plan_metni(t['plan'])}\n\n")
            f.write("C_bütçe = ⌈1,2 × C_ölçülen_max⌉ (RTA'da +3 µs bağlam değişimi); "
                    "C_dok dokümandaki bütçe (Dispatcher: dokümanda 400, F8 ölçümüyle 650). "
                    "Süreler µs.\n\n")
            f.write("| Görev | C_ölçülen_max | C_bütçe | C_dok | R_ölçülen_max | R_RTA | D "
                    "| İş | Kaçırma | Aşım | Stack payı |\n")
            f.write("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|\n")
            for ad, s, c_btc, butce, rr, d, pay_y in satirlar:
                f.write(f"| {ad} | {s['c_max']} | {c_btc} | {butce} | {s['r_max']} | {rr} | {d} "
                        f"| {s['is']} | {s['kacirma']} | {s['asim']} | {pay_y} |\n")
            f.write("\n")
            f.write("Sonuç: " + ("**GEÇTİ**" if not hatalar else "**KALDI**") + "\n")
            for h in hatalar:
                f.write(f"- {h}\n")
        print(f"  rapor: {dosya}")
    return not hatalar


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 F8: RTA ve WCET raporu")
    ap.add_argument("--dokuman", action="store_true", help="dokuman modelini denetle")
    ap.add_argument("--kart", metavar="IP", help="kartin zamanlama tablosunu oku")
    ap.add_argument("--port", type=int, default=502)
    ap.add_argument("--sifirla", action="store_true",
                    help="tabloyu sifirla (SYS_KOMUT_ZAMANLAMA_SIFIRLA, guvenli posta kutusu)")
    ap.add_argument("--rapor", metavar="DOSYA", help="Markdown rapor dosyasi")
    a = ap.parse_args()
    if not a.dokuman and not a.kart:
        a.dokuman = True

    tamam = True
    if a.dokuman:
        tamam = dokuman_denetimi() and tamam
    if a.kart:
        from modbus_test import Istemci
        try:
            m = Istemci(a.kart, a.port)
        except OSError as h:
            print(f"baglanti kurulamadi: {h}")
            return 2
        try:
            if a.sifirla:
                import hangar_guvenli as hg
                sonuc = hg.oturum(m).sistem(SYS_ZAMANLAMA_SIFIRLA)
                print("zamanlama tablosu sifirlandi" if sonuc == hg.TAMAM
                      else f"sifirlama reddedildi (posta sonucu {sonuc})")
                return 0 if sonuc == hg.TAMAM else 1
            tamam = rapor(tablo_oku(m), a.rapor) and tamam
        finally:
            m.kapat()
    return 0 if tamam else 1


if __name__ == "__main__":
    sys.exit(main())
