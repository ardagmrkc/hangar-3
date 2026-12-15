#!/usr/bin/env python3
"""HANGAR-3 F2-F7: Modbus TCP kabul testi.

Karta (varsayilan 192.168.10.2:502, Unit ID 1) baglanir ve ICD'deki register
haritasini dogrular: FC01, FC02, FC03, FC04, FC05, FC06, FC16, exception
kodlari, TCP akisinda bolunmus/birlesik istekler ve robot tablosu. F4: siparis
ozeti, siparis / urun / is tablolari okunur, siparis komutu register'larinin
deger denetimleri ve AUTO_RESTOCK coil'i denenir (siparis verilmez; 50
siparislik kabul tools/siparis_test.py'de). F5: fault kaydi (400-431) ve
guvenlik blogu (440-471) okunur; sistem komutu (HR 20-22) ile BAKIM modu ve
CAPS_OVERRIDE denenir (gecersiz maske NACK), sonra eski haline dondurulur.
F7: komutlar (HR 2-3, 10-12, 20-22) duz Modbus'tan yazilamaz (exception 02);
hepsi AES-128-GCM ile muhurlenip guvenli posta kutusundan (HR 1000) gider
(tools/hangar_guvenli.py). Replay, kurcalama, yanlis oturum ve bicim hatasi
exception 03 alir ve sayaclarda (IN 2080-2095) gorunur.
pymodbus gerekmez; F7 icin cryptography paketi gerekir.

Ornekler:
    python tools/modbus_test.py                       # kart
    python tools/modbus_test.py --ip 127.0.0.1 --port 1502   # PC simulatoru
    python tools/modbus_test.py --hiz                 # 100 istek/s siniri
    python tools/modbus_test.py --estop               # E-STOP (reset gerekir!)
Cikis kodu: 0 = butun denetimler gecti, 1 = en az biri basarisiz.

Yazdigi her ayari (TELEM_PERIOD_MS, LOG_LEVEL, RNG_SEED, coil 1-2) test
sonunda eski degerine geri yazar. F3: RNG_SEED yazmak (F7: FILO_URET, yalnizca
Debug ve simulator) filoyu o tohumla yeniden uretir; eski tohum geri yazilinca
ayni filo geri gelir. E-STOP coil'i yalnizca --estop ile denenir; coil'e 0
yazmak E-STOP'u kaldirmaz (HNG-S-02); kaldirma posta kutusundan ESTOP 0
komutuyla yapilir ve test sonunda yapilir.
"""
import argparse
import socket
import struct
import sys
import time

import hangar_guvenli as hg

# ---- ICD (firmware/App/net/regmap.h ve hangar_types.h ile ayni) ------------
FW_SURUMU = 0x0200
IN_SISTEM_BOYU = 22
IN_ROBOT_TABAN, ROBOT_BLOK = 100, 16
IN_FAULT, IN_TIMING, IN_SECURE = 400, 1700, 2000
IN_DEVIR = 1600                     # F6 ariza devri blogu, 32 register
IN_GUVENLIK = 440
HR_SYS = 20                         # SYS_COMMAND, ARG1, ARG2
SYS_KARA_KUTU, SYS_ESTOP_KALDIR, SYS_MOD, SYS_CAPS = 1, 2, 3, 4
SONUC = {0: "YOK", 1: "TAMAM", 2: "RED", 3: "DEGISMEDI", 4: "DOLU"}
GV_SON_KOMUT, GV_SON_SONUC, GV_SAYAC, GV_CAPS_RED = 0, 1, 2, 3
GV_LOG_DROPS, GV_ENJEKSIYON, GV_CAPS_OVERRIDE = 12, 15, 16
HR_TELEM, HR_LOG, HR_SEED = 0, 1, 2
HR_ORDER_SKU, HR_ORDER_KM, HR_COMMAND = 10, 11, 12
COIL_ESTOP, COIL_TELEM, COIL_LOG, COIL_AUTO_RESTOCK = 0, 1, 2, 3
# F4 bloklari (regmap.h): ozet, siparis, urun, is tablosu
IN_DSP, IN_SIPARIS, IN_URUN, IN_IS = 600, 650, 800, 1200
DSP_BOYU, SIPARIS_BOYU, URUN_BOYU, IS_BOYU = 48, 112, 400, 385   # urun: 100 yuva x 4
GIRIS_DUGUMLERI = (96, 192, 288)        # uc GIRIS kapisi (-1, 2/5/8): (satir + 1) * 32
GIRIS_KAPASITE = 30                     # kapi basina bekleyen urun
DSP_KOMUT_SAYACI, DSP_OTOMATIK_STOK, DSP_ENV_TUTARLI = 14, 17, 30
# F4 haritasi (harita.h): hucre 2500 mm, sutun -1..30, satir -1..10
HUCRE_MM, DUGUM_SAYISI, DUGUM_YOK = 2500, 384, 0xFFFF

