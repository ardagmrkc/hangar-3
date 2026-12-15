"""HANGAR-3 F7: guvenli posta kutusu ve telemetri GMAC (Python araclari).

Kartla (firmware/App/sec/oturum.c, posta_kutusu.c) ayni kurallar:
  - oturum anahtari = HKDF-SHA-256(IKM = PSK, tuz = SESSION_ID (IN 14-17),
    bilgi = "HANGAR-3 oturum v1"), 16 bayt,
  - nonce = SESSION_ID[0:7] + yon (01 istek, 02 yanit, 03 telemetri) + sayac (BE),
  - AAD = VER 01, DIR, CTR (4, BE), Unit ID, SESSION_ID (8),
  - istek HR 1000 (boy) + 1001-1070 (cerceve, buyuk uclu paketli), FC16;
    yanit IN 2000 (boy) + 2001-2070; sayaclar IN 2080-2095.
Dogrulanamayan istek (bicim, etiket, replay) exception 03 alir; dogrulanmis
istegin sonucu (ACK, istek tipi, POSTA_*) yanittadir.
Telemetri (UDP 5001) sifrelenmez, yalnizca dogrulanir (GMAC): FLAGS.AUTH = 1,
CRC'den sonra 16 bayt etiket; nonce yonu 03, sayac 32 bit (SEQ alt 16 biti,
ust kismi IN 2091-2092'deki "sonraki telemetri sayaci"ndan), AAD = cercevenin
etiketten onceki butun baytlari.

PSK firmware/App/sec/secrets.h'den (.gitignore) okunur; HANGAR_PSK_DOSYA ortam
degiskeni baska bir dosya gosterebilir. secrets.h yoksa herkese acik ornek
anahtar (secrets.example.h) kullanilir ve uyarilir: simulator secrets.h'siz
derlendiyse o da ornegi kullanir.

Gereken paket: cryptography (pip install cryptography).
"""
import os
import re
import struct
import sys
import time

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

# ---- ICD (regmap.h, posta_kutusu.h, hangar_types.h ile ayni) --------------
IN_SESSION_ID = 14
DI_SECURE_SESSION_READY = 2
HR_SECURE_REQ, IN_SECURE_RESP, IN_SECURE_STAT = 1000, 2000, 2080
SECURE_RESP_BOYU, SECURE_STAT_BOYU = 72, 16
GS_SON_SAYAC, GS_KABUL, GS_ETIKET, GS_REPLAY, GS_BICIM = 0, 2, 4, 6, 8
GS_SON_SONUC, GS_SON_TIP, GS_TLM_SAYAC, GS_ARKA_UC = 9, 10, 11, 13
# Kripto arka ucu ve acilis olcumu (kripto.h KO_*): IN 2096-2127
IN_KRIPTO_OLCUM, KRIPTO_OLCUM_BOYU = 2096, 32
KO_CRYP_DURUM, KO_OZ_TEST, KO_REVIZYON, KO_TEKRAR, KO_MHZ, KO_SURE = 0, 1, 2, 3, 4, 8
CRYP_DURUM = {0: "YOK", 1: "ETKIN", 2: "TEST_KALDI", 3: "KAPALI"}
CRYP_YOK, CRYP_ETKIN, CRYP_TEST_KALDI, CRYP_KAPALI = 0, 1, 2, 3
OLCUM_ISLERI = ("posta cozme 118 B", "posta sifreleme 3 B", "telemetri GMAC 446 B")
ARKA_UCLAR = ("yazilim", "CRYP")

VER = 0x01
YON_ISTEK, YON_YANIT, YON_TELEMETRI = 0x01, 0x02, 0x03
BILGI = b"HANGAR-3 oturum v1"
ETIKET = 16
DUZ_AZAMI = 118

TIP_ORDER_NEW, TIP_MODE_SET, TIP_CAPS = 0x10, 0x40, 0x41
TIP_ESTOP, TIP_ACK, TIP_SISTEM, TIP_FILO_URET = 0x7F, 0x80, 0xA0, 0xA1
SYS_KARA_KUTU, SYS_ENJEKSIYON, SYS_ROBOT_ARIZA = 1, 5, 6

SONUC = {0: "TAMAM", 1: "TIP", 2: "DEGER", 3: "IZIN", 4: "BICIM", 5: "ETIKET",
         6: "REPLAY", 7: "OTURUM_YOK"}
TAMAM, TIP, DEGER, IZIN = 0, 1, 2, 3

KOK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SEC = os.path.join(KOK, "firmware", "App", "sec")


def psk_oku(dosya=None):
    """HNG_PSK { 0x.., ... } -> 16 bayt."""
    yol = dosya or os.environ.get("HANGAR_PSK_DOSYA") or os.path.join(SEC, "secrets.h")
    if not os.path.exists(yol):
        yol = os.path.join(SEC, "secrets.example.h")
        print("UYARI: secrets.h yok, herkese acik ornek anahtar kullaniliyor", file=sys.stderr)
    with open(yol, encoding="ascii") as f:
        m = re.search(r"#define\s+HNG_PSK\s*\{([^}]*)\}", f.read().replace("\\\n", " "))
    if not m:
        raise ValueError(f"{yol}: HNG_PSK bulunamadi")
    psk = bytes(int(x, 0) for x in m.group(1).replace(",", " ").split())
    if len(psk) != 16:
        raise ValueError(f"{yol}: HNG_PSK 16 bayt olmali ({len(psk)})")
    return psk


