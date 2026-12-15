#!/usr/bin/env python3
"""HANGAR-3 F7 guvenlik deneyleri (dokuman "Wireshark deneyleri" 11 ve 12, HIL-07).

  replay   Deney 11: posta kutusuna gecerli, muhurlu bir MODE_SET gonderir
           (deponun mevcut modu: durum degismez), sonra ayni Modbus TCP
           istegini bayt bayt tekrar yollar. Beklenen: ilki kabul, tekrari
           exception 03; REPLAY sayaci (IN 2086-2087) +1, kabul degismez,
           log akisinda SEC_REPLAY (0x0041). --kaydet ile yakalanan istek
           dosyaya yazilir.
  oynat    HNG-SEC-02: --kaydet ile yakalanan istegi kart RESETLENDIKTEN
           sonra gonderir. Yeni SESSION_ID yeni anahtar demektir: etiket
           tutmaz, exception 03, ETIKET sayaci +1, SEC_TAG_FAIL.
  kurcala  Deney 12, simulatorde "ortadaki adam": simulatorun telemetrisini
           (--sim ile betik baslatir, UDP 6001'e yollar) alir, her N.
           cerceverde bir robotun x konumunu degistirip CRC'yi yeniler ve
           GUI'ye (127.0.0.1:5001) iletir. CRC tutar, GMAC tutmaz: GUI
           "Guvenlik (F7)" sekmesinde GMAC hatasini sayar, cerceveyi
           gostermez (harita kurcalanmis konumu hic gostermez). Betik
           Modbus'tan oturumu okuyup her cerceveyi kendisi de dogrular.

  olcum    Kripto arka ucu: CRYP oz testinin sonucu ve acilista olculen iki
           arka ucun is basina sureleri (IN 2096-2127; dokuman "Uygulama
           sirasi" madde 4, zamanlama raporu).

Ornekler:
  python tools/guvenlik_deneyi.py olcum
  python tools/guvenlik_deneyi.py replay --kaydet yakalanan.json
  (karti resetle)
  python tools/guvenlik_deneyi.py oynat yakalanan.json
  python tools/guvenlik_deneyi.py kurcala --sim --her 5
    (GUI'de Kart IP 127.0.0.1, Port 1502, Baglan)

Kart en fazla 2 Modbus istemcisi kabul eder (GUI + bu betik). Log akisi
UDP 5003'ten dinlenir; GUI aciksa port onundadir, SEC_* kaydini GUI'nin
Log sekmesinde gorun. Wireshark: modbus.func_code == 16 && modbus.reference_num == 1000.
"""
import argparse
import json
import os
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hangar_guvenli as hg  # noqa: E402
from modbus_test import Istemci, ModbusHatasi, Rapor  # noqa: E402
from telemetri_test import BASLIK, BAYRAK_AUTH, KAYIT, TIP_TLM, cerceve_coz, crc16  # noqa: E402

LOG_PORTU = 5003
TIP_LOG = 0x90
EVT_SEC_TAG_FAIL, EVT_SEC_REPLAY = 0x0040, 0x0041
OLAY_ADI = {EVT_SEC_TAG_FAIL: "SEC_TAG_FAIL", EVT_SEC_REPLAY: "SEC_REPLAY"}
IN_DEPOT_MODE = 5                   # 5-7: depo A, B, C
KOK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# ---------------------------------------------------------------- yardimcilar

class LogDinleyici:
    """UDP 5003'teki LOG_RECORD'lardan SEC_* olaylarini toplar (port tutuluysa None)."""

    def __init__(self, kaynak):
        self.kaynak = kaynak
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(("", LOG_PORTU))
        self.s.setblocking(False)

    @classmethod
    def ac(cls, kaynak):
        try:
            return cls(kaynak)
        except OSError:
            print(f"    UDP {LOG_PORTU} acilamadi (GUI aciksa onun Log sekmesine bakin)")
            return None

    def topla(self, sure):
        olaylar = []
        bitis = time.perf_counter() + sure
        while time.perf_counter() < bitis:
            try:
                veri, gonderen = self.s.recvfrom(2048)
            except (BlockingIOError, ConnectionResetError):
                time.sleep(0.02)
                continue
            if gonderen[0] != self.kaynak:
                continue
            try:
                c = cerceve_coz(veri)
            except ValueError:
                continue
            if c["tip"] != TIP_LOG or len(c["yuk"]) < 2:
                continue
            n = c["yuk"][1]
            for i in range(n):
                k = c["yuk"][2 + 32 * i:2 + 32 * (i + 1)]
                if len(k) == 32:
                    olay = struct.unpack_from("<H", k, 8)[0]
                    if olay in OLAY_ADI:
                        olaylar.append((olay, struct.unpack_from("<I", k, 10)[0]))
        return olaylar

    def kapat(self):
        self.s.close()