SISTEM = {0: "INIT", 1: "RUN", 2: "ESTOP", 3: "SAFE"}
RESET = {0: "POR", 1: "PIN", 2: "IWDG", 3: "SW", 4: "FAULT"}
MOD = {0: "NORMAL", 1: "YANGIN", 2: "SIZINTI", 3: "BAKIM"}
TIP = {0: "GEZGIN", 1: "TASIYICI", 2: "AGIR", 3: "HAZMAT", 4: "SAYIM",
       5: "KONTROL", 6: "YUKLEYICI", 7: "SERVIS"}
TIP_CAPS = {0: 0x0007, 1: 0x000B, 2: 0x0019, 3: 0x002F, 4: 0x0043, 5: 0x0082, 6: 0x0108,
            7: 0x0201}      # F6: SERVIS = MOVE | SERVIS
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
        "epoch": blok[12], "hb": blok[13], "urun": blok[14], "hedef": blok[15],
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
        if not (rb["id"] == 0x10 + k and rb["tip"] in TIP and rb["depo"] < 3
                and rb["caps"] == TIP_CAPS.get(rb["tip"]) and 0 <= rb["batarya"] <= 100
                and -HUCRE_MM <= rb["x"] < 31 * HUCRE_MM and -HUCRE_MM <= rb["y"] < 11 * HUCRE_MM
                and (rb["hedef"] == DUGUM_YOK or rb["hedef"] < DUGUM_SAYISI)):
            tamam = False
            print(f"      ^ tutarsiz kayit: {rb}")
    r.denetle("robot kayitlari ICD ile tutarli", tamam)
    bos = all(v == 0 for v in regs[robot_sayisi * ROBOT_BLOK:])
    r.denetle(f"filoda olmayan {16 - robot_sayisi} blok sifir", bos)
    depolar = {rb["depo"] for rb in robotlar[:robot_sayisi]}
    r.denetle("robotlar 3 depoya dagitilmis", depolar == {0, 1, 2}, f"({sorted(depolar)})")
    print("FC04 fault kaydi 400-431, guvenlik 440-471; zamanlama tablosu 1700-1819 (F8), 2000")
    f = m.input_oku(IN_FAULT, 32)
    g = m.input_oku(IN_GUVENLIK, 32)
    gorev = bytes(b for v in f[20:28] for b in (v >> 8, v & 0xFF)).split(b"\0")[0]
    print(f"    fault tipi {f[0]}, ardisik {f[1]}, PC {u32(f, 2):08X}, gorev {gorev.decode('ascii', 'replace')!r}, "
          f"satir {u32(f, 18)}; LOG_DROPS {u32(g, GV_LOG_DROPS)}, CAPS_RED {g[GV_CAPS_RED]}")
    r.denetle("fault tipi 0-7 (0: kayit yok)", 0 <= f[0] <= 7, f"({f[0]})")
    r.denetle("fault yoksa blok 0", f[0] != 0 or not any(f))
    r.denetle("1700-1819 (F8 zamanlama tablosu) tek istekte okunabiliyor", len(m.input_oku(IN_TIMING, 120)) == 120)
    r.denetle("2000-2071 (F7 yanit), 2080-2095 ve 2096-2127 okunabiliyor",
              len(m.input_oku(IN_SECURE, 72)) == 72 and len(m.input_oku(hg.IN_SECURE_STAT, 16)) == 16 and
              len(m.input_oku(hg.IN_KRIPTO_OLCUM, hg.KRIPTO_OLCUM_BOYU)) == hg.KRIPTO_OLCUM_BOYU)