def oturum_anahtari(psk, sid):
    return HKDF(hashes.SHA256(), 16, sid, BILGI).derive(psk)


def nonce(sid, yon, sayac):
    return sid[:7] + bytes([yon]) + struct.pack(">I", sayac)


def aad(sid, yon, sayac, birim=1):
    return bytes([VER, yon]) + struct.pack(">I", sayac) + bytes([birim]) + sid


def tlm_sayaci(sira, sonraki):
    """SEQ (16 bit) -> 32 bit telemetri sayaci: sonraki'den (IN 2091-2092,
    cerceve alindiktan sonra okunmus) kucuk, alt 16 biti SEQ olan en buyuk sayi."""
    son = (sonraki - 1) & 0xFFFFFFFF
    return (son - ((son - sira) & 0xFFFF)) & 0xFFFFFFFF


def tlm_dogrula(anahtar, sid, cerceve, sayac):
    """Telemetri cercevesinin GMAC etiketi tutuyor mu (cerceve etiket dahil)."""
    if len(cerceve) <= ETIKET:
        return False
    try:
        AESGCM(anahtar).decrypt(nonce(sid, YON_TELEMETRI, sayac), cerceve[-ETIKET:],
                                cerceve[:-ETIKET])
        return True
    except InvalidTag:
        return False


def kripto_olcum(m):
    """IN 2096-2127: CRYP oz testi ve iki arka ucun is basina dongu sureleri.
    sure[(is, arka_uc)] = (soguk_max, sicak_min) dongu; arka uc 0 yazilim."""
    r = m.input_oku(IN_KRIPTO_OLCUM, KRIPTO_OLCUM_BOYU)
    u = lambda i: (r[i] << 16) | r[i + 1]  # noqa: E731
    sure = {}
    for i in range(len(OLCUM_ISLERI)):
        for a in range(len(ARKA_UCLAR)):
            b = KO_SURE + 4 * (2 * i + a)
            sure[(i, a)] = (u(b), u(b + 2))
    return {"durum": r[KO_CRYP_DURUM], "oz_test": r[KO_OZ_TEST], "revizyon": r[KO_REVIZYON],
            "tekrar": r[KO_TEKRAR], "mhz": r[KO_MHZ], "sure": sure}


def olcum_tablosu(o):
    """kripto_olcum() sonucunu rapor satirlarina cevirir (mikrosaniye)."""
    mhz = o["mhz"] or 1
    satirlar = [f"CRYP {CRYP_DURUM.get(o['durum'], o['durum'])}, oz test "
                f"{'gecti' if o['oz_test'] == 0 else ('denenmedi' if o['oz_test'] == 0xFFFF else 'kaldi: denetim %d' % o['oz_test'])}, "
                f"REV_ID {o['revizyon']:#06x}, {o['tekrar']} tekrar, {o['mhz']} MHz",
                f"{'is':22s} {'yazilim soguk':>14s} {'sicak':>9s} {'CRYP soguk':>12s} {'sicak':>9s} {'hizlanma':>9s}"]
    for i, ad in enumerate(OLCUM_ISLERI):
        ys, yc = o["sure"][(i, 0)]
        ds, dc = o["sure"][(i, 1)]
        oran = f"{ys / ds:8.1f}x" if ds else "-"
        satirlar.append(f"{ad:22s} {ys / mhz:11.1f} us {yc / mhz:6.1f} us {ds / mhz:9.1f} us "
                        f"{dc / mhz:6.1f} us {oran:>9s}")
    return satirlar


def paketle(cerceve):
    """Cerceve -> FC16 register'lari (boy + buyuk uclu paketli baytlar)."""
    b = cerceve + (b"\x00" if len(cerceve) % 2 else b"")
    return [len(cerceve)] + list(struct.unpack(f">{len(b) // 2}H", b))


def ac(regs):
    """Register'lar (boy + paketli baytlar) -> cerceve."""
    n = regs[0]
    return struct.pack(f">{len(regs) - 1}H", *regs[1:])[:n]


class GuvenliHata(Exception):
    pass


