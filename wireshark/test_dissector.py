#!/usr/bin/env python3
"""wireshark/hangar.lua testi: bilinen cercevelerden pcap uretir, tshark'a
dissector'u yukletip alanlari ve filtreleri denetler.

Cerceveler firmware'in kodlayicisiyla ayni kurallarla uretilir; ikisi
dogrudan dokumandan / host testlerinden alinmis altin ornektir:
  - dokumandaki E-STOP: A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34
  - test_telemetri.c'deki robot kaydi (0x1A, x 42000, y -4000, vx -1500 ...)
F4 is ve siparis mesajlari bus.h'deki yuk duzenleriyle uretilir (16 bit
alanlar big-endian); hucre dugumu = (satir + 1) * 32 + (sutun + 1).
F5: MODE_SET, CAPS_OVERRIDE, ACK/NACK (big-endian) ve LOG_RECORD; log
kayitlari log_kayit.h'deki 32 baytlik little-endian log_rec_t'dir.
F6: FAULT_REPORT, SERVIS, HEARTBEAT'te dugum (big-endian) ve ariza devri /
servis log olaylari.
F7: Modbus TCP'deki guvenli posta kutusu (hangar_posta: HR 1000'e FC16
istegi, IN 2000 yaniti, ayni istegin tekrari, bicimsiz cerceve) ve
SEC_REPLAY log kaydi. Posta cercevesi posta_kutusu.h bicimindedir; sifreli
metin ve etiket rastgele baytlardir (Lua etiketi dogrulamaz).

Kullanim: python wireshark/test_dissector.py [--tshark YOL]
Cikis kodu: 0 = hepsi gecti, 1 = en az biri basarisiz, 2 = tshark yok.
Yalnizca Python standart kutuphanesi.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

BURASI = os.path.dirname(os.path.abspath(__file__))
LUA = os.path.join(BURASI, "hangar.lua")

KART_MAC = bytes.fromhex("02484E470001")
PC_MAC = bytes.fromhex("020000000010")      # ornek (yerel yonetilen) adres
YAYIN_MAC = b"\xff" * 6
KART_IP, PC_IP, YAYIN_IP = (192, 168, 10, 2), (192, 168, 10, 1), (192, 168, 10, 255)

DOKUMAN_ESTOP = bytes.fromhex("A55A027F01FF0000002A000100EE34")


def crc16(veri):
    crc = 0xFFFF
    for b in veri:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cerceve(tip, src, dst, sira, yuk, bayrak=0, etiket=b""):
    govde = struct.pack(">BBBBBBHH", 0x02, tip, src, dst, bayrak, 0, sira, len(yuk)) + yuk
    return b"\xA5\x5A" + govde + struct.pack(">H", crc16(govde)) + etiket


def robot_kaydi(id_, durum, x, y, z, vx, vy, vz, bat, ariza, is_, epoch):
    return struct.pack(">BBiiihhhBBHH", id_, durum, x, y, z, vx, vy, vz, bat, ariza, is_, epoch)


def log_kaydi(seq, src, seviye, olay, args=b"", ts=0, bozuk=False):
    govde = struct.pack("<IHBBH", ts, seq, src, seviye, olay) + args.ljust(20, b"\0")
    crc = crc16(govde) ^ (0xFFFF if bozuk else 0)
    return govde + struct.pack("<H", crc)


def dugum(sutun, satir):
    return (satir + 1) * 32 + (sutun + 1)


def ip_saglama(baslik):
    t = sum(struct.unpack(">10H", baslik))
    t = (t & 0xFFFF) + (t >> 16)
    t = (t & 0xFFFF) + (t >> 16)
    return (~t) & 0xFFFF


def paket(veri, dport, yayin=False, sport=5001):
    dst_mac, dst_ip = (YAYIN_MAC, YAYIN_IP) if yayin else (PC_MAC, PC_IP)
    udp = struct.pack(">HHHH", sport, dport, 8 + len(veri), 0) + veri
    ip = struct.pack(">BBHHHBBH4B4B", 0x45, 0, 20 + len(udp), 0, 0x4000, 64, 17, 0, *KART_IP, *dst_ip)
    ip = ip[:10] + struct.pack(">H", ip_saglama(ip)) + ip[12:]
    return dst_mac + KART_MAC + b"\x08\x00" + ip + udp


def tcp_paket(veri, kartdan, seq, ack):
    """Modbus TCP segmenti (PSH|ACK): kart 502, PC 50000. Saglama 0 (tshark denetlemez)."""
    sport, dport = (502, 50000) if kartdan else (50000, 502)
    src_ip, dst_ip = (KART_IP, PC_IP) if kartdan else (PC_IP, KART_IP)
    tcp = struct.pack(">HHIIBBHHH", sport, dport, seq, ack, 5 << 4, 0x18, 65535, 0, 0) + veri
    ip = struct.pack(">BBHHHBBH4B4B", 0x45, 0, 20 + len(tcp), 0, 0x4000, 64, 6, 0, *src_ip, *dst_ip)
    ip = ip[:10] + struct.pack(">H", ip_saglama(ip)) + ip[12:]
    mac = (PC_MAC + KART_MAC) if kartdan else (KART_MAC + PC_MAC)
    return mac + b"\x08\x00" + ip + tcp


def mbap(tid, pdu):
    return struct.pack(">HHHB", tid, 0, len(pdu) + 1, 1) + pdu


def posta_regs(cerceve_):
    """posta kutusu cercevesi -> [boy, buyuk uclu paketli kelimeler] (hangar_guvenli.paketle)."""
    b = cerceve_ + (b"\x00" if len(cerceve_) % 2 else b"")
    return [len(cerceve_)] + list(struct.unpack(f">{len(b) // 2}H", b))


def posta_paketleri():
    """F7: 27 FC16 istek (CTR 5), 28 FC16 cevabi, 29 FC04 2000 istegi, 30 dogrulanmis yanit
    (DIR 02, CTR 5), 31 ayni istegin tekrari, 32 exception 03, 33 VER 02 (bicimsiz)."""
    istek = bytes([1, 1]) + struct.pack(">I", 5) + bytes.fromhex("b19bac") + bytes(range(0xA0, 0xB0))
    yanit = bytes([1, 2]) + struct.pack(">I", 5) + bytes.fromhex("5e0012") + bytes(range(0xC0, 0xD0))
    bicimsiz = bytes([2]) + istek[1:]

    def fc16(tid, c):
        r = posta_regs(c)
        return mbap(tid, struct.pack(f">BHHB{len(r)}H", 0x10, 1000, len(r), 2 * len(r), *r))

    r = posta_regs(yanit) + [0] * (72 - len(posta_regs(yanit)))
    adu = [
        (False, fc16(20, istek)),
        (True, mbap(20, struct.pack(">BHH", 0x10, 1000, len(posta_regs(istek))))),
        (False, mbap(21, struct.pack(">BHH", 0x04, 2000, 72))),
        (True, mbap(21, struct.pack(">BB72H", 0x04, 144, *r))),
        (False, fc16(22, istek)),
        (True, mbap(22, bytes([0x90, 0x03]))),
        (False, fc16(23, bicimsiz)),
    ]
    sira = {False: 1000, True: 9000}
    paketler = []
    for kartdan, veri in adu:
        paketler.append(tcp_paket(veri, kartdan, sira[kartdan], sira[not kartdan]))
        sira[kartdan] += len(veri)
    return paketler


def pcap_yaz(yol, paketler):
    with open(yol, "wb") as f:
        f.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 1))
        for i, p in enumerate(paketler):
            f.write(struct.pack("<IIII", 1765000000 + i // 10, (i % 10) * 100000, len(p), len(p)))
            f.write(p)


def ornek_paketler():
    robotlar = [robot_kaydi(0x1A, 1, 42000, -4000, 1500, -1500, 0, 500, 87, 0, 0x1234, 7)]
    for k in range(1, 16):
        robotlar.append(robot_kaydi(0x10 + k, k % 6, 1000 * k, 2000 + 100 * k, 300 * k,
                                    10 * k, -10 * k, 0, 60 + k, 0, 0, 0))
    tlm16 = cerceve(0x02, 0x01, 0x00, 513, b"".join(robotlar))
    tlm12 = cerceve(0x02, 0x01, 0x00, 514, b"".join(robotlar[:12]))
    hb = cerceve(0x01, 0x13, 0x01, 0xBEEF, bytes([2, 87, 3, 0]) + struct.pack(">H", dugum(3, 4)))
    bozuk = DOKUMAN_ESTOP[:-1] + bytes([DOKUMAN_ESTOP[-1] ^ 0xFF])
    auth = cerceve(0x40, 0x00, 0xFA, 9, b"\x00\x01", bayrak=0x01, etiket=bytes(range(16)))
    kisa = cerceve(0x01, 0x14, 0x01, 1, bytes(4))[:-3]
    k_istasyonu, rampa0, raf = dugum(15, 5), dugum(24, 0), dugum(3, 4)
    # TASK_ASSIGN: is, epoch, tur, oncelik, urun, kaynak, hedef, kaynak z, hedef z, siparis, caps, km
    gorev = cerceve(0x20, 0x01, 0x12, 300, struct.pack(">HHBBHHHhhHHH", 233, 1, 3, 2, 17, k_istasyonu,
                                                       rampa0, 0, 0, 4, 0x0009, 30))
    ack = cerceve(0x21, 0x12, 0x01, 40, struct.pack(">HHBB", 233, 1, 0, 5))
    bitti = cerceve(0x22, 0x12, 0x01, 43, struct.pack(">HHBH", 233, 1, 0, 17))
    ilerleme = cerceve(0x23, 0x12, 0x01, 42, struct.pack(">HHBBHB", 233, 1, 2, 1, rampa0, 64))
    tasima = cerceve(0x30, 0x12, 0x01, 41, struct.pack(">HBHh", 17, 2, rampa0, 1500))
    envanter = cerceve(0x60, 0x19, 0x01, 7, struct.pack(">HBH", 21, 1, raf))
    siparis = cerceve(0x11, 0x01, 0x00, 301, struct.pack(">HBBBBHHB", 4, 4, 5, 0, 1, 17, 235, 2))
    kisa_ack = cerceve(0x21, 0x15, 0x01, 44, bytes([0, 9, 0]))
    askiya = cerceve(0x22, 0x18, 0x01, 45, struct.pack(">HHBH", 240, 3, 7, 0))
    # F5
    mod = cerceve(0x40, 0x01, 0xFB, 50, bytes([1, 1]))                     # depo B YANGIN
    caps = cerceve(0x41, 0x01, 0x13, 51, struct.pack(">H", 0x0003))        # MOVE|SCAN
    nack = cerceve(0x80, 0x01, 0x00, 52, struct.pack(">BBBBH", 0x41, 0, 0x13, 1, 0x0018))
    canli = [
        log_kaydi(100, 0x01, 2, 0x0001, struct.pack("<BBBBI", 4, 5, 1, 0, 0x0DA832C5), ts=1000),
        log_kaydi(101, 0x02, 1, 0x0004, bytes([1, 0, 1]), ts=2000),
        log_kaydi(102, 0x1A, 2, 0x0023, struct.pack("<iiiBBH", 42000, -4000, 1500, 1, 87, 233), ts=3000),
        log_kaydi(103, 0x06, 2, 0x0012, struct.pack("<HHBBB", 233, 1, 0x12, 3, 2), ts=4000),
    ]
    log_canli = cerceve(0x90, 0x01, 0x00, 7, bytes([0, len(canli)]) + b"".join(canli))
    dokum = [log_kaydi(450, 0x01, 0, 0x000A, struct.pack("<BxxxIIII", 5, 0x0800E14E, 0x08001201, 0, 138)),
             log_kaydi(451, 0x02, 1, 0x0009, struct.pack("<BxH", 0x13, 0x0018), bozuk=True)]
    log_dokum = cerceve(0x90, 0x01, 0x00, 8, bytes([0x03, 2]) + b"".join(dokum))
    log_eksik = cerceve(0x90, 0x01, 0x00, 9, bytes([0, 2]) + canli[0])
    # F6: robot 0x1A MOTOR arizasi, is 233/1, urun 17, rampa 0; devir loglari
    ariza = cerceve(0x51, 0x1A, 0x01, 60, struct.pack(">BBHHHH", 1, 64, 233, 1, 17, rampa0))
    devir = [
        log_kaydi(200, 0x06, 1, 0x0020, struct.pack("<BBBxHH", 0x1A, 1, 3, 350, 233), ts=5000),
        log_kaydi(201, 0x06, 1, 0x0021, struct.pack("<HHBBHBB", 233, 2, 0x1A, 0x11, 150, 6, 1), ts=6000),
        log_kaydi(202, 0x1A, 2, 0x0024, struct.pack("<BBHHHB", 0, 0, 233, 1, 17, 1), ts=7000),
        log_kaydi(203, 0x06, 1, 0x0014, struct.pack("<HHBB", 233, 3, 0x11, 9), ts=8000),
        log_kaydi(204, 0x1F, 2, 0x0025, struct.pack("<BBBxHH", 3, 0x12, 1, 461, dugum(19, 5)), ts=9000),
    ]
    # F6: servis robotu 0x1F, robot 0x12'nin MOTOR arizasini onardi (BITTI)
    servis = cerceve(0x52, 0x1F, 0x12, 61, struct.pack(">BBBxH", 3, 0x12, 1, dugum(19, 5)))
    log_devir = cerceve(0x90, 0x01, 0x00, 10, bytes([0, len(devir)]) + b"".join(devir))
    # F7: reddedilen posta kutusu istegi (CTR 68) log kaydi
    log_sec = cerceve(0x90, 0x01, 0x00, 11, bytes([0, 1]) +
                      log_kaydi(300, 0x03, 1, 0x0041, struct.pack("<I", 68), ts=10000))
    return [
        paket(tlm16, 5001),                         # 1 telemetri, 16 robot
        paket(hb, 5002, yayin=True),                # 2 heartbeat robot 0x13
        paket(DOKUMAN_ESTOP, 5002, yayin=True),     # 3 dokumandaki E-STOP
        paket(bozuk, 5002, yayin=True),             # 4 CRC hatali
        paket(auth, 5002, yayin=True),              # 5 AUTH bayrakli + etiket
        paket(kisa, 5002, yayin=True),              # 6 LEN tutarsiz
        paket(b"merhaba dunya!", 5003),             # 7 HANGAR degil
        paket(tlm12, 5001),                         # 8 telemetri, 12 robot
        paket(gorev, 5002, yayin=True),             # 9 TASK_ASSIGN is 233 TRANSFER K -> rampa 0
        paket(ack, 5002, yayin=True),               # 10 TASK_ACK red (MESGUL)
        paket(bitti, 5002, yayin=True),             # 11 TASK_DONE TAMAM
        paket(ilerleme, 5002, yayin=True),          # 12 PROGRESS adim 2 GIT rampa 0
        paket(tasima, 5002, yayin=True),            # 13 MOVE_PKG BIRAK z 1500
        paket(envanter, 5002, yayin=True),          # 14 INVENTORY bozuk bildirimi (3, 4)
        paket(siparis, 5002, yayin=True),           # 15 ORDER_STATUS teslim edildi
        paket(kisa_ack, 5002, yayin=True),          # 16 TASK_ACK yuku kisa
        paket(askiya, 5002, yayin=True),            # 17 TASK_DONE ASKIYA (preemption)
        paket(mod, 5002, yayin=True),               # 18 MODE_SET depo B YANGIN
        paket(caps, 5002, yayin=True),              # 19 CAPS_OVERRIDE robot 0x13 MOVE|SCAN
        paket(nack, 5002, yayin=True),              # 20 ACK: CAPS_OVERRIDE NACK
        paket(log_canli, 5003),                     # 21 LOG_RECORD canli, 4 kayit
        paket(log_dokum, 5003),                     # 22 LOG_RECORD REPLAY|SON, 1 kayit CRC bozuk
        paket(log_eksik, 5003),                     # 23 LOG_RECORD N 2, 1 kayit
        paket(ariza, 5002, yayin=True),             # 24 FAULT_REPORT robot 0x1A MOTOR (F6)
        paket(log_devir, 5003),                     # 25 LOG_RECORD: ROBOT_FAULT, FAILOVER, ... (F6)
        paket(servis, 5002, yayin=True),            # 26 SERVIS BITTI 0x1F -> 0x12 MOTOR (F6)
        *posta_paketleri(),                         # 27-33 Modbus TCP posta kutusu (F7)
        paket(log_sec, 5003),                       # 34 LOG_RECORD SEC_REPLAY CTR 68 (F7)
    ]


class Tshark:
    """Depodaki hangar.lua'yi yukler. Wireshark'in eklenti klasorune daha once
    kopyalanmis (eski) bir hangar.lua varsa ayni protokol iki kez kaydedilemez
    ve depodaki surum yuklenmez; bu yuzden eklenti klasoru bos bir klasore
    yonlendirilir (WIRESHARK_PLUGIN_DIR)."""

    def __init__(self, yol, pcap, eklenti_dizini):
        self.yol, self.pcap = yol, pcap
        self.hatalar = []
        self.ortam = dict(os.environ, WIRESHARK_PLUGIN_DIR=eklenti_dizini)

    def calistir(self, *arg):
        k = [self.yol, "-n", "-X", f"lua_script:{LUA}", "-r", self.pcap, *arg]
        p = subprocess.run(k, capture_output=True, text=True, encoding="utf-8", errors="replace",
                           env=self.ortam)
        if p.returncode != 0 or "Lua" in p.stderr or "lua" in p.stderr:
            self.hatalar.append(p.stderr.strip() or f"cikis {p.returncode}")
        return p.stdout

    def alanlar(self, filtre, *alanlar):
        arg = ["-T", "fields", "-E", "separator=/t", "-E", "occurrence=a", "-E", "aggregator=,"]
        if filtre:
            arg += ["-Y", filtre]
        for a in alanlar:
            arg += ["-e", a]
        return [satir.split("\t") for satir in self.calistir(*arg).splitlines()]

    def kareler(self, filtre):
        return [int(s[0]) for s in self.alanlar(filtre, "frame.number")]


def main():
    ap = argparse.ArgumentParser(description="hangar.lua dissector testi (tshark)")
    ap.add_argument("--tshark", help="tshark yolu (varsayilan PATH ya da Wireshark klasoru)")
    arg = ap.parse_args()

    yol = arg.tshark or shutil.which("tshark")
    if yol is None and os.name == "nt":
        aday = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Wireshark", "tshark.exe")
        yol = aday if os.path.exists(aday) else None
    if yol is None:
        print("tshark bulunamadi (Wireshark kurulu mu?)")
        return 2

    gecen, kalan = 0, []

    def denetle(ad, kosul, ayrinti=""):
        nonlocal gecen
        if kosul:
            gecen += 1
            print(f"  [OK]   {ad}")
        else:
            kalan.append(ad)
            print(f"  [HATA] {ad} {ayrinti}")

    with tempfile.TemporaryDirectory() as dizin:
        pcap = os.path.join(dizin, "hangar_ornek.pcap")
        pcap_yaz(pcap, ornek_paketler())
        bos = os.path.join(dizin, "eklenti")
        os.mkdir(bos)
        t = Tshark(yol, pcap, bos)
        surum = subprocess.run([yol, "-v"], capture_output=True, text=True).stdout.splitlines()[0]
        print(f"{surum}\nhangar.lua -> {os.path.basename(pcap)} ({len(ornek_paketler())} paket)")

        satirlar = t.alanlar("frame.number <= 8", "frame.number", "hangar.type", "hangar.src", "hangar.dst",
                             "hangar.seq", "hangar.len")
        beklenen = [
            ["1", "0x02", "0x01", "0x00", "513", "416"],
            ["2", "0x01", "0x13", "0x01", "48879", "6"],
            ["3", "0x7f", "0x01", "0xff", "42", "1"],
            ["4", "0x7f", "0x01", "0xff", "42", "1"],
            ["5", "0x40", "0x00", "0xfa", "9", "2"],
            ["6", "0x01", "0x14", "0x01", "1", "4"],
            ["7", "", "", "", "", ""],
            ["8", "0x02", "0x01", "0x00", "514", "312"],
        ]
        denetle("baslik alanlari (TYPE, SRC, DST, SEQ, LEN) 8 pakette dogru",
                [[x.lower() for x in s] for s in satirlar] == beklenen, f"\n{satirlar}")

        denetle("hangar.type == 0x7f -> dokumandaki E-STOP ve bozugu",
                t.kareler("hangar.type == 0x7f") == [3, 4])
        denetle("hangar.src == 0x13 -> heartbeat", t.kareler("hangar.src == 0x13") == [2])
        denetle("hangar.flags.auth == 1 -> AUTH cercevesi", t.kareler("hangar.flags.auth == 1") == [5])
        denetle("hangar.crc.bad -> yalnizca bozuk CRC", t.kareler("hangar.crc.bad") == [4])
        denetle("hangar.len.bad -> kisa cerceve", t.kareler("hangar.len.bad") == [6])
        denetle("HANGAR olmayan UDP 5003 paketi cozulmez",
                t.kareler("hangar") == [1, 2, 3, 4, 5, 6, *range(8, 27), 34])
        denetle("dokumandaki E-STOP CRC'si 0xEE34 ve gecerli",
                t.alanlar("frame.number == 3", "hangar.crc")[0][0].lower() == "0xee34"
                and 3 not in t.kareler("hangar.crc.bad"))

        r = t.alanlar("frame.number == 1", "hangar.robot.id", "hangar.robot.durum", "hangar.robot.x",
                      "hangar.robot.y", "hangar.robot.z", "hangar.robot.vx", "hangar.robot.vz",
                      "hangar.robot.batarya", "hangar.robot.is", "hangar.robot.epoch")[0]
        ilk = [v.split(",")[0] for v in r]
        denetle("TELEMETRY: 16 robot alt agaci", len(r[0].split(",")) == 16, f"({r[0]})")
        denetle("altin robot kaydi: 0x1A MOVING x 42000 y -4000 z 1500 vx -1500 vz 500 %87 is 4660 epoch 7",
                [ilk[0].lower(), *ilk[1:]] == ["0x1a", "1", "42000", "-4000", "1500", "-1500", "500",
                                               "87", "4660", "7"], f"({ilk})")
        denetle("TELEMETRY 12 robot (LEN 312)",
                len(t.alanlar("frame.number == 8", "hangar.robot.id")[0][0].split(",")) == 12)
        denetle("robot alanlariyla filtre: hangar.robot.id == 0x1a && hangar.robot.y < 0",
                t.kareler("hangar.robot.id == 0x1a && hangar.robot.y < 0") == [1, 8])

        hb = t.alanlar("frame.number == 2", "hangar.hb.durum", "hangar.hb.batarya", "hangar.hb.ariza",
                       "hangar.hb.dugum")[0]
        denetle("HEARTBEAT yuku: WORKING, %87, ariza 3, dugum (3, 4) (F6)",
                hb == ["2", "87", "3", str(dugum(3, 4))], f"({hb})")
        tag = t.alanlar("frame.number == 5", "hangar.tag")[0][0].replace(":", "")
        denetle("AUTH etiketi (16 bayt) ayrildi", tag == bytes(range(16)).hex(), f"({tag})")

        bilgi = {int(s[0]): s[1] for s in t.alanlar("", "frame.number", "_ws.col.info")}
        denetle("Info sutunu: E-STOP global", "ESTOP" in bilgi[3] and "global" in bilgi[3], f"({bilgi[3]})")
        denetle("Info sutunu: TELEMETRY 16 robot", "16 robot" in bilgi[1], f"({bilgi[1]})")
        denetle("Info sutunu: CRC hatali isaretli", "CRC hatali" in bilgi[4], f"({bilgi[4]})")
        protokol = {int(s[0]): s[1] for s in t.alanlar("", "frame.number", "_ws.col.protocol")}
        denetle("Protocol sutunu HANGAR", protokol[1] == "HANGAR" and protokol[7] != "HANGAR",
                f"({protokol})")

        # ---- F4 is ve siparis mesajlari
        g = t.alanlar("frame.number == 9", "hangar.is.id", "hangar.is.epoch", "hangar.is.tur",
                      "hangar.is.oncelik", "hangar.is.urun", "hangar.is.kaynak", "hangar.is.hedef",
                      "hangar.is.siparis", "hangar.is.req_caps", "hangar.is.km")[0]
        denetle("TASK_ASSIGN alanlari: is 233 epoch 1 TRANSFER NORMAL urun 17 K -> rampa 0 siparis 4",
                [x.lower() for x in g] == ["233", "1", "3", "2", "17", str(dugum(15, 5)), str(dugum(24, 0)),
                                           "4", "0x0009", "30"], f"({g})")
        denetle("hangar.is.id == 233 -> atama, ack, bitis, ilerleme, ariza raporu",
                t.kareler("hangar.is.id == 233") == [9, 10, 11, 12, 24])
        a = t.alanlar("frame.number == 10", "hangar.is.kabul", "hangar.is.sonuc")[0]
        denetle("TASK_ACK: red, neden MESGUL (5)", a == ["0", "5"], f"({a})")
        denetle("hangar.is.sonuc != 0 -> red ve askiya", t.kareler("hangar.is.sonuc != 0") == [10, 17])
        denetle("hangar.is.sonuc == 7 -> askiya alinan is", t.kareler("hangar.is.sonuc == 7") == [17])
        pr = t.alanlar("frame.number == 12", "hangar.prog.adim", "hangar.prog.islem", "hangar.prog.dugum",
                       "hangar.prog.batarya")[0]
        denetle("PROGRESS: adim 2 GIT rampa 0 %64", pr == ["2", "1", str(dugum(24, 0)), "64"], f"({pr})")
        mv = t.alanlar("frame.number == 13", "hangar.move.urun", "hangar.move.eylem", "hangar.move.z")[0]
        denetle("MOVE_PKG: urun 17 BIRAK z 1500", mv == ["17", "2", "1500"], f"({mv})")
        denetle("hangar.env.olay == 1 -> bozuk urun bildirimi", t.kareler("hangar.env.olay == 1") == [14])
        sp = t.alanlar("frame.number == 15", "hangar.sip.id", "hangar.sip.durum", "hangar.sip.adim",
                       "hangar.sip.kargo", "hangar.sip.urun", "hangar.sip.is", "hangar.sip.sku")[0]
        denetle("ORDER_STATUS: siparis 4 TESLIM_EDILDI BITTI ARDA urun 17 is 235 Kimyasal",
                sp == ["4", "4", "5", "1", "17", "235", "2"], f"({sp})")
        denetle("hangar.sip.durum == 4 -> teslim", t.kareler("hangar.sip.durum == 4") == [15])
        denetle("kisa yuk uzman bilgisi (hangar.payload.short)",
                t.kareler("hangar.payload.short") == [16])
        for kare, beklenen_metin in ((9, "is 233 TRANSFER (15, 5) -> (24, 0)"),
                                     (10, "is 233 RED (MESGUL)"), (11, "is 233 TAMAM"),
                                     (12, "adim 2 GIT (24, 0)"), (13, "urun 17 BIRAK (24, 0) z=1500"),
                                     (14, "urun 21 BOZUK_BILDIRIM (3, 4)"),
                                     (15, "siparis 4 TESLIM_EDILDI BITTI"), (17, "is 240 ASKIYA")):
            denetle(f"Info sutunu {kare}: {beklenen_metin}", beklenen_metin in bilgi[kare], f"({bilgi[kare]})")

        # ---- F5
        m = t.alanlar("frame.number == 18", "hangar.mod.depo", "hangar.mod.yeni")[0]
        denetle("MODE_SET: depo B (1) YANGIN (1)", m == ["1", "1"], f"({m})")
        denetle("hangar.mod.yeni == 1 -> YANGIN'a gecis", t.kareler("hangar.mod.yeni == 1") == [5, 18])
        c = t.alanlar("frame.number == 19", "hangar.caps.maske")[0]
        denetle("CAPS_OVERRIDE maskesi 0x0003", c[0].lower() == "0x0003", f"({c})")
        n = t.alanlar("frame.number == 20", "hangar.ack.tip", "hangar.ack.kabul", "hangar.ack.robot",
                      "hangar.ack.neden", "hangar.ack.maske")[0]
        denetle("ACK: CAPS_OVERRIDE NACK robot 0x13 neden 1 maske 0x0018",
                [x.lower() for x in n] == ["0x41", "0", "0x13", "1", "0x0018"], f"({n})")
        denetle("hangar.ack.kabul == 0 -> NACK", t.kareler("hangar.ack.kabul == 0") == [20])
        lg = t.alanlar("frame.number == 21", "hangar.log.n", "hangar.log.seq", "hangar.log.src",
                       "hangar.log.level", "hangar.log.event", "hangar.log.ts_us")[0]
        denetle("LOG_RECORD: 4 kayit, seq/src/level/event/ts little-endian",
                [x.lower() for x in lg] == ["4", "100,101,102,103", "0x01,0x02,0x1a,0x06", "2,1,2,2",
                                            "0x0001,0x0004,0x0023,0x0012", "1000,2000,3000,4000"], f"({lg})")
        denetle("hangar.log.event == 0x0012 -> JOB_ASSIGN kaydi olan cerceve",
                t.kareler("hangar.log.event == 0x0012") == [21])
        denetle("hangar.log.src == 0x1a -> robotun POS ve ROBOT_ARIZA kaydi",
                t.kareler("hangar.log.src == 0x1a") == [21, 25])
        denetle("hangar.log.replay == 1 -> kara kutu dokumu", t.kareler("hangar.log.replay == 1") == [22])
        denetle("hangar.log.son == 1 -> dokumun son cercevesi", t.kareler("hangar.log.son == 1") == [22])
        denetle("hangar.log.crc.bad -> yalnizca bozuk kayitli cerceve", t.kareler("hangar.log.crc.bad") == [22])
        denetle("cerceve CRC'si saglam (kayit CRC'si ayri denetlenir)", 22 not in t.kareler("hangar.crc.bad"))
        denetle("hangar.log.n.bad -> N yuk boyuyla uyusmuyor", t.kareler("hangar.log.n.bad") == [23])
        for kare, beklenen_metin in ((18, "depo B YANGIN"), (19, "maske 0x0003 MOVE|SCAN"),
                                     (20, "CAPS_OVERRIDE NACK robot 13 maske 0x0018 CARRY|HEAVY"),
                                     (21, "4 kayit seq 100..103"), (22, "2 kayit seq 450..451 REPLAY SON"),
                                     (22, "[1 kayit CRC hatali]")):
            gercek = bilgi[kare]
            denetle(f"Info sutunu {kare}: {beklenen_metin}", beklenen_metin in gercek, f"({gercek})")
        # Kayit alt agaci etiketleri (katalog aciklamalari)
        ag = t.calistir("-Y", "frame.number == 21 || frame.number == 22", "-V")
        for parca in ("#100 SISTEM INFO  BOOT reset FAULT, fault ASSERT, ardisik 1, hash 0DA832C5",
                      "#101 SAFETY WARN  MODE_CHANGE depo B: NORMAL -> YANGIN",
                      "#102 ROBOT_1A INFO  POS (42000, -4000, 1500) mm MOVING %87 is 233",
                      "#103 DISPATCHER INFO  JOB_ASSIGN is 233/1 -> robot 12 TRANSFER NORMAL",
                      "#450 SISTEM ERROR FAULT_RECORD ASSERT PC 0800E14E LR 08001201 CFSR 00000000 satir 138",
                      "#451 SAFETY WARN  CAPS_NACK robot 13 maske 0x0018 CARRY|HEAVY"):
            denetle(f"kayit etiketi: {parca}", parca in ag, "")

        # ---- F6
        ar = t.alanlar("frame.number == 24", "hangar.ariza.kod", "hangar.ariza.batarya", "hangar.is.id",
                       "hangar.is.epoch", "hangar.is.urun", "hangar.ariza.dugum")[0]
        denetle("FAULT_REPORT: MOTOR %64 is 233/1 urun 17 rampa 0",
                ar == ["1", "64", "233", "1", "17", str(dugum(24, 0))], f"({ar})")
        denetle("hangar.ariza.kod == 1 -> MOTOR raporu", t.kareler("hangar.ariza.kod == 1") == [24])
        denetle("Info sutunu 24: MOTOR is 233 urun 17 (24, 0)",
                "MOTOR is 233 urun 17 (24, 0)" in bilgi[24], f"({bilgi[24]})")
        denetle("hangar.log.event == 0x0021 -> FAILOVER kaydi olan cerceve",
                t.kareler("hangar.log.event == 0x0021") == [25])
        ag6 = t.calistir("-Y", "frame.number == 25", "-V")
        for parca in ("#200 DISPATCHER WARN  ROBOT_FAULT robot 1A HEARTBEAT COMM hb 350 ms is 233",
                      "#201 DISPATCHER WARN  FAILOVER is 233/2 robot 1A -> 11 150 ms RESCUE devir 1",
                      "#202 ROBOT_1A INFO  ROBOT_ARIZA ONARILDI (KENDI) IDLE is 233/1 urun 17",
                      "#203 DISPATCHER WARN  JOB_FAIL is 233/3 robot 11 DEVIR",
                      "#204 ROBOT_1F INFO  SERVIS BITTI robot 12 MOTOR 46.1 s (19, 5)"):
            denetle(f"kayit etiketi: {parca}", parca in ag6, "")
        sv = t.alanlar("frame.number == 26", "hangar.servis.islem", "hangar.servis.robot",
                       "hangar.servis.kod", "hangar.servis.dugum")[0]
        denetle("SERVIS: BITTI robot 0x12 MOTOR (19, 5)",
                [sv[0], sv[1].lower(), sv[2], sv[3]] == ["3", "0x12", "1", str(dugum(19, 5))], f"({sv})")
        denetle("hangar.servis.islem == 3 -> onarim bitti", t.kareler("hangar.servis.islem == 3") == [26])
        denetle("Info sutunu 26: BITTI robot 12 MOTOR (19, 5)",
                "SERVIS" in bilgi[26] and "BITTI robot 12 MOTOR (19, 5)" in bilgi[26], f"({bilgi[26]})")
        denetle("Info sutunu 2: HEARTBEAT COMM (3, 4)", "COMM (3, 4)" in bilgi[2], f"({bilgi[2]})")

        # F7: guvenli posta kutusu (Modbus TCP, port 502)
        denetle("hangar_posta: istek 27 ve tekrari 31, yanit 30",
                (t.kareler("hangar_posta.yon == 1"), t.kareler("hangar_posta.yon == 2")) == ([27, 31], [30]),
                f"({t.kareler('hangar_posta.yon == 1')}, {t.kareler('hangar_posta.yon == 2')})")
        p = t.alanlar("frame.number == 27", "hangar_posta.boy", "hangar_posta.ver", "hangar_posta.ctr",
                      "hangar_posta.sifreli", "hangar_posta.etiket")[0]
        denetle("posta istegi: boy 25, VER 1, CTR 5, sifreli b19bac, 16 bayt etiket",
                [p[0], p[1].lower(), p[2], p[3].replace(":", ""), len(p[4].replace(":", ""))] ==
                ["25", "0x01", "5", "b19bac", 32], f"({p})")
        y = t.alanlar("frame.number == 30", "hangar_posta.ctr", "hangar_posta.sifreli")[0]
        denetle("posta yaniti (FC04 2000): CTR 5, sifreli 5e0012", [y[0], y[1].replace(":", "")] == ["5", "5e0012"],
                f"({y})")
        denetle("hangar_posta.tekrar -> yalnizca 31, ilk gorulen 27",
                t.kareler("hangar_posta.tekrar") == [31] and
                t.alanlar("frame.number == 31", "hangar_posta.ilk")[0][0] == "27")
        # -T fields'te _ws.col.info postdissector'dan once dolar; paket listesi satirina bakilir
        ozet = t.calistir("-Y", "frame.number == 31").strip()
        denetle("Info sutunu 31: [posta istek CTR 5] [TEKRAR]",
                ozet.endswith("[posta istek CTR 5] [TEKRAR]"), f"({ozet})")
        denetle("reddedilen istek: modbus.exception_code == 3 -> 32",
                t.kareler("modbus.exception_code == 3") == [32])
        denetle("VER 02 -> bicimsiz posta cercevesi (alanlara ayrilmaz)",
                t.kareler("hangar_posta && !hangar_posta.ver") == [33])
        ag7 = t.calistir("-Y", "frame.number == 34", "-V")
        denetle("kayit etiketi: SEC_REPLAY posta kutusu, istek CTR 68",
                "#300 MODBUS WARN  SEC_REPLAY posta kutusu, istek CTR 68" in ag7)
        denetle("hangar.log.event == 0x0041 -> 34", t.kareler("hangar.log.event == 0x0041") == [34])

        denetle("tshark/Lua hata vermedi", not t.hatalar, f"({t.hatalar[:2]})")

    print()
    if kalan:
        print(f"SONUC: {gecen} denetim gecti, {len(kalan)} basarisiz:")
        for ad in kalan:
            print(f"  - {ad}")
        return 1
    print(f"SONUC: {gecen} denetimin hepsi gecti.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