def yazma_testi(m, gv, r):
    print("FC03 / FC16 / FC06 holding register'lar")
    eski = m.holding_oku(0, 4)
    print(f"    TELEM_PERIOD_MS {eski[0]}, LOG_LEVEL {eski[1]}, RNG_SEED {u32(eski, 2):#010x}")
    filo_once = filo_kimligi(m)
    try:
        m.registerler_yaz(0, [250, 3])
        r.denetle("FC16 2 register yazildi, geri okundu", m.holding_oku(0, 2) == [250, 3])
        m.tek_register_yaz(HR_TELEM, 150)
        r.denetle("FC06 TELEM_PERIOD_MS = 150", m.holding_oku(HR_TELEM, 1) == [150])
        r.hata_bekle("FC06 TELEM_PERIOD_MS = 1 -> exception 03", 3,
                     lambda: m.tek_register_yaz(HR_TELEM, 1))
        r.hata_bekle("FC16 karisik (biri gecersiz) -> 03", 3,
                     lambda: m.registerler_yaz(0, [500, 9]))
        r.hata_bekle("FC16 0-3 (RNG_SEED duz yoldan, F7) -> 02", 2,
                     lambda: m.registerler_yaz(0, [500, 3, 0xCAFE, 0xF00D]))
        r.denetle("reddedilen FC16'lar hicbir sey yazmadi (atomik)",
                  m.holding_oku(0, 4) == [150, 3] + eski[2:])
    finally:
        m.registerler_yaz(0, eski[:2])
    r.denetle("eski degerler geri yazildi", m.holding_oku(0, 4) == eski)

    print("F7: filo yeniden uretimi (FILO_URET, posta kutusu)")
    p = gv.filo_uret(0xCAFEF00D)
    if p == hg.IZIN:
        print("    FILO_URET kapali (Release derleme): denenmedi")
        r.denetle("FILO_URET -> IZIN, tohum degismedi", m.holding_oku(HR_SEED, 2) == eski[2:])
        return
    try:
        r.denetle("FILO_URET 0xCAFEF00D -> TAMAM", p == hg.TAMAM, f"({hg.SONUC.get(p, p)})")
        r.denetle("RNG_SEED = 0xCAFEF00D", m.holding_oku(HR_SEED, 2) == [0xCAFE, 0xF00D])
        time.sleep(0.2)
        print(f"    filo yeniden uretildi, {m.input_oku(4, 1)[0]} robot")
    finally:
        gv.filo_uret(u32(eski, 2))
    time.sleep(0.2)
    r.denetle("eski tohumla ayni filo geri geldi (id, tip)", filo_kimligi(m) == filo_once)

    print("FC01 / FC05 coil'ler, FC02 discrete input'lar")
    c = m.bitler(1, 0, 4)
    print(f"    coil: ESTOP_ENGAGE {c[0]}, TELEMETRY_ENABLE {c[1]}, LOG_STREAM_ENABLE {c[2]}, "
          f"AUTO_RESTOCK {c[3]}")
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
    r.hata_bekle("FC03 adres 1071 (posta kutusu disi) -> 02", 2, lambda: m.holding_oku(1071, 1))
    r.hata_bekle("FC02 adres 4 -> 02", 2, lambda: m.bitler(2, 4, 1))
    r.hata_bekle("FC01 adres 4 -> 02", 2, lambda: m.bitler(1, 4, 1))
    r.hata_bekle("FC2B (desteklenmiyor) -> 01", 1, lambda: m.istek(bytes([0x2B, 0x0E, 0x01, 0x00])))
    r.hata_bekle("FC15 (desteklenmiyor) -> 01", 1,
                 lambda: m.istek(bytes([0x0F, 0, 0, 0, 1, 1, 1])))
    r.hata_bekle("Unit ID 2 -> 0B", 0x0B,
                 lambda: m.istek(struct.pack(">BHH", 4, 0, 1), unit=2))


