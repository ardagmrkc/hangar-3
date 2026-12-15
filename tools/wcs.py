#!/usr/bin/env python3
"""HANGAR-3 F8: en kotu durum senaryosu (WCS) kosusu ve WCET raporu.

Dokumandaki WCS yuk kalemleri, tek betikte:
  1. 16 robot hareketli, is tablosunda PENDING is: siparis tablosu dolu
     tutulur (AUTO_RESTOCK acik; PENDING < --bekleyen ise yeni siparis),
  2. ~100 Modbus istek/s, hepsi azami boyda (FC04 100-125 register) ve
     saniyede ~10 komut guvenli posta kutusundan (FC16 71 register + yanit),
  3. 1000 paket/s UDP seli (flood.py, ayri is parcacigi),
  4. LOG_LEVEL DEBUG ve log akisi (UDP 5003) acik,
  5. her --ariza-aralik saniyede E-STOP kurulur, kaldirilirken 2 robota
     ariza enjekte edilir (SYS_KOMUT_ROBOT_ARIZA, MOTOR); 15 s sonra onarilir,
  6. fiziksel E-STOP: --buton-dk dakikada betik "simdi 20 kez basin" der;
     E-STOP'u betik ~1,5 s sonra kendisi kaldirir (her basis bir olay),
  7. soguk cache: kart IAR "WCET" yapilandirmasiyla derlenmis olmali (tablo
     1700-1819'daki SOGUK bayragi raporda gorunur).
Basta zamanlama tablosu sifirlanir (SYS_KOMUT_ZAMANLAMA_SIFIRLA); sonda tablo
okunur, rta.py ile rapor uretilir ve kabul denetlenir: kacirma 0,
R_olculen <= R_RTA <= D, CPU <= %60, yigin payi >= %25, kart yeniden
baslamadi (IWDG yok), en az 10^5 is.

Modbus hiz siniri 100 istek/s (kova, iki istemci toplam): kosu sirasinda GUI
kapali olmali ya da betik --oran 50 ile calistirilmali.

PC tarafi duraklarsa (ornek: Windows konsolunda pencereye tiklayinca QuickEdit
secimi print'i bekletir) yuk o sure uygulanmamis olur. Betik QuickEdit'i kosu
boyunca kapatir, 2 s'den uzun her duraklamayi yazar ve kosuyu gecersiz sayar;
geride kalinca kacirilan istekleri telafi etmeye calismaz (kova asilmasin).

    python tools/wcs.py --ip 192.168.10.2 --sure 1800
Kisa deneme: --sure 120 --buton-dk 0 (butonsuz).
Cikis kodu: 0 = gecti, 1 = kaldi, 2 = baglanti / on kosul hatasi.
"""
import argparse
import os
import random
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from modbus_test import Istemci, ModbusHatasi  # noqa: E402
import hangar_guvenli as hg  # noqa: E402
import rta  # noqa: E402
from flood import Sel  # noqa: E402

# ---- ICD (regmap.h) ---------------------------------------------------------
IN_SISTEM_DURUMU, IN_UPTIME, IN_ROBOT_SAYISI, IN_CPU = 1, 2, 4, 8
IN_AKTIF_IS, IN_BEKLEYEN_IS, IN_POLIS, IN_DEPO_A = 9, 10, 12, 5
SISTEM = {0: "INIT", 1: "RUN", 2: "ESTOP", 3: "SAFE"}
IN_ESTOP_KAYNAK = 444           # guvenlik blogu: YOK 0, BUTON 1, MODBUS 2
ESTOP_KAYNAK = {0: "?", 1: "buton", 2: "Modbus"}
DURAKLAMA_S = 2.0               # bundan uzun dongu araligi: PC durdu
ESTOP_KALDIRMA_S = 1.5          # E-STOP'u bu kadar sonra kaldir (kalkmazsa yeniden dene)
BUTON_HEDEF = 20
HR_LOG = 1
LOG_DEBUG = 3
COIL_LOG_AKISI, COIL_AUTO_RESTOCK = 2, 3
SYS_ROBOT_ARIZA, ARIZA_MOTOR = 6, 1
KOMUT_SIPARIS = 1

