#!/usr/bin/env python3
"""HANGAR-3 F4: 50 siparis kabul testi (Modbus TCP).

Karta (varsayilan 192.168.10.2:502) ya da PC simulatorune baglanir, siparis
komutunu (F7: ORDER_NEW, guvenli posta kutusu HR 1000) gonderir ve
Dispatcher ozet blogunu (IN 600-647) ile siparis tablosunu (IN 650-761)
izleyerek F4 kabul olcutunu denetler: "50 siparis sonuclaniyor, envanter
tutarli".
  - verilen siparislerin hepsi kabul edilir (tablo doluysa sonra yeniden),
  - hepsi sonlu surede sonuclanir (teslim + basarisiz = verilen),
  - otomatik urun girisi acikken hepsi teslim edilir,
  - teslimler ArdaKargo (<= 50 km) / diger kargo olarak dogru ayrilir,
  - envanter her ornekte tutarli (ENV_TUTARLI = 1) ve sonda
    gelen = aktif + teslim + iade,
  - kilit sirasi hic ihlal edilmez, CmdQueue komut dusurmez,
  - sayan semaforlar (DockSem 2, ChargeSem 3 x 2) baslangic degerini asmaz,
    kontrol tablasinda en fazla 4 urun olur.
Siparisler tests/host/test_senaryo.c ile ayni kuralla verilir: en az 2 s
arayla, ayni anda en fazla 12 aktif siparis; sku (0-5) ve km (1-120) ayni
xorshift dizisinden (--tohum, varsayilan 12345 = test_senaryo'nun tohumu).

Kartta 50 siparis gercek zamanda ~45-60 dk surer. Simulatorde --hiz ile
hizlandirilir (betige de ayni --hiz verilir; aralik ve zaman asimi bolunur):
    build/host/modbus_sim 1502 12345 --hiz 20 --tlm 0 --bus 0
    python tools/siparis_test.py --ip 127.0.0.1 --port 1502 --hiz 20
Test sirasinda arayuzden siparis verilmemeli (sayaclar farkla olculur).
AUTO_RESTOCK coil'i test sonunda eski degerine geri yazilir.
Cikis kodu: 0 = gecti, 1 = en az bir denetim basarisiz, 2 = baglanti /
on kosul hatasi. F7 icin cryptography paketi gerekir (tools/hangar_guvenli.py).
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from modbus_test import Istemci, ModbusHatasi, Rapor  # noqa: E402
import hangar_guvenli as hg  # noqa: E402

# ---- ICD (firmware/App/net/regmap.h, dispatch/*.h ile ayni) ----------------
IN_SISTEM_DURUMU, IN_ROBOT_SAYISI = 1, 4
SISTEM = {0: "INIT", 1: "RUN", 2: "ESTOP", 3: "SAFE"}
COIL_AUTO_RESTOCK = 3
KOMUT_SIPARIS = 1

DSP, DSP_BOYU = 600, 48
SIP_ALINAN, SIP_TESLIM, SIP_BASARISIZ, SIP_RED = 0, 1, 2, 3
TESLIM_ARDA, TESLIM_BASKA, AKTIF_SIPARIS = 4, 5, 6
ATAMA, TEKRAR, GONDERIM_DUSEN, ALARM = 7, 8, 9, 10
GIRIS_KOMUT, GIRIS_OTO, EN_UZUN_BEKLEME_S = 11, 12, 13
KOMUT_SAYACI, SON_SIPARIS, SON_SONUC, OTOMATIK_STOK, KOMUT_DUSEN = 14, 15, 16, 17, 18
RAMPA_BOS, SARJ_BOS_A = 19, 20
URUN_AKTIF, URUN_RAFTA, URUN_TASINAN, URUN_KONTROLDE, URUN_RAMPADA, URUN_GIRISTE = 23, 24, 25, 26, 27, 28
K_DOLU, ENV_TUTARLI, URUN_GELEN, URUN_IADE, BOZUK_BILDIRIM = 29, 30, 31, 32, 33
KILIT_ZAMAN_ASIMI, KILIT_SIRA_IHLALI, KAYNAK_RED, FENCING_RED, REZ_ENGELLENEN = 34, 35, 36, 37, 38
ASKIYA, STOK, YASLANMA, EN_UZUN_HAZMAT_S = 39, 40, 46, 47

SIPARIS_TABLOSU, SIP_AZAMI, SIP_BLOK = 650, 16, 7
SIP_DURUM = {0: "BOS", 1: "ALINDI", 2: "STOK_BEKLIYOR", 3: "HAZIRLANIYOR",
             4: "TESLIM_EDILDI", 5: "BASARISIZ"}
SIP_NEDEN = {0: "-", 1: "STOK_YOK", 2: "ZAMAN_ASIMI", 3: "DENEME"}
KARGO = {0: "-", 1: "ArdaKargo", 2: "diger"}
DSP_SONUC = {0: "YOK", 1: "TAMAM", 2: "DOLU", 3: "GECERSIZ"}
SKU_ADI = ["Elektronik", "Gida", "Kimyasal", "Makine parcasi", "Tekstil", "Yedek parca"]
ARDA_KM_AZAMI = 50
RAMPA_KAPASITE, SARJ_KAPASITE, K_KAPASITE = 2, 2, 4


def siparis_dizisi(tohum, adet):
    """test_senaryo.c: rng = tohum * 2654435761 + 1, xorshift32."""
    rng = (tohum * 2654435761 + 1) & 0xFFFFFFFF

    def xs():
        nonlocal rng
        x = rng
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        rng = x
        return x

    dizi = []
    for _ in range(adet):
        sku = xs() % len(SKU_ADI)
        km = 1 + xs() % 120
        dizi.append((sku, km))
    return dizi


def siparis_tablosu(m):
    r = m.input_oku(SIPARIS_TABLOSU, SIP_AZAMI * SIP_BLOK)
    tablo = {}
    for i in range(SIP_AZAMI):
        b = r[i * SIP_BLOK:(i + 1) * SIP_BLOK]
        if b[0] != 0:
            tablo[b[0]] = {"sku": b[1] >> 8, "durum": b[1] & 0xFF, "adim": b[2] >> 8,
                           "neden": b[2] & 0xFF, "km": b[3], "urun": b[4],
                           "kargo": b[5] >> 8, "hasar": b[5] & 0xFF, "sure": b[6]}
    return tablo


class Izleyici:
    """Her ornekte ozet blogunu okur, degismezleri sayar."""

    def __init__(self, m):
        self.m = m
        self.ilk = None
        self.son = None
        self.ornek = 0
        self.tutarsiz = 0
        self.semafor_asimi = []
        self.k_asimi = 0

    def oku(self):
        d = self.m.input_oku(DSP, DSP_BOYU)
        if self.ilk is None:
            self.ilk = d
        self.son = d
        self.ornek += 1
        if d[ENV_TUTARLI] != 1:
            self.tutarsiz += 1
        if d[RAMPA_BOS] > RAMPA_KAPASITE:
            self.semafor_asimi.append(f"rampa {d[RAMPA_BOS]}")
        for i in range(3):
            if d[SARJ_BOS_A + i] > SARJ_KAPASITE:
                self.semafor_asimi.append(f"sarj {'ABC'[i]} {d[SARJ_BOS_A + i]}")
        if d[K_DOLU] > K_KAPASITE:
            self.k_asimi += 1
        return d

    def fark(self, i):
        return (self.son[i] - self.ilk[i]) & 0xFFFF


def siparis_ver(m, iz, sku, km, bekleme):
    """ORDER_NEW gonderir, Dispatcher'in komutu islemesini bekler (kartta
    CmdQueue, en gec 50 ms). Dondurur: (DSP_SONUC_*, siparis id); posta kutusu
    reddederse (None, 0)."""
    once = iz.oku()[KOMUT_SAYACI]
    if hg.oturum(m).siparis(KOMUT_SIPARIS, sku, km) != hg.TAMAM:
        return None, 0
    son_an = time.monotonic() + bekleme
    while True:
        d = iz.oku()
        if d[KOMUT_SAYACI] != once:
            return d[SON_SONUC], d[SON_SIPARIS]
        if time.monotonic() > son_an:
            return None, 0
        time.sleep(0.02)


def durum_satiri(t, iz, verilen, adet):
    d = iz.son
    return (f"  t={t:6.0f} s  verilen {verilen:2d}/{adet}  aktif {d[AKTIF_SIPARIS]:2d}  "
            f"teslim {iz.fark(SIP_TESLIM):2d} (arda {iz.fark(TESLIM_ARDA)}, diger {iz.fark(TESLIM_BASKA)})  "
            f"basarisiz {iz.fark(SIP_BASARISIZ)}  | atama {iz.fark(ATAMA)} tekrar {iz.fark(TEKRAR)} "
            f"alarm {iz.fark(ALARM)} en uzun {d[EN_UZUN_BEKLEME_S]} s | urun {d[URUN_AKTIF]} "
            f"(raf {d[URUN_RAFTA]} tasinan {d[URUN_TASINAN]} K {d[URUN_KONTROLDE]} "
            f"rampa {d[URUN_RAMPADA]} giris {d[URUN_GIRISTE]}) stok {d[STOK:STOK + 6]}")


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 F4: 50 siparis kabul testi (Modbus TCP)")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("--port", type=int, default=502, help="Modbus TCP portu")
    ap.add_argument("--adet", type=int, default=50, help="verilecek siparis sayisi")
    ap.add_argument("--tohum", type=int, default=12345, help="siparis dizisinin tohumu (sku, km)")
    ap.add_argument("--aralik", type=float, default=2.0, help="iki siparis arasi en az sure, s")
    ap.add_argument("--aktif", type=int, default=12, help="ayni anda en fazla aktif siparis")
    ap.add_argument("--zaman-asimi", type=float, default=7200.0,
                    help="hepsinin sonuclanmasi icin en fazla sure, s (gercek zaman, --hiz ile bolunur)")
    ap.add_argument("--oto-stok", choices=("acik", "kapali"), default="acik",
                    help="AUTO_RESTOCK coil'i (acik: hepsi teslim edilmeli)")
    ap.add_argument("--hiz", type=float, default=1.0,
                    help="simulator hizi (modbus_sim --hiz ile ayni); kartta 1")
    ap.add_argument("--rapor", type=float, default=30.0, help="durum satiri araligi, s")
    arg = ap.parse_args()

    hiz = max(arg.hiz, 1.0)
    aralik = arg.aralik / hiz
    zaman_asimi = arg.zaman_asimi / hiz
    dizi = siparis_dizisi(arg.tohum, arg.adet)
    arda_beklenen = sum(1 for _, km in dizi if km <= ARDA_KM_AZAMI)

    print(f"HANGAR-3 F4 siparis testi -> {arg.ip}:{arg.port}, {arg.adet} siparis, tohum {arg.tohum}, "
          f"oto stok {arg.oto_stok}, hiz {hiz:g}x")
    print(f"  siparis dizisi: {arda_beklenen} ArdaKargo (<= {ARDA_KM_AZAMI} km), "
          f"{arg.adet - arda_beklenen} diger kargo; sku sayilari "
          f"{[sum(1 for s, _ in dizi if s == k) for k in range(len(SKU_ADI))]}")
    try:
        m = Istemci(arg.ip, arg.port)
    except OSError as h:
        print(f"Baglanti kurulamadi: {h}")
        return 2

    r = Rapor()
    iz = Izleyici(m)
    eski_oto = None
    try:
        sistem = m.input_oku(0, 22)
        if sistem[IN_SISTEM_DURUMU] != 1:
            print(f"On kosul: sistem {SISTEM.get(sistem[IN_SISTEM_DURUMU], '?')}, RUN olmali "
                  "(E-STOP sonrasi kart resetlenmeli).")
            return 2
        d = iz.oku()
        if d[AKTIF_SIPARIS] != 0:
            print(f"On kosul: {d[AKTIF_SIPARIS]} aktif siparis var; once bitmeleri beklenmeli "
                  "(sayaclar farkla olculur).")
            return 2
        print(f"  {sistem[IN_ROBOT_SAYISI]} robot, baslangicta {d[URUN_AKTIF]} urun, stok {d[STOK:STOK + 6]}, "
              f"onceki siparis {d[SIP_ALINAN]}")

        eski_oto = m.bitler(1, COIL_AUTO_RESTOCK, 1)[0]
        m.coil_yaz(COIL_AUTO_RESTOCK, arg.oto_stok == "acik")

        verilen, dolu, gecersiz, cevapsiz = 0, 0, 0, 0
        siparisler = {}         # id -> sku, km, sonuc
        t0 = time.monotonic()
        son_siparis = -1e9
        son_rapor = 0.0
        son_tablo = 0.0
        print("Siparisler veriliyor ve izleniyor")
        while True:
            simdi = time.monotonic()
            t = simdi - t0
            d = iz.oku()
            aktif = d[AKTIF_SIPARIS]
            if d[OTOMATIK_STOK] != (1 if arg.oto_stok == "acik" else 0):
                m.coil_yaz(COIL_AUTO_RESTOCK, arg.oto_stok == "acik")
            if verilen < arg.adet and (simdi - son_siparis) >= aralik and aktif < arg.aktif:
                sku, km = dizi[verilen]
                sonuc, sid = siparis_ver(m, iz, sku, km, 1.0)
                son_siparis = time.monotonic()
                if sonuc == 1:
                    siparisler[sid] = {"sku": sku, "km": km, "durum": 1}
                    verilen += 1
                elif sonuc == 2:
                    dolu += 1           # tablo dolu: ayni siparis sonra yeniden
                elif sonuc is None:
                    cevapsiz += 1
                else:
                    gecersiz += 1
                    verilen += 1        # gecersiz: atlanir (olmamali)
            if simdi - son_tablo >= 0.5 or verilen == arg.adet:
                son_tablo = simdi
                for sid, s in siparis_tablosu(m).items():
                    if sid in siparisler and s["durum"] in (4, 5) and siparisler[sid]["durum"] not in (4, 5):
                        siparisler[sid].update(s)
            if t - son_rapor >= arg.rapor:
                son_rapor = t
                print(durum_satiri(t, iz, verilen, arg.adet))
            if sistem_durumu_bozuk(m):
                print("  Sistem RUN durumundan cikti (E-STOP?); test durduruluyor.")
                break
            sonuclanan = iz.fark(SIP_TESLIM) + iz.fark(SIP_BASARISIZ)
            if verilen == arg.adet and sonuclanan >= len(siparisler) and iz.son[AKTIF_SIPARIS] == 0:
                break
            if t > zaman_asimi:
                print(f"  Zaman asimi ({zaman_asimi:.0f} s)")
                break
            time.sleep(0.2)

        sure = time.monotonic() - t0
        # son siparislerin sonucunu tablodan bir kez daha topla
        for sid, s in siparis_tablosu(m).items():
            if sid in siparisler and s["durum"] in (4, 5):
                siparisler[sid].update(s)
        iz.oku()
        print(durum_satiri(sure, iz, verilen, arg.adet))
        son = iz.son

        biten = [s for s in siparisler.values() if s["durum"] in (4, 5)]
        teslim_edilen = [s for s in biten if s["durum"] == 4]
        sureler = sorted(s["sure"] for s in teslim_edilen)
        print(f"Sonuc ({sure:.0f} s gercek zaman, ~{sure * hiz:.0f} s robot zamani)")
        if sureler:
            print(f"  siparis suresi (robot zamani): min {sureler[0]} / medyan {sureler[len(sureler) // 2]} / "
                  f"maks {sureler[-1]} s; tablodan izlenen {len(biten)}/{len(siparisler)}")
        basarisizlar = [s for s in biten if s["durum"] == 5]
        if basarisizlar:
            nedenler = {}
            for s in basarisizlar:
                ad = SIP_NEDEN.get(s["neden"], "?")
                nedenler[ad] = nedenler.get(ad, 0) + 1
            print(f"  basarisiz {len(basarisizlar)}: " + ", ".join(f"{a} {n}" for a, n in nedenler.items()))
            for s in basarisizlar[:5]:
                print(f"    sku {SKU_ADI[s['sku']]} {s['km']} km, neden {SIP_NEDEN.get(s['neden'], '?')}, "
                      f"{s['sure']} s")
            if len(basarisizlar) > 5:
                print(f"    ... {len(basarisizlar) - 5} tane daha")
        print(f"  urun: gelen {son[URUN_GELEN]} (komutla {iz.fark(GIRIS_KOMUT)}, otomatik {iz.fark(GIRIS_OTO)}), "
              f"aktif {son[URUN_AKTIF]}, iade {son[URUN_IADE]}, bozuk bildirim {iz.fark(BOZUK_BILDIRIM)}; "
              f"fencing red {iz.fark(FENCING_RED)}, kaynak red {iz.fark(KAYNAK_RED)}, "
              f"rez engellenen {iz.fark(REZ_ENGELLENEN)}, kilit zaman asimi {iz.fark(KILIT_ZAMAN_ASIMI)}, "
              f"gonderim dusen {iz.fark(GONDERIM_DUSEN)}")
        print(f"  oncelik: yaslanma {iz.fark(YASLANMA)} kademe, askiya alinan {iz.fark(ASKIYA)} is, "
              f"en uzun bekleme {son[EN_UZUN_BEKLEME_S]} s (HAZMAT {son[EN_UZUN_HAZMAT_S]} s)")
        print(f"  tablo dolu yeniden deneme {dolu}, cevapsiz komut {cevapsiz}, {iz.ornek} ornek")

        teslim, basarisiz = iz.fark(SIP_TESLIM), iz.fark(SIP_BASARISIZ)
        r.denetle(f"{arg.adet} siparisin hepsi kabul edildi", verilen == arg.adet and gecersiz == 0
                  and len(siparisler) == arg.adet, f"(verilen {verilen}, gecersiz {gecersiz}, cevapsiz {cevapsiz})")
        r.denetle(f"hepsi sonuclandi: teslim {teslim} + basarisiz {basarisiz} = {arg.adet}",
                  teslim + basarisiz == arg.adet and son[AKTIF_SIPARIS] == 0,
                  f"(aktif {son[AKTIF_SIPARIS]})")
        if arg.oto_stok == "acik":
            r.denetle("otomatik giris acik: hepsi teslim edildi", teslim == arg.adet, f"(teslim {teslim})")
        r.denetle("teslim = ArdaKargo + diger kargo",
                  teslim == iz.fark(TESLIM_ARDA) + iz.fark(TESLIM_BASKA))
        if len(biten) == len(siparisler):
            arda = sum(1 for s in teslim_edilen if s["km"] <= ARDA_KM_AZAMI)
            yanlis = [s for s in teslim_edilen if (s["kargo"] == 1) != (s["km"] <= ARDA_KM_AZAMI)]
            r.denetle(f"kargo secimi: <= {ARDA_KM_AZAMI} km ArdaKargo ({arda}), uzagi diger",
                      not yanlis and iz.fark(TESLIM_ARDA) == arda, f"({len(yanlis)} yanlis)")
        else:
            r.denetle("kargo secimi (sayaclarla)", iz.fark(TESLIM_ARDA) <= arda_beklenen and
                      iz.fark(TESLIM_BASKA) <= arg.adet - arda_beklenen)
        r.denetle(f"envanter her ornekte tutarli ({iz.ornek} ornek)", iz.tutarsiz == 0 and son[ENV_TUTARLI] == 1,
                  f"({iz.tutarsiz} tutarsiz)")
        r.denetle("gelen = aktif + teslim + iade",
                  son[URUN_GELEN] == son[URUN_AKTIF] + son[TESLIM_ARDA] + son[TESLIM_BASKA] + son[URUN_IADE],
                  f"({son[URUN_GELEN]} != {son[URUN_AKTIF]} + {son[TESLIM_ARDA]} + {son[TESLIM_BASKA]} + "
                  f"{son[URUN_IADE]})")
        r.denetle("kilit sirasi hic ihlal edilmedi", iz.fark(KILIT_SIRA_IHLALI) == 0,
                  f"({iz.fark(KILIT_SIRA_IHLALI)})")
        r.denetle("CmdQueue komut dusurmedi", iz.fark(KOMUT_DUSEN) == 0 and cevapsiz == 0)
        r.denetle("semaforlar baslangic degerini asmadi (DockSem 2, ChargeSem 2)", not iz.semafor_asimi,
                  f"({iz.semafor_asimi[:3]})")
        r.denetle(f"kontrol tablasi en fazla {K_KAPASITE} urun", iz.k_asimi == 0)
    except (OSError, ValueError, ModbusHatasi, hg.GuvenliHata) as h:
        r.denetle("beklenmeyen hata", False, f"({type(h).__name__}: {h})")
    finally:
        if eski_oto is not None:
            try:
                m.coil_yaz(COIL_AUTO_RESTOCK, bool(eski_oto))
            except (OSError, ValueError, ModbusHatasi):
                pass
        m.kapat()

    print()
    if r.kalan:
        print(f"SONUC: {r.gecen} denetim gecti, {len(r.kalan)} basarisiz:")
        for ad in r.kalan:
            print(f"  - {ad}")
        return 1
    print(f"SONUC: {r.gecen} denetimin hepsi gecti.")
    return 0


def sistem_durumu_bozuk(m):
    return m.input_oku(IN_SISTEM_DURUMU, 1)[0] != 1


if __name__ == "__main__":
    sys.exit(main())