def f4_testi(m, gv, r):
    print("F4: siparis ozeti 600-647, siparisler 650-761, urunler 800-1199, isler 1200-1584")
    ozet = m.input_oku(IN_DSP, DSP_BOYU)
    siparis = m.input_oku(IN_SIPARIS, SIPARIS_BOYU)
    urun = []
    for adres in range(IN_URUN, IN_URUN + URUN_BOYU, 100):
        urun += m.input_oku(adres, 100)
    isler = []
    for adres in range(IN_IS, IN_IS + IS_BOYU, 125):
        isler += m.input_oku(adres, min(125, IN_IS + IS_BOYU - adres))
    print(f"    siparis alinan {ozet[0]}, teslim {ozet[1]}, basarisiz {ozet[2]}, aktif {ozet[6]}; "
          f"urun {ozet[23]}, stok {ozet[40:46]}, is {isler[0]}")
    r.denetle("F4 bloklari okundu (48 + 112 + 400 + 385)",
              (len(ozet), len(siparis), len(urun), len(isler)) == (48, 112, 400, 385))
    r.denetle("ENV_TUTARLI = 1", ozet[DSP_ENV_TUTARLI] == 1)
    n = isler[0]
    r.denetle("is listesi: sayi <= 64, listenin otesi 0", n <= 64 and not any(isler[1 + 6 * n:]),
              f"({n})")
    urunler = [urun[i:i + 4] for i in range(0, URUN_BOYU, 4) if urun[i]]
    r.denetle("urun sayisi ozetteki aktif urunle ayni", len(urunler) == ozet[23],
              f"({len(urunler)} / {ozet[23]})")
    r.denetle("urun kayitlari: sku 0-5, durum 1-5, dugum gecerli",
              all((u[1] >> 8) < 6 and 1 <= (u[1] & 0xFF) <= 5 and (u[2] < DUGUM_SAYISI or u[2] == DUGUM_YOK)
                  for u in urunler))
    kapida = [sum(1 for u in urunler if (u[1] & 0xFF) == 5 and u[2] == d) for d in GIRIS_DUGUMLERI]
    r.denetle("GIRISTE urunler uc kapidan birinde, kapi basina <= 30",
              sum(kapida) == sum(1 for u in urunler if (u[1] & 0xFF) == 5) and max(kapida) <= GIRIS_KAPASITE,
              f"({kapida})")
    r.denetle("COMMAND her zaman 0 okunur", m.holding_oku(HR_COMMAND, 1) == [0])

    print("F4: siparis komutu register'lari (10-12) ve AUTO_RESTOCK (coil 3)")
    eski = m.holding_oku(HR_ORDER_SKU, 2)
    sayac = m.input_oku(IN_DSP + DSP_KOMUT_SAYACI, 1)[0]
    r.hata_bekle("FC16 10-12 duz yoldan (F7) -> 02", 2,
                 lambda: m.registerler_yaz(HR_ORDER_SKU, [0, 10, 1]))
    r.hata_bekle("FC06 COMMAND duz yoldan (F7) -> 02", 2, lambda: m.tek_register_yaz(HR_COMMAND, 1))
    r.denetle("ORDER_NEW sku 6 -> DEGER", gv.siparis(1, 6, 10) == hg.DEGER)
    r.denetle("ORDER_NEW km 0 -> DEGER", gv.siparis(1, 0, 0) == hg.DEGER)
    r.denetle("ORDER_NEW km 2001 -> DEGER", gv.siparis(1, 0, 2001) == hg.DEGER)
    r.denetle("ORDER_NEW komut 3 -> DEGER", gv.siparis(3, 0, 10) == hg.DEGER)
    r.hata_bekle("FC03 adres 13 -> 02", 2, lambda: m.holding_oku(13, 1))
    r.hata_bekle("FC04 adres 648 (bosluk) -> 02", 2, lambda: m.input_oku(648, 1))
    r.hata_bekle("FC04 1199-1200 (urun|is siniri) -> 02", 2, lambda: m.input_oku(1199, 2))
    r.hata_bekle("FC04 adres 1585 -> 02", 2, lambda: m.input_oku(1585, 1))
    r.hata_bekle("FC04 adres 500 (F8 oncesi zamanlama tablosu, bos) -> 02", 2, lambda: m.input_oku(500, 1))
    time.sleep(0.1)
    r.denetle("gecersiz komutlar Dispatcher'a gitmedi, ayarlar degismedi",
              m.input_oku(IN_DSP + DSP_KOMUT_SAYACI, 1)[0] == sayac
              and m.holding_oku(HR_ORDER_SKU, 2) == eski)
    oto = m.bitler(1, COIL_AUTO_RESTOCK, 1)[0]
    try:
        m.coil_yaz(COIL_AUTO_RESTOCK, not oto)
        time.sleep(0.1)
        r.denetle("FC05 AUTO_RESTOCK degisti, ozette de gorunuyor",
                  m.bitler(1, COIL_AUTO_RESTOCK, 1) == [int(not oto)]
                  and m.input_oku(IN_DSP + DSP_OTOMATIK_STOK, 1) == [int(not oto)])
    finally:
        m.coil_yaz(COIL_AUTO_RESTOCK, bool(oto))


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


