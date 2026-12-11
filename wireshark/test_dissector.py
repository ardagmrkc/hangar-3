#!/usr/bin/env python3
"""wireshark/hangar.lua testi: bilinen cercevelerden pcap uretir, tshark'a
dissector'u yukletip alanlari ve filtreleri denetler.

Cerceveler firmware'in kodlayicisiyla ayni kurallarla uretilir; ikisi
dogrudan dokumandan / host testlerinden alinmis altin ornektir:
  - dokumandaki E-STOP: A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34
  - test_telemetri.c'deki robot kaydi (0x1A, x 42000, y -4000, vx -1500 ...)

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
    hb = cerceve(0x01, 0x13, 0x01, 0xBEEF, bytes([2, 87, 3, 0]))
    bozuk = DOKUMAN_ESTOP[:-1] + bytes([DOKUMAN_ESTOP[-1] ^ 0xFF])
    auth = cerceve(0x40, 0x00, 0xFA, 9, b"\x01", bayrak=0x01, etiket=bytes(range(16)))
    kisa = cerceve(0x01, 0x14, 0x01, 1, bytes(4))[:-3]
    return [
        paket(tlm16, 5001),                         # 1 telemetri, 16 robot
        paket(hb, 5002, yayin=True),                # 2 heartbeat robot 0x13
        paket(DOKUMAN_ESTOP, 5002, yayin=True),     # 3 dokumandaki E-STOP
        paket(bozuk, 5002, yayin=True),             # 4 CRC hatali
        paket(auth, 5002, yayin=True),              # 5 AUTH bayrakli + etiket
        paket(kisa, 5002, yayin=True),              # 6 LEN tutarsiz
        paket(b"merhaba dunya!", 5003),             # 7 HANGAR degil
        paket(tlm12, 5001),                         # 8 telemetri, 12 robot
    ]


class Tshark:
    def __init__(self, yol, pcap):
        self.yol, self.pcap = yol, pcap
        self.hatalar = []

    def calistir(self, *arg):
        k = [self.yol, "-n", "-X", f"lua_script:{LUA}", "-r", self.pcap, *arg]
        p = subprocess.run(k, capture_output=True, text=True, encoding="utf-8", errors="replace")
        if p.returncode != 0 or "Lua" in p.stderr or "lua" in p.stderr:
            self.hatalar.append(p.stderr.strip() or f"cikis {p.returncode}")
        return p.stdout

    def alanlar(self, filtre, *alanlar):
        arg = ["-T", "fields", "-E", "separator=|", "-E", "occurrence=a", "-E", "aggregator=,"]
        if filtre:
            arg += ["-Y", filtre]
        for a in alanlar:
            arg += ["-e", a]
        return [satir.split("|") for satir in self.calistir(*arg).splitlines()]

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
        t = Tshark(yol, pcap)
        surum = subprocess.run([yol, "-v"], capture_output=True, text=True).stdout.splitlines()[0]
        print(f"{surum}\nhangar.lua -> {os.path.basename(pcap)} (8 paket)")

        satirlar = t.alanlar("", "frame.number", "hangar.type", "hangar.src", "hangar.dst",
                             "hangar.seq", "hangar.len")
        beklenen = [
            ["1", "0x02", "0x01", "0x00", "513", "416"],
            ["2", "0x01", "0x13", "0x01", "48879", "4"],
            ["3", "0x7f", "0x01", "0xff", "42", "1"],
            ["4", "0x7f", "0x01", "0xff", "42", "1"],
            ["5", "0x40", "0x00", "0xfa", "9", "1"],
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
                t.kareler("hangar") == [1, 2, 3, 4, 5, 6, 8])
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

        hb = t.alanlar("frame.number == 2", "hangar.hb.durum", "hangar.hb.batarya", "hangar.hb.ariza")[0]
        denetle("HEARTBEAT yuku: WORKING, %87, ariza 3", hb == ["2", "87", "3"], f"({hb})")
        tag = t.alanlar("frame.number == 5", "hangar.tag")[0][0].replace(":", "")
        denetle("AUTH etiketi (16 bayt) ayrildi", tag == bytes(range(16)).hex(), f"({tag})")

        bilgi = {int(s[0]): s[1] for s in t.alanlar("", "frame.number", "_ws.col.info")}
        denetle("Info sutunu: E-STOP global", "ESTOP" in bilgi[3] and "global" in bilgi[3], f"({bilgi[3]})")
        denetle("Info sutunu: TELEMETRY 16 robot", "16 robot" in bilgi[1], f"({bilgi[1]})")
        denetle("Info sutunu: CRC hatali isaretli", "CRC hatali" in bilgi[4], f"({bilgi[4]})")
        protokol = {int(s[0]): s[1] for s in t.alanlar("", "frame.number", "_ws.col.protocol")}
        denetle("Protocol sutunu HANGAR", protokol[1] == "HANGAR" and protokol[7] != "HANGAR",
                f"({protokol})")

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