def ozet(r):
    if r.kalan:
        print(f"\nSONUC: {r.gecen} denetim gecti, {len(r.kalan)} basarisiz:")
        for ad in r.kalan:
            print(f"  - {ad}")
        return 1
    print(f"\nSONUC: {r.gecen} denetimin hepsi gecti.")
    return 0


def fc16_pdu(cerceve):
    regs = hg.paketle(cerceve)
    return struct.pack(f">BHHB{len(regs)}H", 16, hg.HR_SECURE_REQ, len(regs), 2 * len(regs), *regs)


def ham_gonder(m, adu, tid):
    """Modbus TCP istegini oldugu gibi yollar; cevap PDU'su."""
    m.s.sendall(adu)
    return m.cevap_al(tid)


def sonuc_metni(cevap):
    if cevap[0] & 0x80:
        return f"exception {cevap[1]:02d}"
    return "kabul (FC16 cevabi)"


def sayac_farki(once, sonra):
    return {k: sonra[k] - once[k] for k in ("kabul", "etiket", "replay", "bicim")}


def log_denetle(r, log, beklenen, ctr):
    """SEC_* kaydinin argumani reddedilen istegin CTR'idir (posta_kutusu.c)."""
    if log is None:
        return
    olaylar = log.topla(1.5)
    for olay, sayac in olaylar:
        print(f"    log: {OLAY_ADI[olay]} (istek CTR {sayac})")
    r.denetle(f"log akisinda {OLAY_ADI[beklenen]}, CTR {ctr}",
              any(o == beklenen and s == ctr for o, s in olaylar),
              "(LOG_STREAM_ENABLE ve LOG_LEVEL >= WARN olmali)")


# ---------------------------------------------------------------- deney 11

def replay(arg):
    r = Rapor()
    m = Istemci(arg.ip, arg.port)
    log = LogDinleyici.ac(socket.gethostbyname(arg.ip))
    try:
        gv = hg.oturum(m)
        gv.yenile()
        r.denetle("guvenli oturum hazir", gv.hazir)
        mod = m.input_oku(IN_DEPOT_MODE + arg.depo, 1)[0]
        once = gv.sayaclar()
        print(f"SESSION_ID {gv.sid.hex().upper()}, depo {'ABC'[arg.depo]} modu {mod} "
              f"(ayni mod yeniden yazilir: durum degismez)")

        sayac = max(gv.sayac, once["son_sayac"]) + 1
        gv.sayac = sayac
        cerceve = gv.cerceve([hg.TIP_MODE_SET, arg.depo, mod], sayac)
        adu, tid = m.adu(fc16_pdu(cerceve))
        print(f"Yakalanan istek ({len(adu)} bayt Modbus TCP, sayac {sayac}):")
        print(f"    {adu.hex(' ').upper()}")

        c1 = ham_gonder(m, adu, tid)
        print(f"1. gonderim: {sonuc_metni(c1)}")
        r.denetle("ilk gonderim kabul edildi", not c1[0] & 0x80)
        if not c1[0] & 0x80:
            tip, sonuc = gv.yanit_oku(sayac)
            r.denetle("dogrulanmis yanit: MODE_SET TAMAM", (tip, sonuc) == (hg.TIP_MODE_SET, hg.TAMAM),
                      f"({hg.SONUC.get(sonuc, sonuc)})")
        ara = gv.sayaclar()

        c2 = ham_gonder(m, adu, tid)
        print(f"2. gonderim (ayni baytlar): {sonuc_metni(c2)}")
        r.denetle("tekrari exception 03 aldi", c2[0] & 0x80 and c2[1] == 3)
        sonra = gv.sayaclar()
        f = sayac_farki(ara, sonra)
        print(f"    sayaclar: kabul +{f['kabul']}, replay +{f['replay']}, etiket +{f['etiket']}")
        r.denetle("REPLAY sayaci +1 (IN 2086-2087)", f["replay"] == 1)
        r.denetle("kabul ve SON_SAYAC degismedi",
                  f["kabul"] == 0 and sonra["son_sayac"] == sayac)
        log_denetle(r, log, EVT_SEC_REPLAY, sayac)

        if arg.kaydet:
            with open(arg.kaydet, "w", encoding="utf-8") as d:
                json.dump({"session_id": gv.sid.hex(), "sayac": sayac, "tid": tid, "adu": adu.hex()}, d)
            print(f"Yakalanan istek {arg.kaydet} dosyasina yazildi. Karti resetleyip:")
            print(f"    python tools/guvenlik_deneyi.py oynat {arg.kaydet}")
    finally:
        if log:
            log.kapat()
        m.kapat()
    return ozet(r)