def sys_komut(m, gv, komut, arg1=0, arg2=0):
    """Sistem komutu (F7: posta kutusu); Safety'nin sonucu guvenlik blogundan.
    Posta kutusu reddederse (DEGER, IZIN, TIP) None."""
    once = m.input_oku(IN_GUVENLIK + GV_SAYAC, 1)[0]
    if komut == SYS_MOD:
        p = gv.mod(arg1, arg2)
    elif komut == SYS_CAPS:
        p = gv.caps(arg1, arg2)
    elif komut == SYS_ESTOP_KALDIR:
        p = gv.estop_kaldir()
    else:
        p = gv.sistem(komut, arg1, arg2)
    if p != hg.TAMAM:
        return None
    for _ in range(20):
        g = m.input_oku(IN_GUVENLIK, 32)
        if g[GV_SAYAC] != once:
            return g
        time.sleep(0.05)
    return g


def f5_testi(m, gv, r):
    print("F5: sistem komutlari (F7: posta kutusu): BAKIM modu, CAPS_OVERRIDE, NACK")
    s = m.input_oku(0, IN_SISTEM_BOYU)
    eski_modlar = list(s[5:8])
    t = robot_tablosu(m)
    robotlar = [robot_coz(t[i:i + ROBOT_BLOK]) for i in range(0, len(t), ROBOT_BLOK)]
    hedef = next((k for k, rb in enumerate(robotlar[:s[4]]) if rb["depo"] == 2), None)
    g = sys_komut(m, gv, SYS_MOD, 2, 3) or [0] * 32     # depo C BAKIM
    r.denetle("MODE_SET -> TAMAM", SONUC.get(g[GV_SON_SONUC]) in ("TAMAM", "DEGISMEDI"),
              f"({SONUC.get(g[GV_SON_SONUC], g[GV_SON_SONUC])})")
    time.sleep(0.2)
    r.denetle("DEPOT_MODE_C = BAKIM", m.input_oku(7, 1)[0] == 3)
    if hedef is not None:
        rb = robot_coz(m.input_oku(IN_ROBOT_TABAN + hedef * ROBOT_BLOK, ROBOT_BLOK))
        r.denetle("BAKIM deposundaki robotun efektif yetenegi 0", rb["eff"] == 0, f"({rb['eff']:#06x})")
    sys_komut(m, gv, SYS_MOD, 2, eski_modlar[2])

    red = m.input_oku(IN_GUVENLIK + GV_CAPS_RED, 1)[0]
    g = sys_komut(m, gv, SYS_CAPS, 0, 0x0018) or [0] * 32   # CARRY | HEAVY, MOVE yok
    r.denetle("gecersiz CAPS_OVERRIDE -> RED (NACK)", g[GV_SON_SONUC] == 2,
              f"({SONUC.get(g[GV_SON_SONUC], g[GV_SON_SONUC])})")
    r.denetle("CAPS_RED artti", g[GV_CAPS_RED] == red + 1, f"({red} -> {g[GV_CAPS_RED]})")
    eski = g[GV_CAPS_OVERRIDE]
    g = sys_komut(m, gv, SYS_CAPS, 0, 0x0001) or [0] * 32   # yalnizca MOVE
    r.denetle("gecerli CAPS_OVERRIDE -> TAMAM ve 456'da gorunur",
              g[GV_SON_SONUC] == 1 and g[GV_CAPS_OVERRIDE] == 0x0001)
    time.sleep(0.2)
    rb = robot_coz(m.input_oku(IN_ROBOT_TABAN, ROBOT_BLOK))
    r.denetle("robot 0x10 efektif yetenegi <= MOVE", (rb["eff"] & ~0x0001) == 0, f"({rb['eff']:#06x})")
    sys_komut(m, gv, SYS_CAPS, 0, eski)
    r.denetle("gecersiz depo (MODE_SET depo 3) -> DEGER", gv.mod(3, 0) == hg.DEGER)
    r.hata_bekle("FC16 20-22 duz yoldan (F7) -> 02", 2,
                 lambda: m.registerler_yaz(HR_SYS, [SYS_MOD, 2, 0]))
    if m.input_oku(IN_GUVENLIK + GV_ENJEKSIYON, 1)[0] != 0:
        # IAR Debug: gecerli tur karti gercekten fault ile resetler (ve
        # ardisik fault sayacini artirir); yalnizca gecersiz turler denenir.
        print("    Debug derleme (ENJEKSIYON = 1): gercek enjeksiyon denenmedi")
        r.denetle("FAULT_INJECT tur 0 -> DEGER", gv.sistem(hg.SYS_ENJEKSIYON, 0) == hg.DEGER)
        r.denetle("FAULT_INJECT tur 12 -> DEGER", gv.sistem(hg.SYS_ENJEKSIYON, 12) == hg.DEGER)
    else:
        r.denetle("FAULT_INJECT (release / simulator) -> IZIN",
                  gv.sistem(hg.SYS_ENJEKSIYON, 1) == hg.IZIN)

    # F6: ariza devri blogu 1600-1631 ve ROBOT_ARIZA (6) dogrulamasi; gecerli
    # ariza enjekte edilmez (tools/failover_test.py)
    dv = m.input_oku(IN_DEVIR, 32)
    print(f"    devir blogu: ariza {dv[0]}, devir {dv[2]}, en uzun {dv[8]} ms, maske {dv[9]:#06x}, "
          f"ROBOT_ARIZA {'acik' if dv[11] else 'kapali'}")
    print(f"    onarim: kendini toparlama {dv[12]}, servis ustlenme {dv[13]}, servis onarim {dv[14]}, "
          f"en uzun servis {dv[15] / 10:.1f} s")
    r.denetle("1600-1631 okunabiliyor, servis onarim <= ustlenme", dv[14] <= dv[13],
              f"({dv[13]}, {dv[14]})")
    r.hata_bekle("1631-1632 blok disi -> 02", 2, lambda: m.input_oku(IN_DEVIR + 31, 2))
    if dv[11] != 0:
        for ad, a1, a2 in (("robot 16", 16, 3), ("kod 5", 0, 5), ("kalici kod 5", 0, 0x45),
                           ("kalici onarim (0x40)", 0, 0x40)):
            p = gv.sistem(hg.SYS_ROBOT_ARIZA, a1, a2)
            r.denetle(f"ROBOT_ARIZA {ad} -> DEGER", p == hg.DEGER, f"({hg.SONUC.get(p, p)})")
    else:
        p = gv.sistem(hg.SYS_ROBOT_ARIZA, 0, 3)
        r.denetle("ROBOT_ARIZA (release) -> IZIN", p == hg.IZIN, f"({hg.SONUC.get(p, p)})")
    r.denetle("SISTEM komut 7 (F8 ZAMANLAMA_SIFIRLA) -> TAMAM", gv.sistem(7) == hg.TAMAM)
    r.denetle("SISTEM komut 8 -> TIP", gv.sistem(8) == hg.TIP)
    r.denetle("SISTEM komut MOD (kendi tipi var) -> TIP", gv.sistem(SYS_MOD, 0, 0) == hg.TIP)


