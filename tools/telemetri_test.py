#!/usr/bin/env python3
"""HANGAR-3 F3/F4: telemetri ve robot otobusu kabul testi.

Kart (ya da PC simulatoru) UDP 5001'e TELEMETRY (0x02, varsayilan 500 Hz:
TELEM_PERIOD_MS 2, robotun her 2 ms'lik adimi; dokuman 10 Hz der),
UDP 5002'ye robot otobusu aynasini (her robottan 10 Hz HEARTBEAT, E-STOP)
yollar. Betik iki portu dinler, Modbus'tan filoyu okur ve dogrular:
  - cerceve: SYNC A5 5A, VER 02, CRC-16/CCITT-FALSE, LEN = 26 x robot sayisi
  - F7: FLAGS.AUTH ve GMAC etiketi oturum anahtariyla tutuyor; bir bit ya da
    sayac degisirse tutmuyor (PSK secrets.h'den, hangar_guvenli.py)
  - telemetri: periyot ve jitter, SEQ boslugu (kayip), robot id'leri, konum
    F4 haritasinin icinde, z tip sinirinda, hiz v_max altinda, robotlar
    hareketli (F4: is / devriye / sarj), MOVE yetenegi olmayanlar yatayda yerinde
  - otobus: her robottan ~10 Hz heartbeat, robot basina SEQ suruyor
  - Modbus: HB_AGE < 300 ms, TELEM_PERIOD_MS 200 -> 5 Hz,
    TELEMETRY_ENABLE 0 -> akis durur, 1 -> geri gelir
  - --estop: E-STOP cercevesi 5002'de gorunur, butun robotlar STOPPED, hiz 0,
    konumlar donar (E-STOP kartta reset ile kalkar!)
Yalnizca --ip adresinden gelen UDP paketleri sayilir (GUI'deki kaynak
filtresi gibi): kart ve simulator ayni anda yayin yapsa da akislar karismaz;
baska adresten gelenler sayilip yazdirilir.
Modbus istemcisi modbus_test.py'den; --tohum (F7: FILO_URET, posta kutusu)
icin cryptography paketi gerekir.

Ornekler:
    python tools/telemetri_test.py                               # kart
    python tools/telemetri_test.py --ip 127.0.0.1 --port 1502    # simulator
    python tools/telemetri_test.py --tohum 73                    # 16 robotluk filo
    python tools/telemetri_test.py --estop                       # E-STOP (reset gerekir!)
Cikis kodu: 0 = butun denetimler gecti, 1 = en az biri basarisiz.

Windows'ta kart paketleri icin "Ethernet 2" agi Ozel (Private) olmali ve
UDP 5001-5003'e gelen izin kurali bulunmali (bkz. README, F3).
Testin degistirdigi TELEM_PERIOD_MS ve TELEMETRY_ENABLE sonunda eski
degerine doner; --tohum ile yazilan tohum ise kalir (filo onunla calisir).
"""
import argparse
import os
import select
import socket
import statistics
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hangar_guvenli as hg  # noqa: E402
from modbus_test import (COIL_ESTOP, COIL_TELEM, DEPO, DURUM, HR_SEED, HR_TELEM,  # noqa: E402
                         IN_SISTEM_BOYU, ROBOT_BLOK, TIP, Istemci, ModbusHatasi, Rapor,
                         robot_coz, robot_tablosu, u32)

# ---- Cerceve (firmware/App/proto/hangar_types.h, docs/icd.md) --------------
SYNC = b"\xA5\x5A"
VER = 0x02
BASLIK, CRC_BOYU, ETIKET = 12, 2, 16
BAYRAK_AUTH = 0x01
TIP_HB, TIP_TLM, TIP_ESTOP = 0x01, 0x02, 0x7F
DUGUM_PC, DUGUM_STM32, ROBOT_ILK, HERKES = 0x00, 0x01, 0x10, 0xFF
KAYIT = 26
TELEM_VARSAYILAN_MS = 2         # REG_TELEM_PERIYOT_VARSAYILAN (500 Hz)
KAYIT_YAPISI = struct.Struct(">BBiiihhhBBHH")
DURUM_STOPPED = 5

