#!/usr/bin/env python3
"""HANGAR-3 F2/F3: Modbus TCP kabul testi.

Karta (varsayilan 192.168.10.2:502, Unit ID 1) baglanir ve ICD'deki register
haritasini dogrular: FC01, FC02, FC03, FC04, FC05, FC06, FC16, exception
kodlari, TCP akisinda bolunmus/birlesik istekler ve robot tablosu.
Yalnizca Python standart kutuphanesi kullanir (pymodbus gerekmez).

Ornekler:
    python tools/modbus_test.py                       # kart
    python tools/modbus_test.py --ip 127.0.0.1 --port 1502   # PC simulatoru
    python tools/modbus_test.py --hiz                 # 100 istek/s siniri
    python tools/modbus_test.py --estop               # E-STOP (reset gerekir!)
Cikis kodu: 0 = butun denetimler gecti, 1 = en az biri basarisiz.

Yazdigi her ayari (TELEM_PERIOD_MS, LOG_LEVEL, RNG_SEED, coil 1-2) test
sonunda eski degerine geri yazar. F3: RNG_SEED yazmak filoyu o tohumla
yeniden uretir; eski tohum geri yazilinca ayni filo geri gelir. E-STOP coil'i yalnizca --estop ile denenir;
E-STOP Modbus'tan kaldirilamaz (HNG-S-02), kart resetlenene kadar kalir.
"""
import argparse
import socket
import struct
import sys
import time

# ---- ICD (firmware/App/net/regmap.h ve hangar_types.h ile ayni) ------------
FW_SURUMU = 0x0200
IN_SISTEM_BOYU = 22
IN_ROBOT_TABAN, ROBOT_BLOK = 100, 16
IN_FAULT, IN_TIMING, IN_SECURE = 400, 500, 2000
HR_TELEM, HR_LOG, HR_SEED = 0, 1, 2
COIL_ESTOP, COIL_TELEM, COIL_LOG = 0, 1, 2

SISTEM = {0: "INIT", 1: "RUN", 2: "ESTOP", 3: "SAFE"}
RESET = {0: "POR", 1: "PIN", 2: "IWDG", 3: "SW", 4: "FAULT"}
MOD = {0: "NORMAL", 1: "YANGIN", 2: "SIZINTI", 3: "BAKIM"}
TIP = {0: "GEZGIN", 1: "TASIYICI", 2: "AGIR", 3: "HAZMAT", 4: "SAYIM",
       5: "KONTROL", 6: "YUKLEYICI"}
TIP_CAPS = {0: 0x0007, 1: 0x000B, 2: 0x0019, 3: 0x002F, 4: 0x0043, 5: 0x0082, 6: 0x0108}
DURUM = {0: "IDLE", 1: "MOVING", 2: "WORKING", 3: "CHARGING", 4: "FAULT", 5: "STOPPED"}
DEPO = "ABC"

HATA_ADI = {1: "ILLEGAL FUNCTION", 2: "ILLEGAL DATA ADDRESS", 3: "ILLEGAL DATA VALUE",
            4: "SLAVE DEVICE FAILURE", 6: "SLAVE DEVICE BUSY", 0x0B: "GATEWAY TARGET"}


class ModbusHatasi(Exception):
    def __init__(self, fc, kod):
        super().__init__(f"FC{fc:02d} exception {kod:#04x} ({HATA_ADI.get(kod, '?')})")
        self.fc, self.kod = fc, kod