def oynat(arg):
    with open(arg.dosya, encoding="utf-8") as d:
        k = json.load(d)
    r = Rapor()
    m = Istemci(arg.ip, arg.port)
    log = LogDinleyici.ac(socket.gethostbyname(arg.ip))
    try:
        gv = hg.oturum(m)
        gv.yenile()
        eski = bytes.fromhex(k["session_id"])
        print(f"Yakalanan istegin oturumu {eski.hex().upper()}, kartin oturumu {gv.sid.hex().upper()}")
        if gv.sid == eski:
            print("    Kart yeniden baslamamis: bu yalnizca replay olur. HNG-SEC-02 icin karti resetleyin.")
        r.denetle("kart yeniden basladi (SESSION_ID degisti)", gv.sid != eski)
        once = gv.sayaclar()
        c = ham_gonder(m, bytes.fromhex(k["adu"]), k["tid"])
        print(f"Eski oturumdan yakalanan istek: {sonuc_metni(c)}")
        r.denetle("reddedildi (exception 03)", c[0] & 0x80 and c[1] == 3)
        f = sayac_farki(once, gv.sayaclar())
        print(f"    sayaclar: kabul +{f['kabul']}, etiket +{f['etiket']}, replay +{f['replay']}")
        if gv.sid != eski:
            r.denetle("ETIKET sayaci +1: yeni oturum anahtariyla tutmaz", f["etiket"] == 1)
            log_denetle(r, log, EVT_SEC_TAG_FAIL, k["sayac"])
        r.denetle("kabul edilmedi", f["kabul"] == 0)
    finally:
        if log:
            log.kapat()
        m.kapat()
    return ozet(r)


# ---------------------------------------------------------------- deney 12

def kurcala_cerceve(veri):
    """Ilk robotun x'inin alt baytini degistirir, CRC'yi yeniler (etiket ayni kalir)."""
    b = bytearray(veri)
    b[BASLIK + 5] ^= 0x10                        # x (int32, BE): +-16 mm
    ln = struct.unpack_from(">H", b, 10)[0]
    struct.pack_into(">H", b, BASLIK + ln, crc16(b[2:BASLIK + ln]))
    return bytes(b)


def sim_baslat(port, tlm, tohum):
    yol = os.environ.get("HANGAR_SIM") or os.path.join(KOK, "build", "host", "modbus_sim.exe")
    if not os.path.exists(yol):
        yol = os.path.join(KOK, "build", "host", "modbus_sim")
    p = subprocess.Popen([yol, str(port), str(tohum), "--udp", "127.0.0.1", "--tlm", str(tlm)],
                         stdout=subprocess.PIPE, text=True)
    satir = p.stdout.readline()
    if "hazir" not in satir:
        p.kill()
        raise OSError(f"modbus_sim baslamadi: {satir.strip()}")
    print(f"    {satir.strip()}")
    return p