# ---- Robot tipleri (firmware/App/fleet/davranis.c, F4; 7 = SERVIS, F6) ------
V_YATAY = {0: 2000, 1: 1500, 2: 800, 3: 1000, 4: 2500, 5: 0, 6: 0, 7: 1500}
V_DIKEY = {0: 0, 1: 1000, 2: 750, 3: 750, 4: 1500, 5: 0, 6: 500, 7: 0}
Z_AZAMI = {0: 0, 1: 4500, 2: 3000, 3: 3000, 4: 6000, 5: 0, 6: 1500, 7: 0}
CAP_MOVE = 0x0001
# F4 haritasi (firmware/App/fleet/harita.h): hucre 2500 mm, sutun -1..30,
# satir -1..10 (dis halka dahil; GIRIS ve TESLIM dis halkada).
HUCRE_MM = 2500
X_ARALIGI = (-1 * HUCRE_MM, 31 * HUCRE_MM)
Y_ARALIGI = (-1 * HUCRE_MM, 11 * HUCRE_MM)


def crc16(veri):
    """CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF); "123456789" -> 0x29B1."""
    crc = 0xFFFF
    for b in veri:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cerceve_coz(b):
    """HANGAR cercevesi -> dict; bozuksa ValueError (nedeniyle)."""
    if len(b) < BASLIK + CRC_BOYU:
        raise ValueError(f"kisa ({len(b)} bayt)")
    if b[:2] != SYNC:
        raise ValueError(f"SYNC {b[:2].hex()}")
    if b[2] != VER:
        raise ValueError(f"VER {b[2]:#04x}")
    tip, src, dst, bayrak = b[3], b[4], b[5], b[6]
    sira, ln = struct.unpack_from(">HH", b, 8)
    beklenen = BASLIK + ln + CRC_BOYU + (ETIKET if bayrak & BAYRAK_AUTH else 0)
    if len(b) != beklenen:
        raise ValueError(f"boy {len(b)}, LEN {ln} ile {beklenen} olmali")
    crc = struct.unpack_from(">H", b, BASLIK + ln)[0]
    if crc16(b[2:BASLIK + ln]) != crc:
        raise ValueError("CRC")
    return {"tip": tip, "src": src, "dst": dst, "bayrak": bayrak, "sira": sira,
            "yuk": b[BASLIK:BASLIK + ln], "ham": bytes(b)}


def kayitlar(yuk):
    alanlar = ("id", "durum", "x", "y", "z", "vx", "vy", "vz", "batarya", "ariza", "is", "epoch")
    return [dict(zip(alanlar, KAYIT_YAPISI.unpack_from(yuk, i)))
            for i in range(0, len(yuk) - len(yuk) % KAYIT, KAYIT)]


class Dinleyici:
    """UDP 5001 (telemetri) ve 5002 (otobus aynasi) alicisi."""

    def __init__(self, bag_ip, tlm_port, bus_port, kaynak):
        self.soketler = {}
        self.kaynak = kaynak
        self.yabanci = {}
        for ad, port in (("tlm", tlm_port), ("bus", bus_port)):
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
            s.bind((bag_ip, port))
            s.setblocking(False)
            self.soketler[s] = ad

    def kapat(self):
        for s in self.soketler:
            s.close()

    def bosalt(self):
        for s in self.soketler:
            try:
                while True:
                    s.recv(2048)
            except (BlockingIOError, ConnectionResetError):
                pass

    def topla(self, sure):
        """sure saniye boyunca gelenler: {"tlm": [(t, cerceve)], "bus": [...], "bozuk": [...]}"""
        sonuc = {"tlm": [], "bus": [], "bozuk": []}
        bitis = time.perf_counter() + sure
        while True:
            kalan = bitis - time.perf_counter()
            if kalan <= 0:
                break
            hazir, _, _ = select.select(list(self.soketler), [], [], kalan)
            for s in hazir:
                try:
                    veri, gonderen = s.recvfrom(2048)
                except (BlockingIOError, ConnectionResetError):
                    continue
                t = time.perf_counter()
                if self.kaynak is not None and gonderen[0] != self.kaynak:
                    self.yabanci[gonderen[0]] = self.yabanci.get(gonderen[0], 0) + 1
                    continue
                try:
                    sonuc[self.soketler[s]].append((t, cerceve_coz(veri)))
                except ValueError as h:
                    sonuc["bozuk"].append((self.soketler[s], str(h), veri[:16].hex()))
        return sonuc


