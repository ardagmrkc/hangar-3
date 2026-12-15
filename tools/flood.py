#!/usr/bin/env python3
"""HANGAR-3 F8: UDP seli (WCS yuk kalemi 3: 1000 paket/s).

Karta saniyede --oran paket UDP gonderir. Varsayilan hedef kapali bir port
(5009): her paket ETH kesmesi, EMAC ve IP gorevlerinden gecip atilir; bu,
ag yiginin en kotu durum yukudur. --port 5000 debug derlemesindeki UDP yanki
gorevine gonderir (yanit trafigi de olusur; yanki gorevi WCET tablosunda
yoktur, olcumu bozar).

Windows'ta time.sleep cozunurlugu ~1-16 ms oldugu icin paketler 10 ms'lik
dilimlerde gonderilir; geride kalinirsa sonraki dilimde telafi edilir.
Tek basina:
    python tools/flood.py --ip 192.168.10.2 --sure 60
wcs.py bunu ayri is parcaciginda calistirir (Sel sinifi).
"""
import argparse
import socket
import sys
import threading
import time


class Sel:
    def __init__(self, ip, port=5009, oran=1000, boy=256):
        self.hedef = (ip, port)
        self.oran = oran
        self.veri = bytes(range(256)) * (boy // 256) + bytes(boy % 256)
        self.gonderilen = 0
        self.hata = 0
        self._dur = threading.Event()
        self._is = None

    def calis(self, sure=None):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        bas = time.perf_counter()
        try:
            while not self._dur.is_set():
                simdi = time.perf_counter()
                if sure is not None and simdi - bas >= sure:
                    break
                hedef_adet = int((simdi - bas) * self.oran)
                while self.gonderilen + self.hata < hedef_adet:
                    try:
                        s.sendto(self.veri, self.hedef)
                        self.gonderilen += 1
                    except OSError:
                        self.hata += 1
                time.sleep(0.005)
        finally:
            s.close()

    def baslat(self):
        self._is = threading.Thread(target=self.calis, daemon=True)
        self._is.start()

    def durdur(self):
        self._dur.set()
        if self._is is not None:
            self._is.join(2.0)


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 F8: UDP seli")
    ap.add_argument("--ip", default="192.168.10.2")
    ap.add_argument("--port", type=int, default=5009, help="hedef port (5009: kapali)")
    ap.add_argument("--oran", type=int, default=1000, help="paket/s")
    ap.add_argument("--boy", type=int, default=256, help="UDP veri boyu, bayt")
    ap.add_argument("--sure", type=float, default=60.0, help="s")
    a = ap.parse_args()
    sel = Sel(a.ip, a.port, a.oran, a.boy)
    bas = time.perf_counter()
    sel.calis(a.sure)
    gecen = time.perf_counter() - bas
    print(f"{sel.gonderilen} paket {gecen:.1f} s'de ({sel.gonderilen / gecen:.0f} paket/s), "
          f"gonderim hatasi {sel.hata}")
    return 0 if sel.hata == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