def quickedit_kapat():
    """Windows konsolunda QuickEdit'i kapatir (pencereye tiklamak betigi
    durdurmasin); eski modu dondurur, sonda geri yuklenir."""
    if os.name != "nt":
        return None
    try:
        import ctypes
        k32 = ctypes.windll.kernel32
        h = k32.GetStdHandle(-10)               # STD_INPUT_HANDLE
        mod = ctypes.c_uint32()
        if not k32.GetConsoleMode(h, ctypes.byref(mod)):
            return None                         # konsol degil (yonlendirilmis)
        k32.SetConsoleMode(h, (mod.value | 0x80) & ~0x40)   # EXTENDED_FLAGS, QUICK_EDIT yok
        return (h, mod.value)
    except (AttributeError, OSError):
        return None


def quickedit_geri(eski):
    if eski is not None:
        import ctypes
        ctypes.windll.kernel32.SetConsoleMode(eski[0], eski[1])


VARSAYILAN_RAPOR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                "build", "wcs_rapor.md")

# Azami boy okumalar (FC04 en fazla 125 register): robot tablosu, urun ve is
# tablolari, siparis tablosu, zamanlama tablosu.
OKUMALAR = [(100, 125), (225, 125), (800, 125), (925, 125), (1050, 125),
            (1200, 125), (1325, 125), (650, 112), (1700, 120)]


class Kosu:
    def __init__(self, a):
        self.a = a
        # Ardisik iki istek en az 1/(2 x oran) arayla (kova patlamasi 20);
        # ortalama hiz ana dongude gercek istek sayisina gore tutulur.
        self.m = Istemci(a.ip, a.port, aralik=0.5 / a.oran)
        self.gv = hg.oturum(self.m)
        self.polis_red = 0
        self.posta_red = 0
        self.okuma_sira = 0
        self.estop_olay = 0
        self.buton_olay = 0
        self.son_kaynak = 0
        self.kaldirma = 0
        self.diger_hata = 0
        self.duraklamalar = []      # (t, s)
        self.estop_an = None
        self.estop_onceki = False
        self.ariza_bekliyor = False
        self.onarim = []            # (an, k)
        self.ariza_sayisi = 0
        self.siparis = 0
        self.bekleyen_max = 0
        self.uptime_son = 0
        self.reset = False
        self.durum = 1

    # ---- istekler ----
    def guvenli(self, islev, *arg):
        try:
            return islev(*arg)
        except ModbusHatasi as h:
            if h.kod == 6:
                self.polis_red += 1
            else:
                self.posta_red += 1
        except hg.GuvenliHata:
            self.posta_red += 1
        return None

    @property
    def istek_sayisi(self):
        return len(self.m.rtt)      # posta kutusunun yoklamalari dahil her istek

    def oku(self, adres, adet):
        try:
            return self.m.input_oku(adres, adet)
        except ModbusHatasi as h:
            if h.kod == 6:
                self.polis_red += 1
                return None
            raise

    def sistem_oku(self):
        s = self.oku(0, 22)
        if s is None:
            return None
        uptime = (s[IN_UPTIME] << 16) | s[IN_UPTIME + 1]
        if uptime + 2 < self.uptime_son:
            self.reset = True
            print(f"  [HATA] kart yeniden basladi (uptime {self.uptime_son} -> {uptime})")
        self.uptime_son = uptime
        self.durum = s[IN_SISTEM_DURUMU]
        self.bekleyen_max = max(self.bekleyen_max, s[IN_BEKLEYEN_IS])
        return s

    # ---- senaryo adimlari ----
    def estop_isle(self, simdi, t, s):
        """E-STOP'u ESTOP_KALDIRMA_S sonra kaldirir; kart hala E-STOP'taysa
        (istek kaybolduysa ya da Safety kabul etmediyse) yeniden dener."""
        estop = s[IN_SISTEM_DURUMU] == 2
        if estop and not self.estop_onceki:
            self.estop_olay += 1
            g = self.oku(IN_ESTOP_KAYNAK, 1)
            self.son_kaynak = g[0] if g else 0
            if self.son_kaynak == 1:
                self.buton_olay += 1
            print(f"  t={t:5.0f} s  E-STOP #{self.estop_olay} ({ESTOP_KAYNAK.get(self.son_kaynak, '?')}"
                  + (f", buton {self.buton_olay}/{BUTON_HEDEF}" if self.son_kaynak == 1 else "") + ")")
            self.estop_an = simdi
        elif self.estop_onceki and not estop and self.son_kaynak == 1:
            print(f"  t={t:5.0f} s  E-STOP kalkti; butona yeniden basabilirsiniz")
        self.estop_onceki = estop
        if not estop:
            self.estop_an = None
            return
        if self.estop_an is None:
            self.estop_an = simdi
        if simdi - self.estop_an >= ESTOP_KALDIRMA_S:
            self.estop_an = simdi
            self.kaldirma += 1
            if self.guvenli(self.gv.estop_kaldir) is not None:
                if self.ariza_bekliyor:
                    self.ariza_bekliyor = False
                    adet = max(2, s[IN_ROBOT_SAYISI])
                    for k in random.sample(range(adet), 2):
                        if self.guvenli(self.gv.sistem, SYS_ROBOT_ARIZA, k, ARIZA_MOTOR) == hg.TAMAM:
                            self.ariza_sayisi += 1
                            self.onarim.append((simdi + 15.0, k))

    def onar(self, simdi):
        kalan = []
        for an, k in self.onarim:
            if simdi >= an:
                self.guvenli(self.gv.sistem, SYS_ROBOT_ARIZA, k, 0)
            else:
                kalan.append((an, k))
        self.onarim = kalan

    def siparis_ver(self, s):
        if s[IN_SISTEM_DURUMU] == 1 and s[IN_BEKLEYEN_IS] < self.a.bekleyen:
            if self.guvenli(self.gv.siparis, KOMUT_SIPARIS, random.randrange(6),
                            random.randint(1, 120)) is not None:
                self.siparis += 1

    def buyuk_okuma(self):
        adres, adet = OKUMALAR[self.okuma_sira % len(OKUMALAR)]
        self.okuma_sira += 1
        self.oku(adres, adet)

    def durum_satiri(self, t, s):
        """Kova reddederse (06) False: satir sonra yeniden denenir."""
        try:
            z = rta.tablo_oku(self.m)
        except ModbusHatasi as h:
            if h.kod == 6:
                self.polis_red += 1
            else:
                self.diger_hata += 1
            return False
        topla = lambda k: sum(x[k] for x in z["satirlar"])  # noqa: E731
        print(f"  t={t:5.0f} s  {SISTEM.get(s[IN_SISTEM_DURUMU], '?'):5s} CPU %{s[IN_CPU] / 10:4.1f} "
              f"(en yuksek %{z['cpu_max'] / 10:4.1f})  is {topla('is'):9d}  kacirma {topla('kacirma')} "
              f"asim {topla('asim')}  | aktif {s[IN_AKTIF_IS]:2d} bekleyen {s[IN_BEKLEYEN_IS]:2d} "
              f"siparis komutu {self.siparis}  estop {self.estop_olay} ariza {self.ariza_sayisi}  "
              f"| {self.istek_sayisi / max(t, 1):.0f} istek/s, polis {self.polis_red}")
        return True


