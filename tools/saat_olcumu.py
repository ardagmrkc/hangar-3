#!/usr/bin/env python3
"""Kartin zaman tabanini olcer: robot heartbeat SEQ'leri PC saatine ve NTP'ye karsi.

Her robot gorevi HEARTBEAT'i kart saatine gore BUS_HB_PERIYOT_MS = 100 ms'de
bir (sabit, FreeRTOS tick'i) UDP 5002 yayinina aynalar ve her cercevede kendi
SEQ'ini bir artirir. Betik tshark ile bu akisi dinler (port GUI'de acik olsa da
calisir: yakalama soket acmaz), SEQ artisini yakalama zaman damgasiyla
(Npcap, QPC tabanli) karsilastirir ve PC saatini olcumun basinda ve sonunda
bir NTP sunucusuna karsi denetler. TELEMETRY (5001) de secilebilir, ama onun
periyodu Modbus ile degistirilebildigi icin (TELEM_PERIOD_MS) varsayilan
heartbeat'tir.

Sonuc: kart saatinin gercek zamana gore sapmasi (%). Bu kartta:
  eski firmware, ST-LINK MCO 8 MHz (fabrika ayari, RC) kabul -> +0,84 %
  yeni firmware, 8 MHz reddedildi, HSI yedegi (kartin RC'si) -> +0,226 % (g_saat_kaynagi = 1)
  ST-LINK MCO HSE/5 = 5 MHz (kristal)                        -> -0,001 % (g_saat_kaynagi = 0)
(README, "ST-LINK saat cikisi").

Kullanim: python tools/saat_olcumu.py [--arayuz "Ethernet 2"] [--sure 150]
          [--akis hb|tlm] [--periyot-ms 100] [--ntp pool.ntp.org] [--tshark YOL]
Gerekenler: Wireshark (tshark), internet (NTP icin; --ntp "" ile atlanir).
Yalnizca Python standart kutuphanesi.
"""
import argparse
import collections
import os
import shutil
import socket
import struct
import subprocess
import sys
import time

TIP_HEARTBEAT = 0x01
TIP_TELEMETRY = 0x02
AZAMI_KAYIP = 50        # bundan buyuk SEQ sicramasi = yeniden baslama (filo yeniden uretildi vb.)


def ntp_ornegi(ip, deneme=6):
    """(rtt, yerel perf_counter orta noktasi, NTP zamani) - en kisa RTT'li cevap."""
    en_iyi = None
    for _ in range(deneme):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(2)
        try:
            a = time.perf_counter()
            s.sendto(b"\x1b" + 47 * b"\0", (ip, 123))
            d, _ = s.recvfrom(48)
            b = time.perf_counter()
        except OSError:
            continue
        finally:
            s.close()
        t2 = struct.unpack("!II", d[32:40])
        t3 = struct.unpack("!II", d[40:48])
        t2 = t2[0] + t2[1] / 2**32
        t3 = t3[0] + t3[1] / 2**32
        rtt = (b - a) - (t3 - t2)
        if en_iyi is None or rtt < en_iyi[0]:
            en_iyi = (rtt, (a + b) / 2, (t2 + t3) / 2)
        time.sleep(0.3)
    return en_iyi


def tshark_bul(yol):
    yol = yol or shutil.which("tshark")
    if not yol:
        aday = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Wireshark", "tshark.exe")
        yol = aday if os.path.exists(aday) else None
    return yol


def akis_topla(ornekler, periyot_s):
    """Bir kaynagin (zaman, SEQ) dizisinden (kart s, yakalama s, cerceve, kayip, kopma).

    Yalnizca 1..AZAMI_KAYIP arasi SEQ artislari sayilir; buyuk sicramada (kaynak
    yeniden basladi) o aralik atlanir, olcum kalan parcalarla surer."""
    kart = 0.0
    sure = 0.0
    kayip = 0
    kopma = 0
    for (t0, s0), (t1, s1) in zip(ornekler, ornekler[1:]):
        d = (s1 - s0) & 0xFFFF
        if 1 <= d <= AZAMI_KAYIP:
            kart += d * periyot_s
            sure += t1 - t0
            kayip += d - 1
        else:
            kopma += 1
    return kart, sure, len(ornekler), kayip, kopma