def f7_testi(m, gv, r):
    print("F7: guvenli posta kutusu (HR 1000, IN 2000 / 2080): replay, kurcalama, bicim")
    k = gv.sayaclar()
    print(f"    SESSION_ID {gv.sid.hex().upper()}, son sayac {k['son_sayac']}, kabul {k['kabul']}, "
          f"etiket {k['etiket']}, replay {k['replay']}, bicim {k['bicim']}, arka uc {k['arka_uc']}")
    r.denetle("DI SECURE_SESSION_READY = 1", gv.hazir)
    r.hata_bekle("FC06 HR 2 (RNG_SEED) duz yoldan -> 02", 2, lambda: m.tek_register_yaz(HR_SEED, 1))
    r.hata_bekle("FC06 HR 20 (ESTOP_RELEASE) duz yoldan -> 02", 2,
                 lambda: m.tek_register_yaz(HR_SYS, SYS_ESTOP_KALDIR))
    r.denetle("HR 1000-1070 her zaman 0 okunur", not any(m.holding_oku(hg.HR_SECURE_REQ, 71)))

    eski_mod = m.input_oku(5, 1)[0]
    p = gv.mod(0, eski_mod)
    r.denetle("dogru muhurlu MODE_SET -> TAMAM, yanit dogrulandi", p == hg.TAMAM,
              f"({hg.SONUC.get(p, p)})")
    sayac = gv.sayac
    k1 = gv.sayaclar()
    r.denetle("SON_SAYAC = gonderilen sayac", k1["son_sayac"] == sayac, f"({k1['son_sayac']}, {sayac})")
    cerceve = gv.cerceve([hg.TIP_MODE_SET, 0, eski_mod], sayac)
    r.hata_bekle("ayni cerceve tekrar (replay) -> 03", 3, lambda: gv.ham_yaz(cerceve))
    eski = gv.cerceve([hg.TIP_MODE_SET, 0, eski_mod], sayac - 1)
    r.hata_bekle("eski sayacli gecerli cerceve -> 03", 3, lambda: gv.ham_yaz(eski))
    yeni = gv.cerceve([hg.TIP_MODE_SET, 0, eski_mod], sayac + 1)
    for ad, i in (("sayac", 5), ("sifreli metin", 7), ("etiket", len(yeni) - 1)):
        bozuk = bytearray(yeni)
        bozuk[i] ^= 0x01
        r.hata_bekle(f"kurcalanmis {ad} -> 03", 3, lambda: gv.ham_yaz(bytes(bozuk)))
    yanlis = hg.GuvenliOturum.__new__(hg.GuvenliOturum)
    yanlis.sid, yanlis.birim = bytes(8), 1
    yanlis.aes = hg.AESGCM(hg.oturum_anahtari(gv.psk, yanlis.sid))
    r.hata_bekle("baska oturumun anahtariyla -> 03", 3,
                 lambda: gv.ham_yaz(yanlis.cerceve([hg.TIP_MODE_SET, 0, eski_mod], sayac + 1)))
    r.hata_bekle("22 bayt (etiketten kisa) -> 03", 3, lambda: gv.ham_yaz(yeni[:22]))
    r.hata_bekle("VER 2 -> 03", 3, lambda: gv.ham_yaz(b"\x02" + yeni[1:]))
    r.hata_bekle("boy 141 -> 03", 3, lambda: m.registerler_yaz(hg.HR_SECURE_REQ, [141] + [0] * 70))
    k2 = gv.sayaclar()
    r.denetle("replay sayaci +2", k2["replay"] == k1["replay"] + 2, f"({k1['replay']} -> {k2['replay']})")
    r.denetle("etiket hatasi +4", k2["etiket"] == k1["etiket"] + 4, f"({k1['etiket']} -> {k2['etiket']})")
    r.denetle("bicim hatasi +3", k2["bicim"] == k1["bicim"] + 3, f"({k1['bicim']} -> {k2['bicim']})")
    r.denetle("reddedilenler sayaci ilerletmedi, kabul degismedi",
              k2["son_sayac"] == sayac and k2["kabul"] == k1["kabul"])
    r.denetle("yanit hala son kabul edilen isteginki", gv.yanit_oku(sayac) == (hg.TIP_MODE_SET, hg.TAMAM))
    p = gv.mod(0, eski_mod)
    r.denetle("reddedilenlerden sonra gecerli komut kabul edilir", p == hg.TAMAM and gv.sayac == sayac + 1)
    kripto_testi(m, gv, r)