def filo_oku(m):
    regs = robot_tablosu(m)
    return [robot_coz(regs[k * ROBOT_BLOK:(k + 1) * ROBOT_BLOK]) for k in range(16)]


def periyot_ozeti(zamanlar):
    araliklar = [(b - a) * 1000 for a, b in zip(zamanlar, zamanlar[1:])]
    if not araliklar:
        return None
    return {"ort": statistics.fmean(araliklar), "medyan": statistics.median(araliklar),
            "min": min(araliklar), "maks": max(araliklar),
            "sapma": statistics.pstdev(araliklar), "araliklar": araliklar}


def guvenlik_duvari_ipucu(ip):
    if ip.startswith("127."):
        print("    Simulator UDP'yi 127.0.0.1:5001/5002'ye yollar; baska bir program bu"
              " portlari tutuyor olabilir.")
        return
    print("    Ipucu: Windows guvenlik duvari UDP'yi sessizce dusurur. Yonetici PowerShell'de:")
    print('      Get-NetConnectionProfile   (kartin bagli oldugu ag "Private" olmali)')
    print('      Set-NetConnectionProfile -InterfaceAlias "Ethernet 2" -NetworkCategory Private')
    print('      New-NetFirewallRule -DisplayName "HANGAR-3 UDP 5001-5003" -Direction Inbound'
          ' -Protocol UDP -LocalPort 5001-5003 -Action Allow -Profile Private')
    print("    Arayuz adi farkliysa: Get-NetIPAddress -IPAddress 192.168.10.1")


def gmac_testi(r, gv, tlm):
    """F7: telemetri AUTH bayragini ve GMAC etiketini tasir; etiket bu
    oturumun anahtari ve 32 bit sayaciyla tutar; bir bit degisirse tutmaz."""
    gv.yenile()
    sonraki = gv.sayaclar()["tlm_sayac"]
    if not gv.hazir:
        r.denetle("guvenli oturum hazir (SECURE_SESSION_READY)", False)
        return
    auth = all(c["bayrak"] & BAYRAK_AUTH for _, c in tlm)
    r.denetle("TELEMETRY FLAGS.AUTH = 1, CRC'den sonra 16 bayt etiket", auth)
    tutan = sum(gv.tlm_dogrula(c["ham"], c["sira"], sonraki) for _, c in tlm)
    r.denetle("GMAC etiketi tutuyor (oturum anahtari, nonce yonu 03)", tutan == len(tlm),
              f"({tutan}/{len(tlm)}, sonraki sayac {sonraki})")
    if not tlm:
        return
    c = tlm[-1][1]
    bozuk = bytearray(c["ham"])
    bozuk[BASLIK + 1] ^= 0x01                       # ilk robotun durum bayti
    r.denetle("kurcalanmis cerceve (1 bit) dogrulanmaz",
              not gv.tlm_dogrula(bytes(bozuk), c["sira"], sonraki))
    r.denetle("baska sayacla (yeniden oynatma) dogrulanmaz",
              not hg.tlm_dogrula(gv.anahtar, gv.sid, c["ham"],
                                 hg.tlm_sayaci(c["sira"], sonraki) + 0x10000))


