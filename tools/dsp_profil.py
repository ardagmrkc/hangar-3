#!/usr/bin/env python3
"""HANGAR-3 F8 tani: Dispatcher isinin evre evre suresi (kartta olculur).

WCET derlemesinde Dispatcher her isi evrelere boler (firmware/App/dispatch/
dsp_profil.h) ve sonuclari DTCM'deki g_dsp_profil yapisina yazar. Bu betik
yapinin adresini map dosyasindan bulur, ST-LINK ile kart durdurulmadan
(STM32_Programmer_CLI, HOTPLUG) okur ve tabloyu yazar. DTCM cache'lenmez,
okunan deger guncel.

Her evre icin:
  C       gorevin kendi calismasi (ust oncelikli gorevlerin girisimi haric)
  duvar   ayni evrenin duvar saati suresi (girisim dahil)
  kesinti evre surerken Dispatcher'in kac kez kesildigi

Ornek (once IAR ile WCET derlemesi yuklenir, sonra rta.py --sifirla ve
wcs.py kosusu; kosu bittikten sonra):
    python tools/dsp_profil.py
    python tools/dsp_profil.py --dosya okuma.txt   (onceden kaydedilmis cikti)
IAR hata ayiklayicisi karta bagliysa once kapatilmali (ST-LINK tek baglanti).
"""
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys

KOK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAP = os.path.join(KOK, "firmware", "EWARM", "WCET", "List", "nefes_led.map")
CLI_ADAYLARI = [
    r"C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
]

IMZA = 0x50505344
SURUM = 1
EVRE = 16
BASLIK = ["imza", "surum", "mhz", "is_sayisi", "tur_sayisi", "asim_sayisi",
          "kesintisiz_is", "kesintisiz_c_max", "top_kesinti", "asim_kesinti",
          "enk_c", "enk_duvar", "enk_tur", "enk_kesinti", "enk_bloke", "rezerv"]
DIZILER = ["enk_ec", "enk_ew", "enk_ek", "max_ec", "asim_ec", "tur_ec"]
EVRE_ADI = ["bas (cache bosaltma)", "oncesi (filo, modlar)", "JobTable kilidi",
            "hazirlik", "ariza_devri", "bagimsiz_isler", "siparisler",
            "env kopyasi #3", "envanter+giris", "devriye+yaslandir",
            "atamalar", "is_takibi", "birak+gonder", "komut", "son (wdg)", "-"]


def adres_bul(map_yolu):
    desen = re.compile(r"^g_dsp_profil\s+0x([0-9a-fA-F']+)\s+0x([0-9a-fA-F]+)")
    with open(map_yolu, encoding="utf-8", errors="replace") as f:
        for satir in f:
            m = desen.match(satir)
            if m:
                return int(m.group(1).replace("'", ""), 16), int(m.group(2), 16)
    raise SystemExit("map dosyasinda g_dsp_profil yok (WCET derlemesi mi?): " + map_yolu)


def cli_bul():
    for aday in CLI_ADAYLARI:
        if os.path.isfile(aday):
            return aday
    yol = shutil.which("STM32_Programmer_CLI")
    if yol:
        return yol
    raise SystemExit("STM32_Programmer_CLI bulunamadi")


def kelimeler(metin, adres, boy):
    """CLI cikisindaki '0x2001xxxx : AAAAAAAA BBBBBBBB ...' satirlarindan kelimeler."""
    k = {}
    for satir in metin.splitlines():
        m = re.match(r"\s*0x([0-9A-Fa-f]{8})\s*:\s*((?:[0-9A-Fa-f]{8}\s*)+)", satir)
        if m:
            a = int(m.group(1), 16)
            for i, w in enumerate(m.group(2).split()):
                k[a + 4 * i] = int(w, 16)
    n = boy // 4
    eksik = [i for i in range(n) if adres + 4 * i not in k]
    if eksik:
        raise SystemExit("okuma eksik: %d kelime yok (CLI ciktisi asagida)\n%s" % (len(eksik), metin))
    return [k[adres + 4 * i] for i in range(n)]


def coz(w):
    p = dict(zip(BASLIK, w[:16]))
    i = 16
    for ad in DIZILER:
        p[ad] = w[i:i + EVRE]
        i += EVRE
    return p


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--map", default=MAP)
    ap.add_argument("--dosya", help="CLI ciktisini dosyadan oku (kartsiz)")
    a = ap.parse_args()

    adres, boy = adres_bul(a.map)
    if a.dosya:
        with open(a.dosya, encoding="utf-8", errors="replace") as f:
            metin = f.read()
    else:
        komut = [cli_bul(), "-c", "port=SWD", "mode=HOTPLUG", "-r32", "0x%08X" % adres, str(boy)]
        sonuc = subprocess.run(komut, capture_output=True, text=True, errors="replace")
        metin = sonuc.stdout + sonuc.stderr
    w = kelimeler(metin, adres, boy)
    p = coz(w)
    if p["imza"] != IMZA or p["surum"] != SURUM:
        raise SystemExit("profil yok ya da surum farkli (imza 0x%08X surum %d): kart WCET "
                         "derlemesiyle mi calisiyor, en az bir is bitti mi?" % (p["imza"], p["surum"]))

    mhz = p["mhz"] or 1
    us = lambda d: d / mhz  # noqa: E731
    tur = max(p["tur_sayisi"], 1)
    asim = max(p["asim_sayisi"], 1)
    print("Dispatcher profili (g_dsp_profil @ 0x%08X, %d MHz)" % (adres, mhz))
    print("  is %d (tur %d, komut %d), butceyi asan %d" % (
        p["is_sayisi"], p["tur_sayisi"], p["is_sayisi"] - p["tur_sayisi"], p["asim_sayisi"]))
    print("  kesinti: is basina ort %.1f, asan islerde ort %.1f; hic kesilmeyen is %d (en uzunu %.0f us)" % (
        p["top_kesinti"] / max(p["is_sayisi"], 1), p["asim_kesinti"] / asim,
        p["kesintisiz_is"], us(p["kesintisiz_c_max"])))
    print("  en uzun is: %s, C %.0f us, duvar %.0f us, %d kesinti, %d bekleme" % (
        "tur" if p["enk_tur"] else "komut", us(p["enk_c"]), us(p["enk_duvar"]),
        p["enk_kesinti"], p["enk_bloke"]))
    print()
    print("  %-22s %21s  %8s  %8s  %8s" % ("", "en uzun is", "evre", "tur", "asan is"))
    print("  %-22s %7s %7s %5s  %8s  %8s  %8s" % ("evre", "C us", "duvar", "kes.", "en uzun", "ort C", "ort C"))
    for e in range(EVRE):
        if EVRE_ADI[e] == "-":
            continue
        print("  %-22s %7.0f %7.0f %5d  %8.0f  %8.1f  %8.1f" % (
            EVRE_ADI[e], us(p["enk_ec"][e]), us(p["enk_ew"][e]), p["enk_ek"][e],
            us(p["max_ec"][e]), us(p["tur_ec"][e]) / tur, us(p["asim_ec"][e]) / asim))
    print("  %-22s %7.0f %7.0f %5d  %8s  %8.1f  %8.1f" % (
        "TOPLAM", us(sum(p["enk_ec"])), us(sum(p["enk_ew"])), sum(p["enk_ek"]), "",
        us(sum(p["tur_ec"])) / tur, us(sum(p["asim_ec"])) / asim))
    return 0


if __name__ == "__main__":
    sys.exit(main())