class GuvenliOturum:
    """Bir Modbus istemcisi uzerinden posta kutusu. m: input_oku, bitler,
    registerler_yaz metodlari olan istemci (tools/modbus_test.Istemci)."""

    def __init__(self, m, psk=None, birim=1):
        self.m = m
        self.psk = psk or psk_oku()
        self.birim = birim
        self.sayac = 0
        self.yenile()

    def yenile(self):
        regs = self.m.input_oku(IN_SESSION_ID, 4)
        self.sid = struct.pack(">4H", *regs)
        self.hazir = self.m.bitler(2, DI_SECURE_SESSION_READY, 1)[0] == 1
        self.anahtar = oturum_anahtari(self.psk, self.sid)
        self.aes = AESGCM(self.anahtar)
        self.sayac = self.son_sayac()

    def son_sayac(self):
        s = self.m.input_oku(IN_SECURE_STAT, 2)
        return (s[0] << 16) | s[1]

    def sayaclar(self):
        s = self.m.input_oku(IN_SECURE_STAT, SECURE_STAT_BOYU)
        u = lambda i: (s[i] << 16) | s[i + 1]  # noqa: E731
        return {"son_sayac": u(GS_SON_SAYAC), "kabul": u(GS_KABUL), "etiket": u(GS_ETIKET),
                "replay": u(GS_REPLAY), "bicim": s[GS_BICIM], "son_sonuc": s[GS_SON_SONUC],
                "son_tip": s[GS_SON_TIP], "tlm_sayac": u(GS_TLM_SAYAC), "arka_uc": s[GS_ARKA_UC]}

    def cerceve(self, duz, sayac):
        if not 1 <= len(duz) <= DUZ_AZAMI:
            raise ValueError("duz metin 1-118 bayt")
        c = self.aes.encrypt(nonce(self.sid, YON_ISTEK, sayac), bytes(duz),
                             aad(self.sid, YON_ISTEK, sayac, self.birim))
        return bytes([VER, YON_ISTEK]) + struct.pack(">I", sayac) + c

    def ham_yaz(self, cerceve):
        """Cerceveyi oldugu gibi yazar (replay / kurcalama denemeleri)."""
        self.m.registerler_yaz(HR_SECURE_REQ, paketle(cerceve))

    def yanit_oku(self, sayac, zaman_asimi=0.5):
        """IN 2000'i sayac gorunene kadar yoklar; (tip, sonuc) dondurur."""
        son = time.perf_counter() + zaman_asimi
        while True:
            regs = self.m.input_oku(IN_SECURE_RESP, 14)
            if regs[0] >= 6 + ETIKET:
                regs = self.m.input_oku(IN_SECURE_RESP, 1 + (regs[0] + 1) // 2)
                c = ac(regs)
                if c[0] == VER and c[1] == YON_YANIT and struct.unpack(">I", c[2:6])[0] == sayac:
                    try:
                        d = self.aes.decrypt(nonce(self.sid, YON_YANIT, sayac), c[6:],
                                             aad(self.sid, YON_YANIT, sayac, self.birim))
                    except InvalidTag:
                        raise GuvenliHata("yanitin etiketi tutmadi") from None
                    if len(d) != 3 or d[0] != TIP_ACK:
                        raise GuvenliHata(f"yanit bicimi hatali: {d.hex()}")
                    return d[1], d[2]
            if time.perf_counter() > son:
                raise GuvenliHata(f"yanit gelmedi (sayac {sayac})")
            time.sleep(0.01)

    def gonder(self, duz):
        """Komutu gonderir; dogrulanmis yanitin POSTA_* sonucunu dondurur.
        Kart yeniden baslamissa (SESSION_ID degisti) bir kez yeniler."""
        for deneme in range(2):
            self.sayac = max(self.sayac, self.son_sayac()) + 1   # GUI de gondermis olabilir
            try:
                self.ham_yaz(self.cerceve(duz, self.sayac))
                break
            except Exception as h:      # ModbusHatasi (modbus_test.py)
                if getattr(h, "kod", None) == 3 and deneme == 0:
                    eski = self.sid
                    self.yenile()
                    if self.sid != eski:
                        continue
                raise
        tip, sonuc = self.yanit_oku(self.sayac)
        if tip != duz[0]:
            raise GuvenliHata(f"yanit tipi {tip:#04x}, beklenen {duz[0]:#04x}")
        return sonuc

    # ---- komutlar (posta_kutusu.h) ----
    def estop_kaldir(self):
        return self.gonder([TIP_ESTOP, 0])

    def estop_kur(self):
        return self.gonder([TIP_ESTOP, 1])

    def mod(self, depo, mod):
        return self.gonder([TIP_MODE_SET, depo, mod])

    def caps(self, robot, maske):
        return self.gonder([TIP_CAPS, robot, maske >> 8, maske & 0xFF])

    def siparis(self, komut, sku, km):
        return self.gonder([TIP_ORDER_NEW, komut, sku, km >> 8, km & 0xFF])

    def sistem(self, komut, arg1=0, arg2=0):
        return self.gonder([TIP_SISTEM, komut, arg1 >> 8, arg1 & 0xFF, arg2 >> 8, arg2 & 0xFF])

    def filo_uret(self, tohum):
        return self.gonder([TIP_FILO_URET] + list(struct.pack(">I", tohum)))

    def tlm_dogrula(self, cerceve, sira, sonraki):
        """Telemetri cercevesini bu oturumun anahtariyla dogrular."""
        return tlm_dogrula(self.anahtar, self.sid, cerceve, tlm_sayaci(sira, sonraki))


def oturum(m):
    """Istemciye bagli tek GuvenliOturum (betikler arasi paylasilir)."""
    if getattr(m, "guvenli", None) is None:
        m.guvenli = GuvenliOturum(m)
    return m.guvenli