def main():
    ap = argparse.ArgumentParser(description="Kart saatini heartbeat / telemetri SEQ'i ile PC ve NTP'ye karsi olcer")
    ap.add_argument("--arayuz", default="Ethernet 2", help="kartin bagli oldugu ag arayuzu (tshark -D)")
    ap.add_argument("--sure", type=int, default=150, help="olcum suresi, s (varsayilan 150)")
    ap.add_argument("--akis", choices=("hb", "tlm"), default="hb",
                    help="hb: robot heartbeat'leri, UDP 5002, 100 ms sabit (varsayilan); "
                         "tlm: TELEMETRY, UDP 5001, --periyot-ms")
    ap.add_argument("--periyot-ms", type=int, default=100,
                    help="akisin karttaki periyodu (hb: BUS_HB_PERIYOT_MS = 100; tlm: TELEM_PERIOD_MS)")
    ap.add_argument("--ntp", default="pool.ntp.org", help='NTP sunucusu ("" = NTP denetimi yok)')
    ap.add_argument("--tshark", help="tshark yolu")
    arg = ap.parse_args()

    tshark = tshark_bul(arg.tshark)
    if not tshark:
        print("tshark bulunamadi (Wireshark kurulu mu?)")
        return 2
    tip, port = (TIP_HEARTBEAT, 5002) if arg.akis == "hb" else (TIP_TELEMETRY, 5001)

    ntp_ip = None
    n0 = None
    if arg.ntp:
        try:
            ntp_ip = socket.gethostbyname(arg.ntp)
            n0 = ntp_ornegi(ntp_ip)
        except OSError:
            n0 = None
        if n0 is None:
            print(f"NTP ({arg.ntp}) cevap vermedi: yalnizca PC saatine karsi olculecek.")

    adi = "HEARTBEAT, UDP 5002" if arg.akis == "hb" else "TELEMETRY, UDP 5001"
    print(f"{arg.arayuz} uzerinde {arg.sure} s dinleniyor ({adi}, {arg.periyot_ms} ms)...")
    p = subprocess.Popen(
        [tshark, "-i", arg.arayuz, "-f", f"udp dst port {port}", "-l", "-Q", "-n",
         "-a", f"duration:{arg.sure}", "-T", "fields", "-e", "frame.time_relative", "-e", "udp.payload"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
    akislar = collections.defaultdict(list)          # kaynak -> [(yakalama zamani, SEQ)]
    for satir in p.stdout:
        a = satir.split()
        if len(a) != 2:
            continue
        yuk = bytes.fromhex(a[1].replace(":", ""))
        # HANGAR cercevesi: A5 5A, VER 02, TYPE (3), SRC (4); SEQ ofset 8, big-endian
        if len(yuk) >= 12 and yuk[0] == 0xA5 and yuk[1] == 0x5A and yuk[3] == tip:
            akislar[yuk[4]].append((float(a[0]), struct.unpack(">H", yuk[8:10])[0]))
    p.wait()
    n1 = ntp_ornegi(ntp_ip) if (n0 is not None) else None

    if not akislar:
        hata = p.stderr.read().strip()[:300] if p.returncode not in (0, None) else ""
        print("Cerceve gelmedi: kart acik mi, arayuz dogru mu?", ("tshark: " + hata) if hata else "")
        return 1

    periyot_s = arg.periyot_ms / 1000.0
    kart = sure = 0.0
    cerceve = kayip = kopma = 0
    oranlar = []
    for kaynak in sorted(akislar):
        k, s, c, ky, kp = akis_topla(akislar[kaynak], periyot_s)
        kart += k
        sure += s
        cerceve += c
        kayip += ky
        kopma += kp
        if s > 0:
            oranlar.append(k / s - 1)
    if sure < 10:
        print(f"Yeterli veri yok ({cerceve} cerceve, {sure:.1f} s).")
        return 1

    sapma_pc = (kart / sure - 1) * 100
    oranlar.sort()
    print(f"{len(akislar)} kaynak, {cerceve} cerceve, SEQ kaybi {kayip}, yeniden baslama {kopma}")
    print(f"kart / yakalama zaman damgasi : {sapma_pc:+.3f} %  "
          f"(kaynaklar arasi {oranlar[0] * 100:+.3f} .. {oranlar[-1] * 100:+.3f} %)")
    if n1 is not None:
        oran = (n1[2] - n0[2]) / (n1[1] - n0[1])        # gercek s / PC s
        sapma = (kart / (sure * oran) - 1) * 100
        # En kotu durum: NTP yolunun tamamen tek yonlu gecikmesi (RTT / 2, iki uc)
        hata = (n0[0] + n1[0]) / 2 / (n1[2] - n0[2]) * 100
        print(f"PC saati / NTP                : {(1 / oran - 1) * 1e6:+.0f} ppm "
              f"(RTT {n0[0] * 1000:.0f} / {n1[0] * 1000:.0f} ms)")
        print(f"kart / gercek zaman (NTP)     : {sapma:+.3f} % (+-{hata:.3f} % en kotu durum), "
              f"{sapma * 36:+.1f} s/saat")
    print("Bu kartta: ST-LINK 8 MHz + eski firmware +0,84 %; HSI yedegi +0,226 %; ST-LINK 5 MHz -0,001 %.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