def kripto_testi(m, gv, r):
    """Arka uc: kartta CRYP oz testi gecmis ve etkin olmali; simulatorde
    birim yoktur (yazilim, olcum yok). Iki arka ucun acilis olcumu."""
    print("F7: kripto arka ucu (IN 2096-2127): CRYP oz testi ve acilis olcumu")
    o = hg.kripto_olcum(m)
    for satir in hg.olcum_tablosu(o):
        print("    " + satir)
    arka_uc = gv.sayaclar()["arka_uc"]
    r.denetle("CRYP oz testi kalmadi", o["durum"] != hg.CRYP_TEST_KALDI, f"(denetim {o['oz_test']})")
    r.denetle("arka uc (2093) CRYP durumuyla tutarli",
              arka_uc == (1 if o["durum"] == hg.CRYP_ETKIN else 0), f"({arka_uc}, {hg.CRYP_DURUM.get(o['durum'])})")
    if o["durum"] == hg.CRYP_YOK:
        r.denetle("CRYP yok (simulator): olcum yok", o["tekrar"] == 0 and o["oz_test"] == 0xFFFF)
        return
    r.denetle("oz test gecti, olcum yapildi", o["oz_test"] == 0 and o["tekrar"] > 0 and o["mhz"] > 0,
              f"({o['oz_test']}, {o['tekrar']}, {o['mhz']} MHz)")
    hepsi = all(0 < o["sure"][(i, a)][1] <= o["sure"][(i, a)][0]
                for i in range(len(hg.OLCUM_ISLERI)) for a in range(len(hg.ARKA_UCLAR)))
    r.denetle("her is ve arka uc icin 0 < sicak_min <= soguk_max", hepsi)
    r.denetle("CRYP her iste yazilimdan hizli (soguk_max)",
              all(o["sure"][(i, 1)][0] < o["sure"][(i, 0)][0] for i in range(len(hg.OLCUM_ISLERI))))