def main():
    ap = argparse.ArgumentParser(description="HANGAR-3 F8: WCS kosusu ve WCET raporu")
    ap.add_argument("--ip", default="192.168.10.2")
    ap.add_argument("--port", type=int, default=502)
    ap.add_argument("--sure", type=float, default=1800.0, help="kosu suresi, s (dokuman: 30 dk)")
    ap.add_argument("--oran", type=float, default=100.0, help="Modbus istek/s")
    ap.add_argument("--posta", type=float, default=10.0, help="posta kutusu komutu/s")
    ap.add_argument("--sel", type=int, default=1000, help="UDP paket/s (0: kapali)")
    ap.add_argument("--sel-port", type=int, default=5009)
    ap.add_argument("--bekleyen", type=int, default=32, help="hedef PENDING is sayisi")
    ap.add_argument("--ariza-aralik", type=float, default=120.0, help="E-STOP + ariza araligi, s")
    ap.add_argument("--buton-dk", type=float, default=10.0,
                    help="fiziksel buton istegi dakikasi (0: istenmez)")
    ap.add_argument("--rapor", metavar="DOSYA", default=VARSAYILAN_RAPOR,
                    help="Markdown rapor (varsayilan build/wcs_rapor.md, git disi)")
    ap.add_argument("--tohum", type=int, default=8)
    a = ap.parse_args()
    random.seed(a.tohum)

    try:
        k = Kosu(a)
    except OSError as h:
        print(f"baglanti kurulamadi: {h}")
        return 2
    m = k.m
    eski_hr = m.holding_oku(0, 2)
    eski_coil = m.bitler(1, 0, 4)
    s = k.sistem_oku()
    print(f"Kart: {SISTEM.get(s[IN_SISTEM_DURUMU], '?')}, {s[IN_ROBOT_SAYISI]} robot, "
          f"telemetri {eski_hr[0]} ms, LOG_LEVEL {eski_hr[1]}")
    if s[IN_SISTEM_DURUMU] == 3:
        print("kart SAFE modda: WCS kosulamaz")
        return 2
    if k.gv.sistem(rta.SYS_ZAMANLAMA_SIFIRLA) != hg.TAMAM:
        print("zamanlama tablosu sifirlanamadi (posta kutusu)")
        return 2
    m.tek_register_yaz(HR_LOG, LOG_DEBUG)
    m.coil_yaz(COIL_LOG_AKISI, True)
    m.coil_yaz(COIL_AUTO_RESTOCK, True)
    if s[IN_SISTEM_DURUMU] == 2:
        k.gv.estop_kaldir()
    eski_konsol = quickedit_kapat()

    sel = None
    if a.sel > 0:
        sel = Sel(a.ip, a.sel_port, a.sel)
        sel.baslat()
    print(f"WCS basladi: {a.sure:.0f} s, ~{a.oran:.0f} Modbus istek/s (posta {a.posta:.0f}/s), "
          f"UDP seli {a.sel} paket/s, LOG DEBUG, E-STOP + 2 ariza her {a.ariza_aralik:.0f} s")

    bas = time.monotonic()
    sonraki_sistem = bas
    sonraki_posta = bas
    sonraki_ariza = bas + a.ariza_aralik
    sonraki_satir = bas + 30.0
    buton_an = bas + 60.0 * a.buton_dk if a.buton_dk > 0 else None
    sonuc = 1
    # Hiz denetimi: (istek - taban_istek) / oran ~ (t - taban_t). 1 s'den fazla
    # geride kalinirsa taban yenilenir: kacirilan istekler telafi edilmez.
    taban_t, taban_istek = 0.0, k.istek_sayisi
    onceki = bas
    try:
        while True:
            simdi = time.monotonic()
            t = simdi - bas
            if simdi - onceki > DURAKLAMA_S:
                k.duraklamalar.append((onceki - bas, simdi - onceki))
                print(f"  [HATA] t={onceki - bas:5.0f} s  PC tarafi {simdi - onceki:.1f} s durdu "
                      f"(konsola tiklandi mi?): bu surede yuk uygulanmadi")
            onceki = simdi
            if t >= a.sure:
                break
            ileri = (k.istek_sayisi - taban_istek) / a.oran - (t - taban_t)
            if ileri > 0:
                time.sleep(min(ileri, 0.1))
                continue
            if ileri < -1.0:
                taban_t, taban_istek = t, k.istek_sayisi
            if buton_an is not None and simdi >= buton_an:
                buton_an = None
                print(f"\n  >>> SIMDI fiziksel E-STOP butonuna (B1 / mavi) {BUTON_HEDEF} kez basin. Her basista"
                      " E-STOP yazar; 'E-STOP kalkti' yazinca yeniden basin. <<<\n")
            try:
                if simdi >= sonraki_sistem:
                    sonraki_sistem = simdi + 0.25
                    s = k.sistem_oku()
                    if s is not None:
                        k.estop_isle(simdi, t, s)
                        k.onar(simdi)
                        if simdi >= sonraki_satir:
                            sonraki_satir = simdi + (30.0 if k.durum_satiri(t, s) else 1.0)
                    continue
                if simdi >= sonraki_ariza and k.durum == 1:
                    sonraki_ariza = simdi + a.ariza_aralik
                    if k.guvenli(k.gv.estop_kur) is not None:
                        k.ariza_bekliyor = True
                    continue
                if a.posta > 0 and simdi >= sonraki_posta and s is not None:
                    sonraki_posta = simdi + 1.0 / a.posta
                    if s[IN_SISTEM_DURUMU] == 1 and s[IN_BEKLEYEN_IS] < a.bekleyen:
                        k.siparis_ver(s)
                    else:
                        # A deposunun kendi modunu yeniden yazmak: Safety DEGISMEDI
                        # der, durum degismez (Safety yolu yine de calisir).
                        k.guvenli(k.gv.mod, 0, s[IN_DEPO_A])
                    continue
                k.buyuk_okuma()
            except ModbusHatasi as h:
                # Beklenmeyen exception (06 disi): say, kosuyu surdur.
                k.diger_hata += 1
                if k.diger_hata <= 5:
                    print(f"  [UYARI] t={t:5.0f} s  {h}")
        print("Kosu bitti; tablo okunuyor")
    except (ConnectionError, OSError) as h:
        print(f"  [HATA] baglanti koptu: {h}")
        k.reset = True
    finally:
        quickedit_geri(eski_konsol)
        if sel is not None:
            sel.durdur()
            print(f"UDP seli: {sel.gonderilen} paket")
        try:
            m.registerler_yaz(0, eski_hr)
            m.coil_yaz(COIL_LOG_AKISI, bool(eski_coil[COIL_LOG_AKISI]))
            m.coil_yaz(COIL_AUTO_RESTOCK, bool(eski_coil[COIL_AUTO_RESTOCK]))
            for _, rk in k.onarim:
                k.guvenli(k.gv.sistem, SYS_ROBOT_ARIZA, rk, 0)
        except (ConnectionError, OSError, ModbusHatasi):
            pass

    z = None
    for _ in range(10):
        try:
            z = rta.tablo_oku(m)
            break
        except ModbusHatasi:
            time.sleep(0.5)             # kova dolsun
        except (ConnectionError, OSError) as h:
            print(f"tablo okunamadi: {h}")
            return 2
    if z is None:
        print("tablo okunamadi (kart surekli mesgul)")
        return 2
    print(f"Yuk: {k.siparis} siparis komutu (tablo doluysa DOLU), en fazla {k.bekleyen_max} PENDING is, {k.estop_olay} E-STOP "
          f"olayi, {k.ariza_sayisi} ariza enjeksiyonu, {k.istek_sayisi} Modbus istegi "
          f"(polis reddi {k.polis_red}, posta reddi {k.posta_red}, diger exception {k.diger_hata}); "
          f"{k.kaldirma} E-STOP kaldirma istegi")
    os.makedirs(os.path.dirname(os.path.abspath(a.rapor)), exist_ok=True)
    tamam = rta.rapor(z, a.rapor)
    if not z["soguk"]:
        print("  [NOT]  kart sicak cache derlemesi (Debug/Release); WCET icin IAR 'WCET' yapilandirmasi")
    if k.reset:
        print("  [HATA] kosu sirasinda kart yeniden basladi / baglanti koptu")
        tamam = False
    if k.duraklamalar:
        en = max(d for _, d in k.duraklamalar)
        print(f"  [HATA] PC tarafi {len(k.duraklamalar)} kez durdu (en uzun {en:.0f} s): kosu gecersiz")
        tamam = False
    if a.buton_dk > 0 and 60.0 * a.buton_dk < a.sure and k.buton_olay < BUTON_HEDEF:
        print(f"  [HATA] buton E-STOP'u {k.buton_olay}/{BUTON_HEDEF}")
        tamam = False
    if tamam:
        sonuc = 0
    with open(a.rapor, "a", encoding="utf-8") as f:
        f.write(f"\n## WCS yükü\n\n- {a.sure:.0f} s; {k.istek_sayisi} Modbus isteği "
                f"(~{k.istek_sayisi / max(a.sure, 1):.0f}/s), poliçe reddi {k.polis_red}, posta reddi {k.posta_red}\n"
                f"- {k.siparis} sipariş komutu, en fazla {k.bekleyen_max} PENDING iş\n"
                f"- UDP seli {a.sel} paket/s ({sel.gonderilen if sel else 0} paket)\n"
                f"- {k.estop_olay} E-STOP olayı (butondan {k.buton_olay}), {k.ariza_sayisi} arıza enjeksiyonu\n"
                f"- PC duraklaması: {len(k.duraklamalar)}"
                + (f" (en uzun {max(d for _, d in k.duraklamalar):.0f} s; koşu geçersiz)" if k.duraklamalar else "")
                + "\n"
                f"- Yeniden başlama: {'VAR' if k.reset else 'yok'}\n")
    m.kapat()
    return sonuc


if __name__ == "__main__":
    sys.exit(main())