def telemetri_testi(r, d, filo, robot_sayisi, periyot_ms, sure, ip, gv):
    print(f"Telemetri (UDP 5001) ve otobus aynasi (UDP 5002), {sure:.0f} s dinleniyor")
    d.bosalt()
    g = d.topla(sure)
    tlm, bus = g["tlm"], g["bus"]
    print(f"    {len(tlm)} telemetri, {len(bus)} otobus cercevesi, {len(g['bozuk'])} bozuk")
    if d.yabanci:
        print("    baska adresten gelip yok sayilan: "
              + ", ".join(f"{a} {n} paket" for a, n in sorted(d.yabanci.items())))
    for port, neden, bas in g["bozuk"][:5]:
        print(f"      bozuk ({port}): {neden}  {bas}")
    r.denetle("telemetri geliyor", len(tlm) > 0)
    if not tlm:
        guvenlik_duvari_ipucu(ip)
        return
    r.denetle("bozuk cerceve yok (SYNC, VER, LEN, CRC)", not g["bozuk"])

    basliklar = all(c["tip"] == TIP_TLM and c["src"] == DUGUM_STM32 and c["dst"] == DUGUM_PC
                    and (c["bayrak"] & ~BAYRAK_AUTH) == 0 for _, c in tlm)
    r.denetle("TELEMETRY basligi: TYPE 02, SRC 01, DST 00", basliklar)
    gmac_testi(r, gv, tlm)
    r.denetle(f"LEN = 26 x {robot_sayisi} = {26 * robot_sayisi}",
              all(len(c["yuk"]) == KAYIT * robot_sayisi for _, c in tlm),
              f"({sorted({len(c['yuk']) for _, c in tlm})})")

    p = periyot_ozeti([t for t, _ in tlm])
    if p:
        hz = 1000.0 / p["ort"]
        print(f"    periyot ort {p['ort']:.1f} / medyan {p['medyan']:.1f} / min {p['min']:.1f} / "
              f"maks {p['maks']:.1f} ms, sapma {p['sapma']:.1f} ms ({hz:.2f} Hz)")
        r.denetle(f"ortalama periyot {periyot_ms} ms (+-5%)",
                  abs(p["ort"] - periyot_ms) <= 0.05 * periyot_ms, f"({p['ort']:.1f} ms)")
        yakin = sum(abs(a - periyot_ms) <= 20 for a in p["araliklar"]) / len(p["araliklar"])
        r.denetle("araliklarin >= %95'i periyot +-20 ms", yakin >= 0.95, f"({yakin * 100:.1f}%)")

    siralar = [c["sira"] for _, c in tlm]
    bosluk = sum(((b - a) & 0xFFFF) - 1 for a, b in zip(siralar, siralar[1:]))
    r.denetle("SEQ ardisik (kayip telemetri yok)", bosluk == 0, f"({bosluk} kayip)")

    # Kayitlar
    beklenen_id = [ROBOT_ILK + k for k in range(robot_sayisi)]
    seriler = {k: [] for k in range(robot_sayisi)}
    id_tamam, sinir_tamam, hiz_tamam = True, True, True
    for t, c in tlm:
        ks = kayitlar(c["yuk"])
        if [k["id"] for k in ks] != beklenen_id:
            id_tamam = False
            continue
        for i, k in enumerate(ks):
            tip = filo[i]["tip"]
            if not (X_ARALIGI[0] <= k["x"] < X_ARALIGI[1] and Y_ARALIGI[0] <= k["y"] < Y_ARALIGI[1]
                    and 0 <= k["z"] <= Z_AZAMI[tip] and k["durum"] in DURUM
                    and 0 <= k["batarya"] <= 100):
                if sinir_tamam:
                    print(f"      sinir disi: robot {k['id']:#04x} {TIP[tip]} {k}")
                sinir_tamam = False
            yatay = (k["vx"] ** 2 + k["vy"] ** 2) ** 0.5
            if yatay > V_YATAY[tip] + 1 or abs(k["vz"]) > V_DIKEY[tip]:
                if hiz_tamam:
                    print(f"      hiz siniri asildi: robot {k['id']:#04x} {TIP[tip]} {k}")
                hiz_tamam = False
            seriler[i].append((c["sira"], k))
    r.denetle(f"her cercevede robot id'leri 0x10..{ROBOT_ILK + robot_sayisi - 1:#04x}", id_tamam)
    r.denetle("konumlar haritanin icinde, z tip sinirinda", sinir_tamam)
    r.denetle("hizlar tipin v_max'inin altinda", hiz_tamam)

    # Ardisik cerceveler arasi yol: v_max x gecen sure (+ yuvarlama payi)
    sicrama = []
    for i, seri in seriler.items():
        tip = filo[i]["tip"]
        for (s0, a), (s1, b) in zip(seri, seri[1:]):
            dt = (((s1 - s0) & 0xFFFF) * periyot_ms) / 1000.0
            dxy = abs(b["x"] - a["x"]) + abs(b["y"] - a["y"])
            if dxy > 1.5 * V_YATAY[tip] * dt + 60 or abs(b["z"] - a["z"]) > V_DIKEY[tip] * dt + 60:
                sicrama.append((hex(ROBOT_ILK + i), a, b))
    r.denetle("cerceveler arasi konum degisimi hizla tutarli (sicrama yok)", not sicrama,
              f"({len(sicrama)}: {sicrama[:1]})")

    hareketli, yerinde_mi = [], True
    for i, seri in seriler.items():
        if len(seri) < 2:
            continue
        ilk, son = seri[0][1], seri[-1][1]
        degisti = (ilk["x"], ilk["y"], ilk["z"]) != (son["x"], son["y"], son["z"]) or any(
            (k["vx"], k["vy"], k["vz"]) != (0, 0, 0) for _, k in seri)
        if degisti:
            hareketli.append(i)
        if not filo[i]["eff"] & CAP_MOVE and any((k["x"], k["y"]) != (ilk["x"], ilk["y"]) for _, k in seri):
            yerinde_mi = False
    gezen = [i for i in range(robot_sayisi) if filo[i]["eff"] & CAP_MOVE and V_YATAY[filo[i]["tip"]]]
    print(f"    {len(hareketli)}/{robot_sayisi} robot hareket etti "
          f"(MOVE yetenekli {len(gezen)}); durumlar: "
          + ", ".join(f"{DURUM[s]} {n}" for s, n in sorted(_durum_sayimi(seriler).items())))
    # F4: robotlar yalnizca is, devriye ve sarj icin hareket eder; bos olan
    # parkta bekler. Siparissiz bir anda da tarayicilar devriyededir.
    r.denetle("en az bir robot hareket ediyor (is / devriye / sarj)", len(hareketli) >= 1,
              f"({len(hareketli)})")
    r.denetle("MOVE yetenegi olmayanlar yatayda yerinde", yerinde_mi)

    # Otobus aynasi: heartbeat'ler (F6: yuk 6 bayt = durum, batarya, ariza
    # kodu, 0, dugum u16; firmware/App/net/bus.h BUS_HB_YUK_BOYU)
    hb = [(t, c) for t, c in bus if c["tip"] == TIP_HB]
    diger = len(bus) - len(hb)
    hb_basligi = all(ROBOT_ILK <= c["src"] < ROBOT_ILK + robot_sayisi and c["dst"] == DUGUM_STM32
                     and len(c["yuk"]) == 6 for _, c in hb)
    r.denetle("HEARTBEAT: SRC robot, DST 01, LEN 6", bool(hb) and hb_basligi,
              f"({len(hb)} heartbeat, {diger} diger)")
    sayim = {ROBOT_ILK + k: [] for k in range(robot_sayisi)}
    for _, c in hb:
        sayim.setdefault(c["src"], []).append(c["sira"])
    oranlar = {src: len(s) / sure for src, s in sayim.items()}
    if oranlar:
        print(f"    heartbeat orani robot basina {min(oranlar.values()):.1f} - "
              f"{max(oranlar.values()):.1f} Hz")
    r.denetle("her robottan ~10 Hz heartbeat (8-12 Hz)",
              bool(oranlar) and all(8.0 <= o <= 12.0 for o in oranlar.values()))
    hb_bosluk = sum(((b - a) & 0xFFFF) - 1 for s in sayim.values() for a, b in zip(s, s[1:]))
    r.denetle("heartbeat SEQ robot basina ardisik", hb_bosluk == 0, f"({hb_bosluk} kayip)")


