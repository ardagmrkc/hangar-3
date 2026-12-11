#!/usr/bin/env python3
"""HANGAR-3 F0: UDP echo testi.

Karta (varsayilan 192.168.10.2:5000) UDP istegi gonderir, cevabi okur ve
icerigin aynen geri geldigini dogrular. Her istegin ilk 4 bayti sira numarasi
(big-endian), kalani rastgele baytlardir. Yalnizca Python standart kutuphanesi.

Ornekler:
    python tools/udp_echo_test.py                  # 1 istek, 32 bayt
    python tools/udp_echo_test.py -n 1000 -s 1472  # 1000 istek, en buyuk yuk
Cikis kodu: 0 = hepsi dogru geldi, 1 = kayip / bozuk / port kapali.

Not: Kartta 5000 portu yalnizca debug derlemesinde acik (ICD). Release'de kart
ICMP "port unreachable" doner; betik bunu ayrica bildirir.
"""
import argparse
import os
import socket
import struct
import sys
import time

MAKS_YUK = 1472  # MTU 1500 - IPv4 basligi 20 - UDP basligi 8


def cevap_bekle(soket, beklenen, sira, son_an, sayac):
    """Beklenen cevabi son_an'a kadar bekler. Daha once zaman asimina
    ugramis bir istegin gec gelen cevabi atlanir ve sayilir."""
    while True:
        kalan = son_an - time.perf_counter()
        if kalan <= 0:
            return None
        soket.settimeout(kalan)
        try:
            veri = soket.recv(2048)
        except socket.timeout:
            return None
        if veri == beklenen:
            return veri
        if len(veri) >= 4 and struct.unpack(">I", veri[:4])[0] < sira:
            sayac["gec"] += 1
            continue
        return veri  # bozuk cevap


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 UDP echo testi")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("--port", type=int, default=5000, help="echo portu")
    ap.add_argument("-n", "--sayi", type=int, default=1, help="istek sayisi")
    ap.add_argument("-s", "--boyut", type=int, default=32,
                    help=f"yuk boyutu, bayt (4..{MAKS_YUK})")
    ap.add_argument("-t", "--zaman-asimi", type=float, default=1.0,
                    help="her cevap icin en fazla bekleme, saniye")
    ap.add_argument("-a", "--aralik", type=float, default=0.0,
                    help="istekler arasi bekleme, saniye")
    arg = ap.parse_args()

    if not 4 <= arg.boyut <= MAKS_YUK:
        ap.error(f"--boyut 4..{MAKS_YUK} olmali (daha buyugu IP'de parcalanir, "
                 "kart parcali paketi atar)")
    if arg.sayi < 1:
        ap.error("--sayi en az 1 olmali")

    soket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    # connect: yalnizca kartin cevaplari alinir; ICMP hatasi da bu sokete gelir.
    soket.connect((arg.ip, arg.port))

    sayac = {"dogru": 0, "kayip": 0, "bozuk": 0, "gec": 0}
    rtt_ms = []
    ayrintili = arg.sayi <= 10
    print(f"{arg.ip}:{arg.port} <- {arg.sayi} istek x {arg.boyut} bayt")

    for sira in range(arg.sayi):
        istek = struct.pack(">I", sira) + os.urandom(arg.boyut - 4)
        t0 = time.perf_counter()
        try:
            soket.send(istek)
            cevap = cevap_bekle(soket, istek, sira, t0 + arg.zaman_asimi, sayac)
        except ConnectionError:
            # Windows: WSAECONNRESET, Linux: ECONNREFUSED -> ICMP port unreachable
            print(f"HATA: {arg.ip}:{arg.port} kapali (ICMP port unreachable). "
                  "Kart Release derlemesiyle mi calisiyor? 5000 portu yalnizca "
                  "debug derlemesinde acik.")
            return 1
        sure = (time.perf_counter() - t0) * 1000.0

        if cevap is None:
            sayac["kayip"] += 1
            durum = "ZAMAN ASIMI"
        elif cevap == istek:
            sayac["dogru"] += 1
            rtt_ms.append(sure)
            durum = f"dogru  {sure:7.3f} ms"
        else:
            sayac["bozuk"] += 1
            durum = f"BOZUK  ({len(cevap)} bayt geldi)"

        if ayrintili:
            print(f"  #{sira:<5d} {durum}")
        elif (sira + 1) % 100 == 0:
            print(f"  {sira + 1:5d}/{arg.sayi}  dogru={sayac['dogru']} "
                  f"kayip={sayac['kayip']} bozuk={sayac['bozuk']}")

        if arg.aralik > 0:
            time.sleep(arg.aralik)

    soket.close()

    print(f"Sonuc: gonderilen={arg.sayi} dogru={sayac['dogru']} kayip={sayac['kayip']} "
          f"bozuk={sayac['bozuk']} gec_gelen={sayac['gec']}")
    if rtt_ms:
        print(f"RTT (ms): min={min(rtt_ms):.3f} ort={sum(rtt_ms) / len(rtt_ms):.3f} "
              f"maks={max(rtt_ms):.3f}")

    basarili = sayac["dogru"] == arg.sayi
    print("BASARILI" if basarili else "BASARISIZ")
    return 0 if basarili else 1


if __name__ == "__main__":
    sys.exit(main())
