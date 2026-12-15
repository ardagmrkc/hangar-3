using System.Globalization;
using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// F7 sekmesi "Guvenlik (F7)": guvenli oturum (SESSION_ID, PSK, kripto arka
/// ucu ve CRYP oz testi), posta kutusu sayaclari (input 2080-2095), telemetri
/// GMAC denetimi (UdpDinleyici) ve iki arka ucun acilis olcumu (input
/// 2096-2127). Dokuman HNG-SEC-01..03, deney 11 (replay) ve 12 (kurcalanmis
/// telemetri) bu sayaclarda gorunur; olcum "Uygulama sirasi" madde 4'tur.
/// </summary>
internal sealed partial class AnaForm
{
    private readonly ListView oturumListesi = SayacListesi();
    private readonly ListView postaListesi = SayacListesi();
    private readonly ListView gmacListesi = SayacListesi();
    private readonly ListView olcumListesi = OlcumListesi();

    private static readonly string[] OlcumIsleri =
    [
        "Posta çözme, 118 B (en uzun istek)",
        "Posta şifreleme, 3 B (MODE_SET yanıtı)",
        "Telemetri GMAC, 446 B (16 robot)",
    ];

    private static readonly (string Ad, string Aciklama)[] OturumAlanlari =
    [
        ("SESSION_ID", "açılışta donanım RNG'den; her reset yeni anahtar (input 14-17)"),
        ("SECURE_SESSION_READY", "oturum anahtarı türetildi (discrete input 2)"),
        ("PSK", "oturum anahtarı = HKDF-SHA-256(PSK, SESSION_ID)"),
        ("Kripto arka ucu", "AES-128-GCM'i kim hesaplıyor (input 2093)"),
        ("CRYP öz testi", "açılışta NIST GCM vektörleri; geçmezse yazılımda kalınır (input 2096-2098)"),
    ];

    private static readonly (string Ad, string Aciklama)[] PostaAlanlari =
    [
        ("Kabul edilen istek", "etiketi tutan, sayacı ilerleyen (2082-2083)"),
        ("Son kabul edilen sayaç", "sonraki istek bundan büyük olmalı (2080-2081)"),
        ("Etiket hatası", "SEC_TAG_FAIL: değiştirilmiş ya da yanlış anahtar (2084-2085)"),
        ("Replay", "SEC_REPLAY: sayaç eski ya da aynı (2086-2087)"),
        ("Biçim hatası", "boy, VER ya da yön yanlış (2088)"),
        ("Son sonuç", "son doğrulanan isteğin sonucu (2089)"),
        ("Son komut", "son doğrulanan isteğin tipi (2090)"),
    ];

    private static readonly (string Ad, string Aciklama)[] GmacAlanlari =
    [
        ("Karttaki telemetri sayacı", "sonraki çerçevenin 32 bit sayacı (2091-2092)"),
        ("Doğrulanıp gösterilen", "GMAC etiketi tutan telemetri"),
        ("GMAC hatası", "etiket tutmadı: çerçeve atıldı (deney 12)"),
        ("Etiketsiz", "FLAGS.AUTH yok: F7 öncesi yazılım ya da sahte çerçeve"),
        ("Oturum beklenirken gelen", "Modbus bağlantısı yokken doğrulanamadı"),
        ("Son reddedilen", "en son atılan telemetri çerçevesi"),
    ];

    // ================================================================ sekme

    private static ListView SayacListesi()
    {
        ListView l = new()
        {
            View = View.Details,
            FullRowSelect = true,
            GridLines = true,
            Dock = DockStyle.Fill,
            HeaderStyle = ColumnHeaderStyle.Nonclickable,
        };
        l.Columns.Add("Alan", 190);
        l.Columns.Add("Değer", 170, HorizontalAlignment.Right);
        l.Columns.Add("Açıklama", 380);
        return l;
    }

    private static ListView OlcumListesi()
    {
        ListView l = new()
        {
            View = View.Details,
            FullRowSelect = true,
            GridLines = true,
            Dock = DockStyle.Fill,
            HeaderStyle = ColumnHeaderStyle.Nonclickable,
        };
        l.Columns.Add("İş", 300);
        l.Columns.Add("Yazılım soğuk", 105, HorizontalAlignment.Right);
        l.Columns.Add("sıcak", 85, HorizontalAlignment.Right);
        l.Columns.Add("CRYP soğuk", 105, HorizontalAlignment.Right);
        l.Columns.Add("sıcak", 85, HorizontalAlignment.Right);
        l.Columns.Add("Hızlanma", 85, HorizontalAlignment.Right);
        foreach (string ad in OlcumIsleri)
        {
            l.Items.Add(new ListViewItem([ad, "-", "-", "-", "-", "-"]));
        }
        return l;
    }

