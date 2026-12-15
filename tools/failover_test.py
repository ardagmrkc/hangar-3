#!/usr/bin/env python3
"""HANGAR-3 F6: ariza devri kabul testi (Modbus TCP, HIL-03 karsiligi).

Karta (varsayilan 192.168.10.2:502, FAULT_INJECT'li debug derlemesi) ya da
PC simulatorune baglanir. Her ariza turu icin (varsayilan COMM, MOTOR,
BATARYA, TAKILI):
  1. iki siparis verir, siparis isini tasiyan (tercihen urunu ustunde) bir
     robot secer,
  2. robota ariza enjekte eder (F7: posta kutusundan SISTEM komutu
     ROBOT_ARIZA = 6, arg1 robot k, arg2 HNG_ARIZA_*),
  3. Dispatcher'in arizayi gormesini (IN 1609 ARIZALI_MASKE bit k) ve isin
     yeni robota atanmasini (IN 1602 DEVIR artar) bekler,
  4. robotun onarilmasini bekler: COMM 5 s, TAKILI 3 s sonra kendini
     toparlar (IN 1612 artar); MOTOR, BATARYA ve kalici ariza (KALICI_COMM,
     KALICI_TAKILI: arg2 | 0x40) ortak hatti dinleyen servis robotunca
     onarilir (IN 1613 ustlenme, 1614 onarim). --elle ile eski davranis:
     test robotu kendisi onarir (arg2 = 0). Sonra Dispatcher'in robotu geri
     almasini bekler (IN 1606 ROBOT_DONEN artar, maske biti kalkar),
  5. siparislerin teslim edilmesini bekler.
F6 kabul olcutu (dokuman s.12-13, 44): "Devir <= 500 ms; her is tam bir
kez bitiyor":
  - devir suresi (Dispatcher'in olctugu tespit -> yeni atama, IN 1607) <= 500 ms;
    yalnizca enjeksiyon aninda isi alabilecek bos robot varsa. Yoksa is
    dokumandaki gibi (s.12 adim 6) PENDING bekler, sure yalnizca yazilir,
  - tespit suresi turune uygun: COMM heartbeat 300 ms (+ yoklama payi),
    MOTOR / BATARYA robotun kendi raporu (aninda), TAKILI kira 1000 ms,
  - her siparis tam bir kez teslim edilir (teslim farki = verilen, basarisiz 0),
  - onarilan robotun eski epoch'lu yazmasi reddedilir (STALE >= 1, zombi
    robot eski isine donemez),
  - envanter her ornekte tutarli.
Iki sure ayri ayri gosterilir:
  - "tespit": PC'den olculur, enjeksiyon istegi -> ARIZALI_MASKE biti
    (Modbus yoklama araligi, --yoklama 20 ms, kadar payla),
  - "devir": dokumandaki tanim (HNG-F-04), tespitten yeni atamaya; Dispatcher
    olcer (IN 1607). Cozunurlugu Dispatcher turu (50 ms): bos uygun robot
    varsa is tespitle ayni turda atanir ve 0 ms gorunur (< 50 ms).
Siparislerin teslimi kartta gercek zamanli birkac dakika surer; beklerken
--rapor saniyede bir siparis / is durumu yazilir.

Simulatorde robot arizasi hep aciktir:
    build/host/modbus_sim 1502 12345 --tlm 0 --bus 0
    python tools/failover_test.py --ip 127.0.0.1 --port 1502
Kartta yalnizca FAULT_INJECT'li derlemede (Debug) acik; Release'de komut
posta kutusu IZIN ile reddeder (IN 1611 = 0).
Test sirasinda arayuzden siparis verilmemeli. Cikis kodu: 0 = gecti,
1 = en az bir denetim basarisiz, 2 = baglanti / on kosul hatasi.
F7 icin cryptography paketi gerekir (tools/hangar_guvenli.py).
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from modbus_test import Istemci, ModbusHatasi, Rapor, robot_coz  # noqa: E402
import hangar_guvenli as hg  # noqa: E402
from siparis_test import (Izleyici, siparis_ver, siparis_tablosu,  # noqa: E402
                          AKTIF_SIPARIS, SIP_TESLIM, SIP_BASARISIZ, URUN_TASINAN)

# ---- ICD (firmware/App/net/regmap.h, proto/hangar_types.h ile ayni) --------
IN_SISTEM_DURUMU, IN_ROBOT_SAYISI = 1, 4
SISTEM = {0: "INIT", 1: "RUN", 2: "ESTOP", 3: "SAFE"}
ROBOT_TABAN, ROBOT_BLOK = 100, 16
SYS_KOMUT_ROBOT_ARIZA = 6

DEVIR, DEVIR_BOYU = 1600, 32
DV_ROBOT_ARIZA, DV_KIRA_DOLDU, DV_DEVIR, DV_KURTARMA = 0, 1, 2, 3
DV_DEVIR_TAMAM, DV_DEVIR_BASARISIZ, DV_ROBOT_DONEN = 4, 5, 6
DV_SON_DEVIR_MS, DV_EN_UZUN_DEVIR_MS, DV_MASKE, DV_STALE, DV_IZINLI = 7, 8, 9, 10, 11
DV_KENDI, DV_SV_USTLEN, DV_SV_ONARIM, DV_SV_EN_UZUN_DS = 12, 13, 14, 15
DV_ROBOT = 16

IS_TABLOSU, IS_AZAMI, IS_BLOK = 1200, 64, 6
IS_DURUM = {0: "BOS", 1: "PENDING", 2: "ASSIGNED", 3: "IN_PROGRESS", 4: "SUSPENDED",
            5: "DONE", 6: "FAILED"}
IS_TUR = {1: "PICK", 2: "INSPECT", 3: "TRANSFER", 4: "LOAD", 5: "COUNT", 6: "RESCUE",
          7: "CHARGE", 8: "EVAC", 9: "IADE", 10: "YERLESTIR"}
IS_TUR_PICK, IS_TUR_TRANSFER = 1, 3
SIP_DURUM = {0: "BOS", 1: "ALINDI", 2: "STOK_BEKLIYOR", 3: "HAZIRLANIYOR", 4: "TESLIM_EDILDI",
             5: "BASARISIZ"}
SIP_ADIM = {0: "SEC", 1: "PICK", 2: "INSPECT", 3: "TRANSFER", 4: "LOAD", 5: "BITTI"}

ARIZA_KALICI = 0x40             # HNG_ARIZA_KALICI: kendini toparlayamaz, servis ister
ARIZA = {"COMM": 3, "MOTOR": 1, "BATARYA": 2, "TAKILI": 4,
         "KALICI_COMM": 3 | ARIZA_KALICI, "KALICI_TAKILI": 4 | ARIZA_KALICI}
KENDI_TOPARLAR = ("COMM", "TAKILI")     # kalici degilse 5 s / 3 s sonra
TESPIT = {0: "-", 1: "HEARTBEAT", 2: "RAPOR", 3: "KIRA"}
TESPIT_BEKLENEN = {"COMM": 1, "MOTOR": 2, "BATARYA": 2, "TAKILI": 3}
# tespit icin ust sinir, ms (yoklama payi ayrica eklenir):
#   COMM: heartbeat 100 ms + olu sayma 300 ms + Dispatcher turu 50 ms
#   MOTOR / BATARYA: robot adimi 50 ms + otobus + tur 50 ms
#   TAKILI: kira yenileme 500 ms araliginda, kira 1000 ms + tur 50 ms
TESPIT_AZAMI_MS = {"COMM": 450, "MOTOR": 150, "BATARYA": 150, "TAKILI": 1100}
DEVIR_AZAMI_MS = 500
HAREKETLI = (0, 1, 2, 3, 4)     # tip: GEZGIN TASIYICI AGIR HAZMAT SAYIM (sabit olmayan)
ROBOT_SERVIS = 7
RDURUM = {0: "IDLE", 1: "MOVING", 2: "WORKING", 3: "CHARGING", 4: "FAULT", 5: "STOPPED"}
CAP_MOVE, CAP_CARRY, CAP_HEAVY, CAP_HAZMAT = 0x01, 0x08, 0x10, 0x20
# siparis tasimasinin istedigi yetenek (dispatcher.c is_yetenegi, envanter.c skular)
SKU_CAPS = (0, 0, CAP_HAZMAT, CAP_HEAVY, 0, 0)
SARJ_ESIGI = 30                 # davranis.h DV_SARJ_ESIGI


def fark(d, d0, i):
    return (d[i] - d0[i]) & 0xFFFF


def bos_uygun(rs, haric, sku):
    """Isi hemen alabilecek bos robotlar (test_devir.c bos_uygun_var karsiligi)."""
    gerek = CAP_MOVE | CAP_CARRY | SKU_CAPS[sku]
    return [r["id"] for r in rs
            if r["id"] != haric and r["tip"] in HAREKETLI and r["durum"] == 0 and r["is"] == 0 and
            r["ariza"] == 0 and r["batarya"] >= SARJ_ESIGI and (r["eff"] & gerek) == gerek]


def robotlar(m, adet):
    bloklar = []
    for ilk in range(0, adet, 7):
        n = min(7, adet - ilk)
        r = m.input_oku(ROBOT_TABAN + ilk * ROBOT_BLOK, n * ROBOT_BLOK)
        bloklar += [robot_coz(r[i * ROBOT_BLOK:(i + 1) * ROBOT_BLOK]) for i in range(n)]
    return bloklar


def is_tablosu(m):
    n = m.input_oku(IS_TABLOSU, 1)[0]
    isler = {}
    for ilk in range(0, min(n, IS_AZAMI), 20):
        k = min(20, n - ilk)
        r = m.input_oku(IS_TABLOSU + 1 + ilk * IS_BLOK, k * IS_BLOK)
        for i in range(k):
            b = r[i * IS_BLOK:(i + 1) * IS_BLOK]
            if b[0] != 0:
                isler[b[0]] = {"tur": b[1] >> 8, "durum": b[1] & 0xFF, "sahip": b[2] >> 8,
                               "siparis": b[3], "urun": b[4]}
    return isler


def devir_oku(m):
    return m.input_oku(DEVIR, DEVIR_BOYU)


def ariza_yaz(m, k, kod):
    """ROBOT_ARIZA (F7: posta kutusu); POSTA_* sonucunu dondurur."""
    return hg.oturum(m).sistem(SYS_KOMUT_ROBOT_ARIZA, k, kod)


def aday_bul(m, adet, siparisler, urunlu):
    """Siparis isini (PICK / TRANSFER) yuruten hareketli robot; urunlu: urunu ustunde."""
    isler = is_tablosu(m)
    for k, r in enumerate(robotlar(m, adet)):
        j = isler.get(r["is"])
        if (j is None or j["sahip"] != r["id"] or j["siparis"] not in siparisler or
                j["tur"] not in (IS_TUR_PICK, IS_TUR_TRANSFER) or r["tip"] not in HAREKETLI or
                r["durum"] not in (1, 2) or r["ariza"] != 0):
            continue
        if (r["urun"] != 0) == urunlu:
            return k, r, j
    return None


def senaryo(m, iz, r, ad, adet, arg, sira):
    kod = ARIZA[ad]
    taban = ad.replace("KALICI_", "")
    kalici = (kod & ARIZA_KALICI) != 0
    pay = arg.yoklama * 1000.0 + 30.0
    print(f"\n[{ad}] ariza senaryosu")
    # 1. is yaratilir
    siparisler = set()
    sku_of = {}
    for sku, km in ((sira % 6, 20), ((sira + 3) % 6, 80)):
        sonuc, sid = siparis_ver(m, iz, sku, km, 1.0)
        if sonuc != 1:
            print(f"  Siparis verilemedi (sonuc {sonuc}); senaryo atlandi.")
            r.denetle(f"{ad}: siparis kabul", False)
            return
        siparisler.add(sid)
        sku_of[sid] = sku
    teslim0, basarisiz0 = iz.fark(SIP_TESLIM), iz.fark(SIP_BASARISIZ)

    # 2. aday: once urunu ustunde (RESCUE), bulunamazsa urunsuz
    aday = None
    son_an = time.monotonic() + arg.aday_sure
    while aday is None and time.monotonic() < son_an:
        aday = aday_bul(m, adet, siparisler, urunlu=True)
        if aday is None and time.monotonic() > son_an - arg.aday_sure / 2:
            aday = aday_bul(m, adet, siparisler, urunlu=False)
        iz.oku()
        time.sleep(arg.yoklama)
    if aday is None:
        r.denetle(f"{ad}: aday robot bulundu", False, f"({arg.aday_sure:.0f} s icinde yok)")
        return
    k, rob, j = aday
    is_id = rob["is"]
    print(f"  robot {rob['id']:02X} (k={k}), is {is_id} {IS_TUR.get(j['tur'], j['tur'])} "
          f"siparis {j['siparis']}, urun {rob['urun'] or '-'}, epoch {rob['epoch']}")

    bos = bos_uygun(robotlar(m, adet), rob["id"], sku_of.get(j["siparis"], 0))
    print(f"  enjeksiyon aninda isi alabilecek bos robot: "
          f"{', '.join('%02X' % b for b in bos) if bos else 'YOK (is bekleyecek)'}")
    d0 = devir_oku(m)
    t0 = time.perf_counter()
    p = ariza_yaz(m, k, kod)
    if p != hg.TAMAM:
        r.denetle(f"{ad}: ariza komutu kabul", False, f"({hg.SONUC.get(p, p)})")
        return

    # 3. tespit ve devir
    t_tespit = None
    t_devir = None
    d = d0
    son_an = time.monotonic() + arg.devir_sure
    while time.monotonic() < son_an:
        d = devir_oku(m)
        simdi = (time.perf_counter() - t0) * 1000.0
        if t_tespit is None and (d[DV_MASKE] >> k) & 1:
            t_tespit = simdi
        if t_tespit is not None and ((d[DV_DEVIR] - d0[DV_DEVIR]) & 0xFFFF) != 0:
            t_devir = simdi
            break
        if ((d[DV_DEVIR_TAMAM] - d0[DV_DEVIR_TAMAM]) & 0xFFFF) != 0 and t_tespit is not None:
            t_devir = simdi         # urun hedefteydi: is tamam sayildi, atama yok
            break
        iz.oku()
        time.sleep(arg.yoklama)
    tespit = d[DV_ROBOT + k] >> 8
    devir_ms = d[DV_SON_DEVIR_MS]
    print(f"  tespit: enjeksiyondan {('%.0f ms' % t_tespit) if t_tespit is not None else 'YOK'} sonra "
          f"({TESPIT.get(tespit, tespit)}); yeni atama PC'de "
          f"{('%.0f ms' % t_devir) if t_devir is not None else 'YOK'} sonra goruldu")
    print(f"  devir (tespit -> yeni atama, Dispatcher olcer): "
          f"{'< 50 ms (tespitle ayni turda atandi)' if devir_ms == 0 else '%d ms' % devir_ms}; "
          f"kurtarma +{(d[DV_KURTARMA] - d0[DV_KURTARMA]) & 0xFFFF}, "
          f"kira +{(d[DV_KIRA_DOLDU] - d0[DV_KIRA_DOLDU]) & 0xFFFF}")
    r.denetle(f"{ad}: Dispatcher arizayi gordu ({TESPIT.get(TESPIT_BEKLENEN[taban])})",
              t_tespit is not None and tespit == TESPIT_BEKLENEN[taban],
              f"(tespit {TESPIT.get(tespit, tespit)})")
    if t_tespit is not None:
        r.denetle(f"{ad}: tespit <= {TESPIT_AZAMI_MS[taban]} ms (+{pay:.0f} ms yoklama payi)",
                  t_tespit <= TESPIT_AZAMI_MS[taban] + pay, f"({t_tespit:.0f} ms)")
    r.denetle(f"{ad}: is devredildi", t_devir is not None)
    if t_devir is not None and fark(d, d0, DV_DEVIR) != 0:
        if bos:
            r.denetle(f"{ad}: devir (tespit -> yeni atama) <= {DEVIR_AZAMI_MS} ms",
                      d[DV_SON_DEVIR_MS] <= DEVIR_AZAMI_MS, f"({d[DV_SON_DEVIR_MS]} ms)")
        else:
            print(f"  uygun bos robot yoktu: is {d[DV_SON_DEVIR_MS]} ms PENDING bekledi "
                  f"(dokuman s.12 adim 6; {DEVIR_AZAMI_MS} ms siniri uygulanmaz)")
        yeni = is_tablosu(m).get(is_id)
        if yeni is not None:
            print(f"  is {is_id}: {IS_TUR.get(yeni['tur'], yeni['tur'])} {IS_DURUM.get(yeni['durum'])}, "
                  f"yeni sahip {yeni['sahip']:02X}")
            r.denetle(f"{ad}: yeni sahip baska robot", yeni["sahip"] not in (0, rob["id"]))

    # 4. onarim: kendini toparlar, servis robotu onarir ya da (--elle) test
    #    onarir. Zombi robot eski isine donemez, Dispatcher onu geri alir.
    stale0 = d[DV_STALE]
    if arg.elle:
        nasil, sure = "elle (test)", 3.0
        ariza_yaz(m, k, 0)
    elif (taban in KENDI_TOPARLAR) and not kalici:
        nasil, sure = "kendini toparlama", 10.0
    else:
        nasil, sure = "servis robotu", arg.onarim_sure
    print(f"  onarim bekleniyor: {nasil} (en cok {sure:.0f} s)")
    t4 = time.monotonic()
    son_an = t4 + sure
    son_rapor = t4
    while time.monotonic() < son_an:
        d = devir_oku(m)
        if not (d[DV_MASKE] >> k) & 1 and fark(d, d0, DV_ROBOT_DONEN) != 0:
            break
        if (nasil == "servis robotu") and (time.monotonic() - son_rapor >= arg.rapor):
            son_rapor = time.monotonic()
            sv = [f"{s['id']:02X} {RDURUM.get(s['durum'], s['durum'])}"
                  f"{(' -> %d' % s['hedef']) if s['hedef'] != 0xFFFF else ''}"
                  for s in robotlar(m, adet) if s["tip"] == ROBOT_SERVIS]
            print(f"    t={time.monotonic() - t4:4.0f} s  ustlenme +{fark(d, d0, DV_SV_USTLEN)}; "
                  f"servis robotlari: {', '.join(sv) or '-'}")
        iz.oku()
        time.sleep(max(arg.yoklama, 0.1))
    onarim_s = (time.perf_counter() - t0)
    rob2 = robotlar(m, adet)[k]
    print(f"  onarim: enjeksiyondan {onarim_s:.1f} s sonra; kendini toparlama +{fark(d, d0, DV_KENDI)}, "
          f"servis ustlenme +{fark(d, d0, DV_SV_USTLEN)}, onarim +{fark(d, d0, DV_SV_ONARIM)}, "
          f"en uzun servis {d[DV_SV_EN_UZUN_DS] / 10:.1f} s")
    r.denetle(f"{ad}: onarilan robot geri alindi", not (d[DV_MASKE] >> k) & 1 and
              fark(d, d0, DV_ROBOT_DONEN) == 1)
    if nasil == "kendini toparlama":
        r.denetle(f"{ad}: robot kendini toparladi (IN 1612)",
                  fark(d, d0, DV_KENDI) == 1 and fark(d, d0, DV_SV_ONARIM) == 0)
    elif nasil == "servis robotu":
        r.denetle(f"{ad}: servis robotu onardi (IN 1613-1614)",
                  fark(d, d0, DV_SV_ONARIM) == 1 and fark(d, d0, DV_SV_USTLEN) >= 1 and
                  fark(d, d0, DV_KENDI) == 0,
                  f"(ustlenme +{fark(d, d0, DV_SV_USTLEN)}, onarim +{fark(d, d0, DV_SV_ONARIM)})")
    r.denetle(f"{ad}: zombi robot eski isine donmedi", rob2["is"] != is_id and rob2["ariza"] == 0,
              f"(is {rob2['is']}, ariza {rob2['ariza']})")
    if rob["epoch"] != 0:
        r.denetle(f"{ad}: eski epoch'lu yazma reddedildi (STALE)",
                  ((d[DV_STALE] - stale0) & 0xFFFF) >= 1 or ((d[DV_STALE] - d0[DV_STALE]) & 0xFFFF) >= 1,
                  f"(STALE {d0[DV_STALE]} -> {d[DV_STALE]})")

    # 5. siparisler tam bir kez teslim (kartta birkac dakika; ilerleme yazilir)
    print(f"  siparislerin teslimi bekleniyor (en cok {arg.teslim_sure:.0f} s; her {arg.rapor:.0f} s'de durum)")
    t5 = time.monotonic()
    son_an = t5 + arg.teslim_sure
    son_rapor = t5
    while time.monotonic() < son_an:
        tablo = siparis_tablosu(m)
        bitti = all(s not in tablo or tablo[s]["durum"] in (4, 5) for s in siparisler)
        iz.oku()
        if bitti and iz.son[AKTIF_SIPARIS] == 0:
            break
        if time.monotonic() - son_rapor >= arg.rapor:
            son_rapor = time.monotonic()
            isler = is_tablosu(m)
            parca = []
            for s in sorted(siparisler):
                sp = tablo.get(s)
                durum = SIP_DURUM.get(sp["durum"], sp["durum"]) if sp else "-"
                adim = SIP_ADIM.get(sp["adim"], sp["adim"]) if sp else "-"
                isi = [f"is {i} {IS_TUR.get(j['tur'], j['tur'])} {IS_DURUM.get(j['durum'], j['durum'])}"
                       f"{(' robot %02X' % j['sahip']) if j['sahip'] else ''}"
                       for i, j in isler.items() if j["siparis"] == s]
                parca.append(f"siparis {s}: {durum} / {adim}" + (f" ({', '.join(isi)})" if isi else ""))
            print(f"    t={time.monotonic() - t5:4.0f} s  " + "; ".join(parca))
        time.sleep(0.2)
    teslim = iz.fark(SIP_TESLIM) - teslim0
    basarisiz = iz.fark(SIP_BASARISIZ) - basarisiz0
    print(f"  siparisler: teslim {teslim}, basarisiz {basarisiz} / {len(siparisler)} "
          f"({time.monotonic() - t5:.0f} s)")
    r.denetle(f"{ad}: her siparis tam bir kez teslim", teslim == len(siparisler) and basarisiz == 0,
              f"(teslim {teslim}, basarisiz {basarisiz})")
    r.denetle(f"{ad}: devir basarisiz yok",
              ((d[DV_DEVIR_BASARISIZ] - d0[DV_DEVIR_BASARISIZ]) & 0xFFFF) == 0)


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 F6: ariza devri kabul testi (Modbus TCP)")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("--port", type=int, default=502, help="Modbus TCP portu")
    ap.add_argument("--turler", default="COMM,MOTOR,BATARYA,TAKILI",
                    help="virgulle ariza turleri: " + ",".join(ARIZA))
    ap.add_argument("--yoklama", type=float, default=0.02, help="devir blogu yoklama araligi, s")
    ap.add_argument("--aday-sure", type=float, default=60.0, help="aday robot bekleme, s")
    ap.add_argument("--devir-sure", type=float, default=60.0,
                    help="tespit + devir bekleme, s (bos uygun robot yoksa is bekler)")
    ap.add_argument("--onarim-sure", type=float, default=300.0, help="servis robotu onarimi icin, s")
    ap.add_argument("--elle", action="store_true",
                    help="robotu test onarsin (arg2 = 0); kendini toparlama / servis beklenmez")
    ap.add_argument("--teslim-sure", type=float, default=900.0, help="siparislerin teslimi icin, s")
    ap.add_argument("--rapor", type=float, default=10.0, help="teslim beklenirken durum satiri araligi, s")
    arg = ap.parse_args()

    turler = [t.strip().upper() for t in arg.turler.split(",") if t.strip()]
    if any(t not in ARIZA for t in turler):
        print(f"Bilinmeyen ariza turu: {turler}")
        return 2
    print(f"HANGAR-3 F6 ariza devri testi -> {arg.ip}:{arg.port}, turler {turler}")
    try:
        m = Istemci(arg.ip, arg.port)
    except OSError as h:
        print(f"Baglanti kurulamadi: {h}")
        return 2

    r = Rapor()
    iz = Izleyici(m)
    try:
        sistem = m.input_oku(0, 22)
        if sistem[IN_SISTEM_DURUMU] != 1:
            print(f"On kosul: sistem {SISTEM.get(sistem[IN_SISTEM_DURUMU], '?')}, RUN olmali.")
            return 2
        d = devir_oku(m)
        if d[DV_IZINLI] != 1:
            print("On kosul: robot arizasi bu derlemede kapali (IN 1611 = 0); kartta "
                  "FAULT_INJECT'li Debug derlemesi gerekir.")
            r.denetle("izin yokken ROBOT_ARIZA -> IZIN", ariza_yaz(m, 0, 3) == hg.IZIN)
            return 2
        if d[DV_MASKE] != 0:
            print(f"On kosul: arizali robot var (maske {d[DV_MASKE]:#06x}).")
            return 2
        iz.oku()
        if iz.son[AKTIF_SIPARIS] != 0:
            print(f"On kosul: {iz.son[AKTIF_SIPARIS]} aktif siparis var; once bitmeleri beklenmeli.")
            return 2
        adet = sistem[IN_ROBOT_SAYISI]
        print(f"  {adet} robot; devir sayaclari: ariza {d[DV_ROBOT_ARIZA]}, devir {d[DV_DEVIR]}, "
              f"en uzun devir {d[DV_EN_UZUN_DEVIR_MS]} ms, STALE {d[DV_STALE]}")

        print("\nGecersiz komutlar (posta kutusu DEGER)")
        r.denetle("robot k >= 16", ariza_yaz(m, 16, 3) == hg.DEGER)
        r.denetle("ariza kodu >= 5", ariza_yaz(m, 0, 5) == hg.DEGER)
        r.denetle("yalniz KALICI bayragi (0x40)", ariza_yaz(m, 0, ARIZA_KALICI) == hg.DEGER)

        for i, t in enumerate(turler):
            senaryo(m, iz, r, t, adet, arg, i)

        d = devir_oku(m)
        print(f"\nOzet: ariza {d[DV_ROBOT_ARIZA]}, kira {d[DV_KIRA_DOLDU]}, devir {d[DV_DEVIR]}, "
              f"kurtarma {d[DV_KURTARMA]}, devir tamam {d[DV_DEVIR_TAMAM]}, basarisiz "
              f"{d[DV_DEVIR_BASARISIZ]}, donen {d[DV_ROBOT_DONEN]}, en uzun devir "
              f"{d[DV_EN_UZUN_DEVIR_MS]} ms, STALE {d[DV_STALE]}; kendini toparlama {d[DV_KENDI]}, "
              f"servis ustlenme {d[DV_SV_USTLEN]}, onarim {d[DV_SV_ONARIM]}, en uzun servis "
              f"{d[DV_SV_EN_UZUN_DS] / 10:.1f} s; tasinan urun {iz.son[URUN_TASINAN]}")
        r.denetle("envanter her ornekte tutarli", iz.tutarsiz == 0, f"({iz.tutarsiz}/{iz.ornek})")
        r.denetle("sonda arizali robot yok", d[DV_MASKE] == 0, f"(maske {d[DV_MASKE]:#06x})")
    except (OSError, ValueError, ModbusHatasi, hg.GuvenliHata) as h:
        print(f"Baglanti / protokol hatasi: {h}")
        return 2
    finally:
        m.kapat()

    print(f"\nSonuc: {r.gecen} gecti, {len(r.kalan)} basarisiz")
    for ad in r.kalan:
        print(f"  - {ad}")
    return 0 if not r.kalan else 1


if __name__ == "__main__":
    sys.exit(main())