class Istemci:
    """En kucuk Modbus TCP istemcisi: her istege yeni transaction id.

    Kart saniyede en fazla 100 istek kabul eder (20 isteklik patlama payiyla);
    fazlasina exception 06 doner. Betik bu yuzden istekleri en az 'aralik'
    saniye arayla gonderir (varsayilan 12 ms = ~83 istek/s)."""

    def __init__(self, ip, port, unit=1, zaman_asimi=2.0, aralik=0.012):
        self.s = socket.create_connection((ip, port), timeout=zaman_asimi)
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.unit = unit
        self.tid = 0
        self.rtt = []
        self.aralik = aralik
        self.son = 0.0

    def kapat(self):
        self.s.close()

    def adu(self, pdu, unit=None):
        self.tid = (self.tid + 1) & 0xFFFF
        return struct.pack(">HHHB", self.tid, 0, len(pdu) + 1,
                           self.unit if unit is None else unit) + pdu, self.tid

    def oku_tam(self, n):
        veri = b""
        while len(veri) < n:
            parca = self.s.recv(n - len(veri))
            if not parca:
                raise ConnectionError("baglanti kapandi")
            veri += parca
        return veri

    def cevap_al(self, tid):
        bas = self.oku_tam(7)
        r_tid, pid, uzunluk, unit = struct.unpack(">HHHB", bas)
        if pid != 0:
            raise ValueError(f"protocol id {pid}")
        if r_tid != tid:
            raise ValueError(f"transaction id {r_tid}, beklenen {tid}")
        return self.oku_tam(uzunluk - 1)

    def istek(self, pdu, unit=None):
        bekle = self.son + self.aralik - time.perf_counter()
        if bekle > 0:
            time.sleep(bekle)
        self.son = time.perf_counter()
        veri, tid = self.adu(pdu, unit)
        t0 = time.perf_counter()
        self.s.sendall(veri)
        cevap = self.cevap_al(tid)
        self.rtt.append(time.perf_counter() - t0)
        if cevap[0] & 0x80:
            raise ModbusHatasi(pdu[0], cevap[1])
        if cevap[0] != pdu[0]:
            raise ValueError(f"fonksiyon kodu {cevap[0]}, beklenen {pdu[0]}")
        return cevap

    # ---- fonksiyonlar ----
    def regs(self, fc, adres, adet):
        c = self.istek(struct.pack(">BHH", fc, adres, adet))
        if c[1] != 2 * adet or len(c) != 2 + 2 * adet:
            raise ValueError("bayt sayisi hatali")
        return list(struct.unpack(f">{adet}H", c[2:]))

    def input_oku(self, adres, adet):
        return self.regs(4, adres, adet)

    def holding_oku(self, adres, adet):
        return self.regs(3, adres, adet)

    def bitler(self, fc, adres, adet):
        c = self.istek(struct.pack(">BHH", fc, adres, adet))
        if c[1] != (adet + 7) // 8:
            raise ValueError("bayt sayisi hatali")
        return [(c[2 + i // 8] >> (i % 8)) & 1 for i in range(adet)]

    def tek_register_yaz(self, adres, deger):
        pdu = struct.pack(">BHH", 6, adres, deger)
        if self.istek(pdu) != pdu:
            raise ValueError("FC06 cevabi istegin aynisi degil")

    def coil_yaz(self, adres, acik):
        pdu = struct.pack(">BHH", 5, adres, 0xFF00 if acik else 0)
        if self.istek(pdu) != pdu:
            raise ValueError("FC05 cevabi istegin aynisi degil")

    def registerler_yaz(self, adres, degerler):
        pdu = struct.pack(f">BHHB{len(degerler)}H", 16, adres, len(degerler),
                          2 * len(degerler), *degerler)
        if self.istek(pdu) != struct.pack(">BHH", 16, adres, len(degerler)):
            raise ValueError("FC16 cevabi hatali")


def u32(regs, i):
    return (regs[i] << 16) | regs[i + 1]


def i32(regs, i):
    v = u32(regs, i)
    return v - (1 << 32) if v & 0x80000000 else v


class Rapor:
    def __init__(self):
        self.gecen = 0
        self.kalan = []

    def denetle(self, ad, kosul, ayrinti=""):
        if kosul:
            self.gecen += 1
            print(f"  [OK]   {ad}")
        else:
            self.kalan.append(ad)
            print(f"  [HATA] {ad} {ayrinti}")

    def hata_bekle(self, ad, kod, islev):
        try:
            islev()
        except ModbusHatasi as h:
            self.denetle(ad, h.kod == kod, f"(gelen {h.kod:#04x})")
            return
        self.denetle(ad, False, "(exception gelmedi)")


def robot_coz(blok):
    return {
        "id": blok[0] >> 8, "tip": blok[0] & 0xFF, "depo": blok[1] >> 8,
        "durum": blok[1] & 0xFF, "caps": blok[2], "eff": blok[3],
        "x": i32(blok, 4), "y": i32(blok, 6), "z": i32(blok, 8),
        "batarya": blok[10] >> 8, "ariza": blok[10] & 0xFF, "is": blok[11],
        "epoch": blok[12], "hb": blok[13], "yedek": blok[14:16],
    }


def sistem_testi(m, r):
    print("FC04 sistem blogu (0-21, tek istek)")
    s = m.input_oku(0, IN_SISTEM_BOYU)
    oturum = (u32(s, 14) << 32) | u32(s, 16)
    print(f"    FW {s[0]:#06x}, durum {SISTEM.get(s[1], s[1])}, calisma {u32(s, 2)} s, "
          f"{s[4]} robot, modlar {[MOD.get(x, x) for x in s[5:8]]}")
    print(f"    SESSION_ID {oturum:016X}, son reset {RESET.get(s[18], s[18])}, "
          f"en az bos ag tamponu {s[13]}, polis kaybi {s[12]}, BUILD_HASH {u32(s, 20):08X}")
    r.denetle("FW_VERSION = 0x0200", s[0] == FW_SURUMU, f"({s[0]:#06x})")
    r.denetle("SYSTEM_STATE RUN veya ESTOP", s[1] in (1, 2), f"({s[1]})")
    r.denetle("ROBOT_COUNT 12..16 (HNG-F-01)", 12 <= s[4] <= 16, f"({s[4]})")
    r.denetle("DEPOT_MODE degerleri gecerli", all(x in MOD for x in s[5:8]))
    r.denetle("LAST_RESET_CAUSE gecerli", s[18] in RESET, f"({s[18]})")
    r.denetle("SESSION_ID sifir degil", oturum != 0)
    r.denetle("register 19 (yedek) = 0", s[19] == 0)
    time.sleep(1.1)
    s2 = m.input_oku(2, 2)
    r.denetle("UPTIME_S artiyor", u32(s2, 0) > u32(s, 2), f"({u32(s, 2)} -> {u32(s2, 0)})")
    return s


def robot_tablosu(m):
    """Robot bloklari 100-355: GUI gibi uc istekte (FC04 en fazla 125 register)."""
    return m.input_oku(100, 125) + m.input_oku(225, 125) + m.input_oku(350, 6)


def filo_kimligi(m):
    """Her robotun (id, tip) cifti: filo ayni mi?"""
    return [(b >> 8, b & 0xFF) for b in robot_tablosu(m)[0::ROBOT_BLOK]]


def robot_testi(m, r, robot_sayisi):
    print("FC04 robot bloklari (100-355, GUI gibi uc istekte: 125 + 125 + 6)")
    regs = robot_tablosu(m)
    r.denetle("256 register okundu", len(regs) == 256)
    robotlar = [robot_coz(regs[k * ROBOT_BLOK:(k + 1) * ROBOT_BLOK]) for k in range(16)]
    tamam = True
    print("     id  tip        depo durum     caps   eff      x       y      z  bat")
    for k, rb in enumerate(robotlar[:robot_sayisi]):
        print(f"    {rb['id']:#04x} {TIP.get(rb['tip'], '?'):10s} {DEPO[rb['depo']] if rb['depo'] < 3 else '?'}"
              f"    {DURUM.get(rb['durum'], '?'):8s} {rb['caps']:#06x} {rb['eff']:#06x} "
              f"{rb['x']:6d} {rb['y']:6d} {rb['z']:5d} {rb['batarya']:3d}%")
        yerel_x = rb["x"] - 40000 * rb["depo"]
        if not (rb["id"] == 0x10 + k and rb["tip"] in TIP and rb["depo"] < 3
                and rb["caps"] == TIP_CAPS.get(rb["tip"]) and 0 <= rb["batarya"] <= 100
                and 2000 <= yerel_x <= 22000 and 2000 <= rb["y"] <= 22000
                and rb["yedek"] == [0, 0]):
            tamam = False
            print(f"      ^ tutarsiz kayit: {rb}")
    r.denetle("robot kayitlari ICD ile tutarli", tamam)
    bos = all(v == 0 for v in regs[robot_sayisi * ROBOT_BLOK:])
    r.denetle(f"filoda olmayan {16 - robot_sayisi} blok sifir", bos)
    depolar = {rb["depo"] for rb in robotlar[:robot_sayisi]}
    r.denetle("robotlar 3 depoya dagitilmis", depolar == {0, 1, 2}, f"({sorted(depolar)})")
    print("FC04 sonraki faz bloklari (fault 400, zamanlama 500, guvenli yanit 2000)")
    r.denetle("400-431, 500-559, 2000-2071 okunabiliyor ve 0",
              all(v == 0 for v in m.input_oku(IN_FAULT, 32) + m.input_oku(IN_TIMING, 60)
                  + m.input_oku(IN_SECURE, 72)))


def yazma_testi(m, r):
    print("FC03 / FC16 / FC06 holding register'lar")
    eski = m.holding_oku(0, 4)
    print(f"    TELEM_PERIOD_MS {eski[0]}, LOG_LEVEL {eski[1]}, RNG_SEED {u32(eski, 2):#010x}")
    filo_once = filo_kimligi(m)
    try:
        yeni = [250, 3, 0xCAFE, 0xF00D]
        m.registerler_yaz(0, yeni)
        r.denetle("FC16 4 register yazildi, geri okundu", m.holding_oku(0, 4) == yeni)
        print(f"    RNG_SEED 0xCAFEF00D: filo yeniden uretildi, {m.input_oku(4, 1)[0]} robot")
        m.tek_register_yaz(HR_TELEM, 150)
        r.denetle("FC06 TELEM_PERIOD_MS = 150", m.holding_oku(HR_TELEM, 1) == [150])
        r.hata_bekle("FC06 TELEM_PERIOD_MS = 49 -> exception 03", 3,
                     lambda: m.tek_register_yaz(HR_TELEM, 49))
        r.hata_bekle("FC16 karisik (biri gecersiz) -> 03", 3,
                     lambda: m.registerler_yaz(0, [500, 9]))
        r.denetle("gecersiz FC16 hicbir sey yazmadi (atomik)", m.holding_oku(0, 2) == [150, 3])
    finally:
        m.registerler_yaz(0, eski)
    r.denetle("eski degerler geri yazildi", m.holding_oku(0, 4) == eski)
    filo_sonra = filo_kimligi(m)
    r.denetle("eski tohumla ayni filo geri geldi (id, tip)", filo_sonra == filo_once)

    print("FC01 / FC05 coil'ler, FC02 discrete input'lar")
    c = m.bitler(1, 0, 3)
    print(f"    coil: ESTOP_ENGAGE {c[0]}, TELEMETRY_ENABLE {c[1]}, LOG_STREAM_ENABLE {c[2]}")
    try:
        m.coil_yaz(COIL_TELEM, not c[1])
        r.denetle("FC05 TELEMETRY_ENABLE degisti", m.bitler(1, COIL_TELEM, 1) == [int(not c[1])])
    finally:
        m.coil_yaz(COIL_TELEM, bool(c[1]))
    r.hata_bekle("FC05 gecersiz deger 0x1234 -> 03", 3,
                 lambda: m.istek(struct.pack(">BHH", 5, COIL_TELEM, 0x1234)))
    d = m.bitler(2, 0, 4)
    print(f"    DI: ESTOP_ACTIVE {d[0]}, ANY_FAULT {d[1]}, SECURE_SESSION_READY {d[2]}, "
          f"LAST_BOOT_WAS_FAULT {d[3]}")
    r.denetle("DI ESTOP_ACTIVE = coil ESTOP_ENGAGE", d[0] == c[0])


def hata_testi(m, r):
    print("Exception'lar")
    r.hata_bekle("FC04 adres 22 (bosluk) -> 02", 2, lambda: m.input_oku(22, 1))
    r.hata_bekle("FC04 21-22 (blok disina tasiyor) -> 02", 2, lambda: m.input_oku(21, 2))
    r.hata_bekle("FC04 356 -> 02", 2, lambda: m.input_oku(356, 1))
    r.hata_bekle("FC04 126 register -> 03", 3, lambda: m.input_oku(100, 126))
    r.hata_bekle("FC03 adres 1000 (F7) -> 02", 2, lambda: m.holding_oku(1000, 1))
    r.hata_bekle("FC02 adres 4 -> 02", 2, lambda: m.bitler(2, 4, 1))
    r.hata_bekle("FC2B (desteklenmiyor) -> 01", 1, lambda: m.istek(bytes([0x2B, 0x0E, 0x01, 0x00])))
    r.hata_bekle("FC15 (desteklenmiyor) -> 01", 1,
                 lambda: m.istek(bytes([0x0F, 0, 0, 0, 1, 1, 1])))
    r.hata_bekle("Unit ID 2 -> 0B", 0x0B,
                 lambda: m.istek(struct.pack(">BHH", 4, 0, 1), unit=2))


def akis_testi(m, r):
    print("TCP akisi: birlesik ve bolunmus istekler")
    paket = b""
    tidler = []
    for adres in (0, 4, 18):
        veri, tid = m.adu(struct.pack(">BHH", 4, adres, 1))
        paket += veri
        tidler.append(tid)
    m.s.sendall(paket)                       # uc istek tek TCP segmentinde
    cevaplar = [m.cevap_al(t) for t in tidler]
    r.denetle("tek segmentte 3 istek -> 3 cevap, sirayla",
              all(c[0] == 4 and c[1] == 2 for c in cevaplar))
    veri, tid = m.adu(struct.pack(">BHH", 4, 0, 1))
    m.s.sendall(veri[:5])                    # MBAP'in ortasinda bol
    time.sleep(0.05)
    m.s.sendall(veri[5:])
    c = m.cevap_al(tid)
    r.denetle("iki parcaya bolunmus istek -> dogru cevap", c[2:4] == b"\x02\x00")


def istemci_testi(ip, port, r):
    print("Istemci siniri: en fazla 2 (GUI + test betigi)")
    ikinci = Istemci(ip, port)
    try:
        r.denetle("ikinci istemci de okuyabiliyor", ikinci.input_oku(0, 1) == [FW_SURUMU])
        ucuncu_reddedildi = False
        try:
            ucuncu = Istemci(ip, port, zaman_asimi=1.0)
            try:
                ucuncu.input_oku(0, 1)
            finally:
                ucuncu.kapat()
        except (ConnectionError, OSError):
            ucuncu_reddedildi = True
        r.denetle("ucuncu istemci reddedildi", ucuncu_reddedildi)
    finally:
        ikinci.kapat()


def hiz_testi(m, r):
    print("Giris polislemesi: 1 s icinde 300 istek (sinir 100/s + 20 patlama)")
    oncesi = m.input_oku(12, 1)[0]
    aralik, m.aralik = m.aralik, 0.0
    gecen = mesgul = 0
    t0 = time.perf_counter()
    while time.perf_counter() - t0 < 1.0 and gecen + mesgul < 300:
        try:
            m.input_oku(0, 1)
            gecen += 1
        except ModbusHatasi as h:
            if h.kod != 6:
                raise
            mesgul += 1
    sure = time.perf_counter() - t0
    m.aralik = aralik
    time.sleep(0.5)                          # kova yeniden dolsun
    sonrasi = m.input_oku(12, 1)[0]
    print(f"    {sure:.2f} s: {gecen} islendi, {mesgul} exception 06; "
          f"NET_POLICED_DROPS {oncesi} -> {sonrasi}")
    r.denetle("fazla istekler exception 06 aldi", mesgul > 0)
    r.denetle("1 s'de islenen <= 100 + 20 + pay", gecen <= 125, f"({gecen})")
    r.denetle("NET_POLICED_DROPS artti", sonrasi - oncesi >= mesgul, f"({sonrasi - oncesi})")


def estop_testi(m, r):
    print("E-STOP (HNG-S-02): sifresiz kurulur, Modbus'tan kaldirilamaz")
    m.coil_yaz(COIL_ESTOP, True)
    s = m.input_oku(1, 1)[0]
    r.denetle("SYSTEM_STATE = ESTOP", s == 2, f"({SISTEM.get(s, s)})")
    r.denetle("DI ESTOP_ACTIVE = 1", m.bitler(2, 0, 1) == [1])
    r.hata_bekle("E-STOP kaldirma (coil 0 = 0) -> 03", 3, lambda: m.coil_yaz(COIL_ESTOP, False))
    print("    Not: E-STOP kartta reset ile kalkar (F7'de guvenli posta kutusuyla).")


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 Modbus TCP kabul testi")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("--port", type=int, default=502, help="Modbus TCP portu")
    ap.add_argument("-n", "--tekrar", type=int, default=200,
                    help="gecikme olcumu icin FC04 0-21 okuma sayisi")
    ap.add_argument("--hiz", action="store_true", help="100 istek/s sinirini dene")
    ap.add_argument("--estop", action="store_true",
                    help="E-STOP coil'ini dene (kart resetlenene kadar ESTOP'ta kalir)")
    arg = ap.parse_args()

    print(f"HANGAR-3 Modbus testi -> {arg.ip}:{arg.port}, Unit ID 1")
    t0 = time.perf_counter()
    try:
        m = Istemci(arg.ip, arg.port)
    except OSError as h:
        print(f"Baglanti kurulamadi: {h}")
        print("Kart acik mi, kablo takili mi, 'ping 192.168.10.2' cevap veriyor mu?")
        return 1
    print(f"Baglandi ({(time.perf_counter() - t0) * 1000:.1f} ms, TCP uclu el sikisma)")

    r = Rapor()
    try:
        s = sistem_testi(m, r)
        robot_testi(m, r, s[4])
        yazma_testi(m, r)
        hata_testi(m, r)
        akis_testi(m, r)
        istemci_testi(arg.ip, arg.port, r)

        print(f"Gecikme: FC04 0-21, {arg.tekrar} istek")
        m.rtt.clear()
        for _ in range(arg.tekrar):
            m.input_oku(0, IN_SISTEM_BOYU)
        rtt = sorted(x * 1000 for x in m.rtt)
        print(f"    RTT min {rtt[0]:.2f} / medyan {rtt[len(rtt) // 2]:.2f} / "
              f"maks {rtt[-1]:.2f} ms")
        r.denetle(f"{arg.tekrar} istegin hepsi cevaplandi", len(rtt) == arg.tekrar)

        if arg.hiz:
            time.sleep(1.0)
            hiz_testi(m, r)
        if arg.estop:
            estop_testi(m, r)
    except (OSError, ValueError, ModbusHatasi) as h:
        r.denetle("beklenmeyen hata", False, f"({type(h).__name__}: {h})")
    finally:
        m.kapat()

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