def kurcala(arg):
    sim = None
    if arg.sim:
        print(f"Simulator: Modbus 127.0.0.1:{arg.modbus_port}, telemetri -> UDP {arg.dinle}")
        sim = sim_baslat(arg.modbus_port, arg.dinle, arg.tohum)
    gv = None
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind(("127.0.0.1", arg.dinle))
        s.settimeout(0.5)
        hedef = ("127.0.0.1", arg.hedef)
        try:
            m = Istemci("127.0.0.1", arg.modbus_port)
            gv = hg.oturum(m)
            gv.yenile()
        except OSError as h:
            print(f"    Modbus'a baglanilamadi ({h}): betik etiketleri kendisi dogrulamaz")
        print(f"Ortadaki adam: 127.0.0.1:{arg.dinle} -> 127.0.0.1:{arg.hedef}, her {arg.her}. "
              f"telemetri cercevesinde ilk robotun x'i degisir (CRC yenilenir, etiket ayni)")
        print("GUI: Kart IP 127.0.0.1, Port", arg.modbus_port, "-> Baglan; 'Guvenlik (F7)' sekmesi."
              " Durdurmak icin Ctrl+C.")
        n = kurcalanan = tutan = tutmayan = 0
        bitis = time.perf_counter() + arg.sure if arg.sure else None
        son_rapor = time.perf_counter()
        while bitis is None or time.perf_counter() < bitis:
            try:
                veri, _ = s.recvfrom(2048)
            except socket.timeout:
                continue
            except ConnectionResetError:
                continue
            giden = veri
            if (len(veri) > BASLIK + KAYIT and veri[3] == TIP_TLM and veri[6] & BAYRAK_AUTH):
                n += 1
                if n % arg.her == 0:
                    giden = kurcala_cerceve(veri)
                    kurcalanan += 1
                if gv is not None:
                    sira = struct.unpack_from(">H", giden, 8)[0]
                    if gv.tlm_dogrula(giden, sira, gv.sayaclar()["tlm_sayac"]):
                        tutan += 1
                    else:
                        tutmayan += 1
            s.sendto(giden, hedef)
            if time.perf_counter() - son_rapor >= 5:
                son_rapor = time.perf_counter()
                ek = f", betigin GMAC denetimi: {tutan} tutan / {tutmayan} tutmayan" if gv else ""
                print(f"    {n} telemetri iletildi, {kurcalanan} kurcalandi{ek}")
        print(f"SONUC: {n} telemetri, {kurcalanan} kurcalanmis"
              + (f"; GMAC {tutan} tutan, {tutmayan} tutmayan" if gv else ""))
        if gv is not None:
            gecti = (tutmayan == kurcalanan) and (tutan == n - kurcalanan)
            print("  [OK]   kurcalanan her cercevenin etiketi tutmadi, digerlerininki tuttu" if gecti
                  else "  [HATA] GMAC sonucu beklenenden farkli")
            return 0 if gecti else 1
        return 0
    except KeyboardInterrupt:
        return 0
    finally:
        if sim is not None:
            sim.kill()
            sim.wait()


def olcum(arg):
    m = Istemci(arg.ip, arg.port)
    try:
        o = hg.kripto_olcum(m)
        for satir in hg.olcum_tablosu(o):
            print(satir)
        return 0 if o["durum"] != hg.CRYP_TEST_KALDI else 1
    finally:
        m.kapat()


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 F7 guvenlik deneyleri (11 replay, 12 kurcalama)")
    alt = ap.add_subparsers(dest="komut", required=True)
    for ad in ("replay", "oynat", "olcum"):
        p = alt.add_parser(ad)
        p.add_argument("--ip", default="192.168.10.2")
        p.add_argument("--port", type=int, default=502)
        if ad == "replay":
            p.add_argument("--depo", type=int, choices=(0, 1, 2), default=0, help="MODE_SET'in deposu")
            p.add_argument("--kaydet", help="yakalanan istegi bu JSON dosyasina yaz (oynat icin)")
        elif ad == "oynat":
            p.add_argument("dosya", help="replay --kaydet ile yazilan dosya")
    p = alt.add_parser("kurcala")
    p.add_argument("--sim", action="store_true", help="modbus_sim'i betik baslatir (telemetri -> --dinle)")
    p.add_argument("--modbus-port", type=int, default=1502)
    p.add_argument("--tohum", type=int, default=73)
    p.add_argument("--dinle", type=int, default=6001, help="simulatorun telemetri portu")
    p.add_argument("--hedef", type=int, default=5001, help="GUI'nin telemetri portu")
    p.add_argument("--her", type=int, default=10, help="her N. cerceve kurcalanir")
    p.add_argument("--sure", type=float, default=0, help="saniye (0: Ctrl+C'ye kadar)")
    arg = ap.parse_args()
    try:
        return {"replay": replay, "oynat": oynat, "kurcala": kurcala, "olcum": olcum}[arg.komut](arg)
    except (OSError, ValueError, ModbusHatasi, hg.GuvenliHata) as h:
        print(f"Hata: {type(h).__name__}: {h}")
        return 1


if __name__ == "__main__":
    sys.exit(main())