def _durum_sayimi(seriler):
    sayim = {}
    for seri in seriler.values():
        if seri:
            d = seri[-1][1]["durum"]
            sayim[d] = sayim.get(d, 0) + 1
    return sayim


def hb_yasi_testi(m, r, robot_sayisi):
    filo = filo_oku(m)
    yaslar = [rb["hb"] for rb in filo[:robot_sayisi]]
    print(f"    HB_AGE: en kucuk {min(yaslar)} / en buyuk {max(yaslar)} ms")
    r.denetle("Modbus HB_AGE butun robotlarda < 300 ms", max(yaslar) < 300, f"({max(yaslar)})")


def ayar_testi(m, r, d):
    print("TELEM_PERIOD_MS = 200 -> 5 Hz")
    m.tek_register_yaz(HR_TELEM, 200)
    time.sleep(0.4)
    d.bosalt()
    g = d.topla(3.0)
    p = periyot_ozeti([t for t, _ in g["tlm"]])
    r.denetle("200 ms periyot (+-5%)", p is not None and abs(p["ort"] - 200) <= 10,
              f"({p['ort']:.1f} ms)" if p else "(cerceve yok)")
    m.tek_register_yaz(HR_TELEM, TELEM_VARSAYILAN_MS)

    print("TELEMETRY_ENABLE = 0 -> akis durur, 1 -> geri gelir")
    m.coil_yaz(COIL_TELEM, False)
    time.sleep(0.3)
    d.bosalt()
    g = d.topla(1.5)
    r.denetle("kapaliyken telemetri yok", not g["tlm"], f"({len(g['tlm'])} cerceve)")
    r.denetle("kapaliyken otobus aynasi suruyor", len(g["bus"]) > 0)
    m.coil_yaz(COIL_TELEM, True)
    g = d.topla(0.5)
    r.denetle("acilinca telemetri geri geldi", len(g["tlm"]) >= 3, f"({len(g['tlm'])})")