    private static void Satirlar(ListView l, (string Ad, string Aciklama)[] alanlar)
    {
        foreach ((string ad, string aciklama) in alanlar)
        {
            l.Items.Add(new ListViewItem([ad, "-", aciklama]) { UseItemStyleForSubItems = false });
        }
    }

    private TabPage GuvenlikF7Sekmesi()
    {
        Satirlar(oturumListesi, OturumAlanlari);
        Satirlar(postaListesi, PostaAlanlari);
        Satirlar(gmacListesi, GmacAlanlari);

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 5, Padding = new Padding(8) };
        duzen.RowStyles.Add(new RowStyle(SizeType.Absolute, LogicalToDeviceUnits(160)));
        duzen.RowStyles.Add(new RowStyle(SizeType.Absolute, LogicalToDeviceUnits(205)));
        duzen.RowStyles.Add(new RowStyle(SizeType.Absolute, LogicalToDeviceUnits(185)));
        duzen.RowStyles.Add(new RowStyle(SizeType.Absolute, LogicalToDeviceUnits(125)));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(Grup("Güvenli oturum", oturumListesi), 0, 0);
        duzen.Controls.Add(Grup("Posta kutusu: kritik komutlar (input 2080-2095)", postaListesi), 0, 1);
        duzen.Controls.Add(Grup("Telemetri GMAC (UDP 5001)", gmacListesi), 0, 2);
        duzen.Controls.Add(Grup("Kripto arka uçları: açılış ölçümü, µs (input 2096-2127)", olcumListesi), 0, 3);
        duzen.Controls.Add(Not(
            "ESTOP_RELEASE, MODE_SET, CAPS_OVERRIDE, sipariş ve sistem komutları AES-128-GCM ile şifrelenip\n" +
            "posta kutusuna (holding 1000-1070) yazılır; düz Modbus yolları kapalıdır (exception 02).\n" +
            "E-STOP'u kurmak ve okumalar düz Modbus'tadır. Telemetri şifrelenmez, yalnızca GMAC ile\n" +
            "doğrulanır: Wireshark'ta okunur, değiştirilirse GUI çerçeveyi göstermez ve sayar.\n" +
            "Ölçüm zamanlayıcıdan önce, kesmesiz yapılır (C, R değil): soğuk = önbellek her denemeden önce\n" +
            "boşaltılarak en kötü, sıcak = en iyi."), 0, 4);

        TabPage sayfa = new("Güvenlik (F7)");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    // ================================================================ goruntu