def estop_testi(m, gv, r):
    print("E-STOP (HNG-S-02): sifresiz kurulur, coil'den kaldirilamaz")
    m.coil_yaz(COIL_ESTOP, True)
    time.sleep(0.1)
    s = m.input_oku(1, 1)[0]
    r.denetle("SYSTEM_STATE = ESTOP", s == 2, f"({SISTEM.get(s, s)})")
    r.denetle("DI ESTOP_ACTIVE = 1", m.bitler(2, 0, 1) == [1])
    r.hata_bekle("E-STOP kaldirma (coil 0 = 0) -> 03", 3, lambda: m.coil_yaz(COIL_ESTOP, False))
    g = sys_komut(m, gv, SYS_ESTOP_KALDIR) or [0] * 32
    time.sleep(0.1)
    s = m.input_oku(1, 1)[0]
    r.denetle("ESTOP_RELEASE (posta kutusu) -> RUN", g[GV_SON_SONUC] == 1 and s == 1,
              f"({SONUC.get(g[GV_SON_SONUC])}, {SISTEM.get(s, s)})")


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 Modbus TCP kabul testi")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("--port", type=int, default=502, help="Modbus TCP portu")
    ap.add_argument("-n", "--tekrar", type=int, default=200,
                    help="gecikme olcumu icin FC04 0-21 okuma sayisi")
    ap.add_argument("--hiz", action="store_true", help="100 istek/s sinirini dene")
    ap.add_argument("--estop", action="store_true",
                    help="E-STOP coil'ini dene (sonunda ESTOP_RELEASE ile kaldirilir)")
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
        gv = hg.GuvenliOturum(m)
        s = sistem_testi(m, r)
        robot_testi(m, r, s[4])
        yazma_testi(m, gv, r)
        hata_testi(m, r)
        f4_testi(m, gv, r)
        f5_testi(m, gv, r)
        f7_testi(m, gv, r)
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
            estop_testi(m, gv, r)
    except (OSError, ValueError, ModbusHatasi, hg.GuvenliHata) as h:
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