def estop_testi(m, r, d, robot_sayisi):
    print("E-STOP: coil 0 = 1 (kart resetlenene kadar kalir)")
    d.bosalt()
    t0 = time.perf_counter()
    m.coil_yaz(COIL_ESTOP, True)
    g = d.topla(2.0)
    estop = [(t, c) for t, c in g["bus"] if c["tip"] == TIP_ESTOP]
    r.denetle("E-STOP cercevesi 5002'de (TYPE 7F, SRC 01, DST FF, yuk 00)",
              bool(estop) and all(c["src"] == DUGUM_STM32 and c["dst"] == HERKES
                                  and c["yuk"] == b"\x00" for _, c in estop),
              f"({len(estop)})")
    if estop:
        print(f"    E-STOP cercevesi yazmadan {(estop[0][0] - t0) * 1000:.1f} ms sonra geldi "
              "(Modbus cevabi dahil)")
    sonra = [c for t, c in g["tlm"] if t - t0 >= 0.2]
    durdu = bool(sonra) and all(k["durum"] == DURUM_STOPPED and (k["vx"], k["vy"], k["vz"]) == (0, 0, 0)
                                for c in sonra for k in kayitlar(c["yuk"]))
    r.denetle("butun robotlar STOPPED, hiz 0", durdu)
    if sonra:
        ilk = [(k["x"], k["y"], k["z"]) for k in kayitlar(sonra[0]["yuk"])]
        son = [(k["x"], k["y"], k["z"]) for k in kayitlar(sonra[-1]["yuk"])]
        r.denetle(f"konumlar dondu ({len(sonra)} cerceve boyunca)", ilk == son)
    s = m.input_oku(1, 1)[0]
    r.denetle("SYSTEM_STATE = ESTOP", s == 2, f"({s})")
    print("    Not: E-STOP kartta reset ile kalkar (F7'de guvenli komutla).")


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 telemetri ve otobus kabul testi")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("--port", type=int, default=502, help="Modbus TCP portu")
    ap.add_argument("--dinle", default="", help="UDP dinleme adresi (varsayilan hepsi)")
    ap.add_argument("--tlm", type=int, default=5001, help="telemetri portu")
    ap.add_argument("--bus", type=int, default=5002, help="otobus aynasi portu")
    ap.add_argument("--sure", type=float, default=5.0, help="dinleme suresi, s")
    ap.add_argument("--tohum", type=lambda x: int(x, 0),
                    help="RNG_SEED yaz: filo bu tohumla yeniden uretilir (73: 16 robot)")
    ap.add_argument("--estop", action="store_true",
                    help="E-STOP'u dene (kart resetlenene kadar ESTOP'ta kalir)")
    arg = ap.parse_args()

    print(f"HANGAR-3 telemetri testi -> Modbus {arg.ip}:{arg.port}, "
          f"UDP {arg.tlm}/{arg.bus} dinleniyor")
    try:
        try:
            kaynak = socket.gethostbyname(arg.ip)
        except OSError:
            kaynak = None
        d = Dinleyici(arg.dinle, arg.tlm, arg.bus, kaynak)
    except OSError as h:
        print(f"UDP portu acilamadi: {h} (GUI ya da baska bir test calisiyor olabilir)")
        return 1
    try:
        m = Istemci(arg.ip, arg.port)
    except OSError as h:
        d.kapat()
        print(f"Modbus baglantisi kurulamadi: {h}")
        return 1

    r = Rapor()
    eski = None
    try:
        if arg.tohum is not None:
            print(f"RNG_SEED = {arg.tohum} ({arg.tohum:#010x}): filo yeniden uretiliyor")
            p = hg.oturum(m).filo_uret(arg.tohum)
            r.denetle("FILO_URET kabul (Release'de kapali)", p == hg.TAMAM, f"({hg.SONUC.get(p, p)})")
            okunan = u32(m.holding_oku(HR_SEED, 2), 0)
            r.denetle("RNG_SEED geri okundu", okunan == arg.tohum or arg.tohum == 0,
                      f"({okunan:#010x})")
            time.sleep(0.3)

        s = m.input_oku(0, IN_SISTEM_BOYU)
        robot_sayisi = s[4]
        tohum = u32(m.holding_oku(HR_SEED, 2), 0)
        eski = (m.holding_oku(HR_TELEM, 1)[0], m.bitler(1, COIL_TELEM, 1)[0])
        print(f"    {robot_sayisi} robot, tohum {tohum} ({tohum:#010x}), durum {s[1]}, "
              f"TELEM_PERIOD_MS {eski[0]}, TELEMETRY_ENABLE {eski[1]}")
        r.denetle("ROBOT_COUNT 12..16", 12 <= robot_sayisi <= 16, f"({robot_sayisi})")
        if s[1] == 2 and not arg.estop:
            print("    Uyari: sistem ESTOP'ta; robotlar hareket etmez. Karti resetleyin.")
        if eski != (TELEM_VARSAYILAN_MS, 1):
            print(f"    Acilis degerleri {TELEM_VARSAYILAN_MS} ms / 1 degil; test icin "
                  f"{TELEM_VARSAYILAN_MS} ms / 1 yaziliyor.")
            m.tek_register_yaz(HR_TELEM, TELEM_VARSAYILAN_MS)
            m.coil_yaz(COIL_TELEM, True)
            time.sleep(0.3)

        filo = filo_oku(m)
        print("     id  tip        depo")
        for rb in filo[:robot_sayisi]:
            print(f"    {rb['id']:#04x} {TIP.get(rb['tip'], '?'):10s} {DEPO[rb['depo']]}")
        telemetri_testi(r, d, filo, robot_sayisi, TELEM_VARSAYILAN_MS, arg.sure, arg.ip, hg.oturum(m))
        hb_yasi_testi(m, r, robot_sayisi)
        ayar_testi(m, r, d)
        if arg.estop:
            estop_testi(m, r, d, robot_sayisi)
    except (OSError, ValueError, ModbusHatasi, hg.GuvenliHata) as h:
        r.denetle("beklenmeyen hata", False, f"({type(h).__name__}: {h})")
    finally:
        try:
            if eski is not None:
                m.tek_register_yaz(HR_TELEM, eski[0])
                m.coil_yaz(COIL_TELEM, bool(eski[1]))
        except (OSError, ValueError, ModbusHatasi):
            pass
        m.kapat()
        d.kapat()

    print()
    if r.kalan:
        print(f"SONUC: {r.gecen} denetim gecti, {len(r.kalan)} basarisiz:")
        for ad in r.kalan:
            print(f"  - {ad}")
        return 1
    print(f"SONUC: {r.gecen} denetimin hepsi gecti.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