    private void F7Goster(Anlik? a)
    {
        PostaOzeti? p = TaniCozucu.Posta(a?.PostaSayaclari);
        SistemBilgisi? s = a?.Sistem;
        bool? hazir = a?.DiscreteGirisler is { } di ? di[Icd.DiSecureSessionReady] : null;
        OnPaylasimliAnahtar? psk = worker?.Anahtar;

        Yaz(oturumListesi, 0, s is null ? "-" : $"{s.OturumKimligi:X16}");
        Yaz(oturumListesi, 1, hazir is null ? "-" : hazir.Value ? "evet" : "HAYIR",
            hazir is null ? null : hazir.Value ? YesilRenk : KirmiziRenk);
        Yaz(oturumListesi, 2, psk is null ? "-" : psk.Ornek ? "örnek anahtar (herkese açık)" : Path.GetFileName(psk.Kaynak),
            psk?.Ornek == true ? TuruncuRenk : null);
        Yaz(oturumListesi, 3, p is null ? "-" : p.ArkaUc switch
        {
            KriptoArkaUcu.Yazilim => "yazılım (TF-PSA-Crypto)",
            KriptoArkaUcu.Donanim => "donanım (CRYP)",
            _ => $"bilinmiyor ({(ushort)p.ArkaUc})",
        });

        KriptoOlcumu? o = TaniCozucu.KriptoOlcumu(a?.KriptoOlcumu);
        (string ozMetin, Color? ozRenk) = o switch
        {
            null => ("-", (Color?)null),
            { Durum: CrypDurumu.Yok } => ("CRYP yok (simülatör)", null),
            { Durum: CrypDurumu.TestKaldi } => ($"KALDI: denetim {o.OzTest}, yazılımda", KirmiziRenk),
            { Durum: CrypDurumu.Kapali } => ("geçti, derlemede kapalı", TuruncuRenk),
            _ => (string.Format(CultureInfo.InvariantCulture, "geçti (rev 0x{0:X4})", o.Revizyon), YesilRenk),
        };
        Yaz(oturumListesi, 4, ozMetin, ozRenk);
        OlcumGoster(o);

        string Sayi(uint? v) => v is null ? "-" : v.Value.ToString("N0", Kultur);
        Color? Uyari(uint? v) => v > 0 ? TuruncuRenk : null;
        Yaz(postaListesi, 0, Sayi(p?.Kabul));
        Yaz(postaListesi, 1, Sayi(p?.SonSayac));
        Yaz(postaListesi, 2, Sayi(p?.EtiketHatasi), Uyari(p?.EtiketHatasi));
        Yaz(postaListesi, 3, Sayi(p?.Replay), Uyari(p?.Replay));
        Yaz(postaListesi, 4, Sayi(p?.Bicim), Uyari(p?.Bicim));
        Yaz(postaListesi, 5, (p is null) || (p.Kabul == 0) ? "-" : Posta.Ad(p.SonSonuc),
            (p is null) || (p.Kabul == 0) ? null : p.SonSonuc == PostaSonucu.Tamam ? YesilRenk : TuruncuRenk);
        Yaz(postaListesi, 6, (p is null) || (p.Kabul == 0) ? "-" : KomutAdi(p.SonTip));

        UdpAnlik? u = udp?.Anlik();
        Yaz(gmacListesi, 0, Sayi(p?.TelemetriSayaci));
        Yaz(gmacListesi, 1, u is null ? "-" : u.TelemetriSayisi.ToString("N0", Kultur));
        Yaz(gmacListesi, 2, u is null ? "-" : u.GmacHatasi.ToString("N0", Kultur),
            u?.GmacHatasi > 0 ? KirmiziRenk : null);
        Yaz(gmacListesi, 3, u is null ? "-" : u.EtiketsizTelemetri.ToString("N0", Kultur),
            u?.EtiketsizTelemetri > 0 ? TuruncuRenk : null);
        Yaz(gmacListesi, 4, u is null ? "-" : u.OturumBekleyenTelemetri.ToString("N0", Kultur));
        Yaz(gmacListesi, 5, (u is null) || double.IsPositiveInfinity(u.SonReddedilenYasiMs) ? "-"
            : string.Format(Kultur, "{0:N1} s önce", u.SonReddedilenYasiMs / 1000.0));
    }

    private void OlcumGoster(KriptoOlcumu? o)
    {
        for (int i = 0; i < OlcumIsleri.Length; i++)
        {
            string[] h = ["-", "-", "-", "-", "-"];
            if (o?.OlcumVar == true)
            {
                KriptoSuresi y = o.Sure(i, KriptoArkaUcu.Yazilim);
                KriptoSuresi d = o.Sure(i, KriptoArkaUcu.Donanim);
                string Us(uint dongu) => o.Mikrosaniye(dongu).ToString("N1", Kultur);
                h[0] = Us(y.SogukMax);
                h[1] = Us(y.SicakMin);
                if (d.SogukMax > 0)
                {
                    h[2] = Us(d.SogukMax);
                    h[3] = Us(d.SicakMin);
                    h[4] = ((double)y.SogukMax / d.SogukMax).ToString("N1", Kultur) + "×";
                }
            }
            ListViewItem satir = olcumListesi.Items[i];
            for (int k = 0; k < h.Length; k++)
            {
                if (satir.SubItems[k + 1].Text != h[k])
                {
                    satir.SubItems[k + 1].Text = h[k];
                }
            }
        }
    }

    private static string KomutAdi(MesajTipi t) => t switch
    {
        MesajTipi.Estop => "ESTOP (0x7F)",
        MesajTipi.ModeSet => "MODE_SET (0x40)",
        MesajTipi.CapsOverride => "CAPS_OVERRIDE (0x41)",
        MesajTipi.OrderNew => "ORDER_NEW (0x10)",
        MesajTipi.Sistem => "SİSTEM (0xA0)",
        MesajTipi.FiloUret => "FİLO_ÜRET (0xA1)",
        _ => string.Format(CultureInfo.InvariantCulture, "0x{0:X2}", (byte)t),
    };

    private static void Yaz(ListView l, int satir, string metin, Color? renk = null)
    {
        ListViewItem.ListViewSubItem h = l.Items[satir].SubItems[1];
        if (h.Text != metin)
        {
            h.Text = metin;
        }
        Color r = renk ?? SystemColors.WindowText;
        if (h.ForeColor != r)
        {
            h.ForeColor = r;
        }
    }
}
