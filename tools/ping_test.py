#!/usr/bin/env python3
"""HANGAR-3 F0 kabul kapisi: karta N ping (varsayilan 1000), kayip 0 olmali.

Isletim sisteminin kendi "ping" komutunu calistirir (ICMP icin yonetici hakki
gerekmez) ve "TTL=" iceren cevap satirlarini sayar. Bu ifade Windows'un
Turkce/Ingilizce ve Linux/macOS ciktilarinin hepsinde ayni oldugu icin dil
ayarindan etkilenmez. Windows ping saniyede bir gonderir: 1000 ping ~17 dk.

Ornekler:
    python tools/ping_test.py             # 1000 ping, F0 kabul testi
    python tools/ping_test.py -n 20       # hizli kontrol
Cikis kodu: 0 = kayip yok, 1 = kayip var.
"""
import argparse
import platform
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 ping kabul testi")
    ap.add_argument("--ip", default="192.168.10.2", help="kartin IP adresi")
    ap.add_argument("-n", "--sayi", type=int, default=1000, help="ping sayisi")
    ap.add_argument("-w", "--zaman-asimi", type=int, default=1000,
                    help="her cevap icin bekleme, ms")
    arg = ap.parse_args()

    if platform.system() == "Windows":
        komut = ["ping", "-n", str(arg.sayi), "-w", str(arg.zaman_asimi), arg.ip]
    else:
        komut = ["ping", "-c", str(arg.sayi),
                 "-W", str(max(1, arg.zaman_asimi // 1000)), arg.ip]

    print(" ".join(komut))
    cevap = 0
    satirlar = []
    with subprocess.Popen(komut, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as surec:
        for ham in surec.stdout:
            satir = ham.decode("ascii", errors="replace").rstrip()
            satirlar.append(satir)
            if b"ttl=" in ham.lower():
                cevap += 1
                if cevap % 100 == 0:
                    print(f"  {cevap} cevap")

    # ping'in kendi ozeti (istatistik satirlari)
    for satir in satirlar[-4:]:
        if satir.strip():
            print("  | " + satir)

    kayip = arg.sayi - cevap
    print(f"Sonuc: gonderilen={arg.sayi} cevap={cevap} kayip={kayip}")
    print("BASARILI" if kayip == 0 else "BASARISIZ")
    return 0 if kayip == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
