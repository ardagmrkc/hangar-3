using System.Globalization;
using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// F4 "Siparisler" sekmesi: siparis verme / urun getirme (HR 10-12, tek
/// FC16), otomatik stok (coil 3), siparis / is / urun tablolari ve
/// Dispatcher ozeti (input register 600-1584, 2 Hz).
/// </summary>
internal sealed partial class AnaForm
{
    private static readonly Color BittiRengi = Color.FromArgb(0xE8, 0xF5, 0xE9);
    private static readonly Color BasarisizRengi = Color.FromArgb(0xFD, 0xE7, 0xE7);
    private static readonly Color BekleyenRengi = Color.FromArgb(0xFF, 0xF8, 0xE1);

    private const string OzSiparis = "Sipariş: alınan / teslim / başarısız / reddedilen";
    private const string OzKargo = "Teslim: ArdaKargo (≤ 50 km) / başka kargo";
    private const string OzAktif = "Aktif sipariş";
    private const string OzTutarli = "Envanter tutarlı mı";
    private const string OzUrun = "Ürün: toplam / rafta / taşınan / kontrolde / rampada / girişte";
    private const string OzKontrol = "Kontrol tablası (duran + ayrılan)";
    private const string OzStok = "Siparişe verilebilir stok";
    private const string OzGelen = "Gelen ürün: toplam / komutla / otomatik";
    private const string OzIade = "İade edilen / bozuk bildirimi";
    private const string OzSemafor = "Boş rampa (DockSem) / boş şarj A, B, C (ChargeSem)";
    private const string OzAtama = "İş ataması / yeniden gönderim / gönderilemeyen";
    private const string OzAlarm = "30 s'den uzun bekleyen iş alarmı / en uzun bekleme";
    private const string OzKilit = "Kilit zaman aşımı / kilit sırası ihlali";
    private const string OzRed = "Kaynak reddi / fencing reddi / rezervasyon engeli";
    private const string OzOncelik = "Askıya alınan iş / yaşlanma kademesi / en uzun HAZMAT bekleme";
    private const string OzKomut = "Komut: işlenen / düşen / son sonuç";
    private const string OzOto = "Otomatik stok (AUTO_RESTOCK)";

    private readonly ComboBox skuKutusu = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 250 };
    private readonly NumericUpDown kmKutusu = new()
    {
        Minimum = 1,
        Maximum = Icd.KmAzami,
        Value = Icd.KmVarsayilan,
        Width = 80,
    };
    private readonly Label kargoEtiketi = new() { AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(4, 6, 12, 4) };
    private readonly Button siparisDugmesi = new() { Text = "Sipariş ver", AutoSize = true };
    private readonly Button urunGetirDugmesi = new() { Text = "Girişe ürün getir", AutoSize = true };
    private readonly CheckBox otomatikStokKutusu = new()
    {
        Text = "Stok bitince ürün kendiliğinden gelsin (AUTO_RESTOCK, coil 3)",
        AutoSize = true,
        AutoCheck = false,
        Anchor = AnchorStyles.Left,
        Margin = new Padding(16, 6, 4, 4),
    };
    private readonly Label komutSonucuEtiketi = new()
    {
        Text = "Son komut: -",
        AutoSize = true,
        Anchor = AnchorStyles.Left,
        Margin = new Padding(8, 6, 8, 4),
    };
    private readonly ListView ozetListesi = new()
    {
        View = View.Details,
        FullRowSelect = true,
        GridLines = true,
        Dock = DockStyle.Fill,
        HeaderStyle = ColumnHeaderStyle.Nonclickable,
    };
    private readonly Dictionary<string, ListViewItem> ozetSatirlari = [];

    private readonly KayitTablosu<SiparisKaydi> siparisTablosu = new(
        new Sutun<SiparisKaydi>("Sipariş", 55, s => $"#{s.Id}", true),
        new Sutun<SiparisKaydi>("Ürün çeşidi", 110, s => Skular.Ad(s.Sku)),
        new Sutun<SiparisKaydi>("Durum", 105, s => Adlar.Siparis(s.Durum)),
        new Sutun<SiparisKaydi>("Adım", 75, s => s.Durum is SiparisDurumu.TeslimEdildi or SiparisDurumu.Basarisiz ? "-" : Adlar.Adim(s.Adim)),
        new Sutun<SiparisKaydi>("Mesafe", 60, s => $"{s.Km} km", true),
        new Sutun<SiparisKaydi>("Kargo", 85, s => s.Kargo == Kargo.Yok ? KargoTahmini(s.Km) : Adlar.KargoAdi(s.Kargo)),
        new Sutun<SiparisKaydi>("Ayrılan ürün", 70, s => s.Urun == 0 ? "-" : $"#{s.Urun}", true),
        new Sutun<SiparisKaydi>("Bozuk çıkan", 60, s => s.BozukCikan.ToString(CultureInfo.CurrentCulture), true),
        new Sutun<SiparisKaydi>("Süre", 55, s => $"{s.SureS} s", true),
        new Sutun<SiparisKaydi>("Neden", 120, s => Adlar.Neden(s.Neden)))
    {
        SatirRengi = s => s.Durum switch
        {
            SiparisDurumu.TeslimEdildi => BittiRengi,
            SiparisDurumu.Basarisiz => BasarisizRengi,
            SiparisDurumu.StokBekliyor => BekleyenRengi,
            _ => null,
        },
    };

    private readonly KayitTablosu<IsKaydi> isTablosu = new(
        new Sutun<IsKaydi>("İş", 45, j => j.Id.ToString(CultureInfo.CurrentCulture), true),
        new Sutun<IsKaydi>("Tür", 80, j => Adlar.IsTurAdi(j.Tur)),
        new Sutun<IsKaydi>("Durum", 80, j => Adlar.IsDurumAdi(j.Durum)),
        new Sutun<IsKaydi>("Robot", 50, j => j.Sahip == 0 ? "-" : $"0x{j.Sahip:X2}"),
        new Sutun<IsKaydi>("Öncelik", 120, j => j.Yaslandi
            ? $"{Adlar.Oncelik(j.TemelOncelik)} → {Adlar.Oncelik(j.Oncelik)} (yaşlandı)"
            : Adlar.Oncelik(j.Oncelik)),
        new Sutun<IsKaydi>("Sipariş", 55, j => j.Siparis == 0 ? "-" : $"#{j.Siparis}", true),
        new Sutun<IsKaydi>("Ürün", 50, j => j.Urun == 0 ? "-" : $"#{j.Urun}", true),
        new Sutun<IsKaydi>("Yaş", 50, j => $"{j.YasS} s", true))
    {
        SatirRengi = j => j.Durum switch
        {
            IsDurumu.Failed => BasarisizRengi,
            IsDurumu.Done => BittiRengi,
            IsDurumu.Pending when j.YasS > 30 => BekleyenRengi,
            _ => null,
        },
    };

    private readonly KayitTablosu<UrunKaydi> urunTablosu = new(
        new Sutun<UrunKaydi>("Ürün", 45, u => $"#{u.Id}", true),
        new Sutun<UrunKaydi>("Çeşit", 110, u => Skular.Ad(u.Sku)),
        new Sutun<UrunKaydi>("Durum", 75, u => Adlar.Urun(u.Durum)),
        new Sutun<UrunKaydi>("Hücre", 60, u => Adlar.Hucre(u.Dugum)),
        new Sutun<UrunKaydi>("Taşıyan", 55, u => u.Tutan == 0 ? "-" : $"0x{u.Tutan:X2}"),
        new Sutun<UrunKaydi>("Bayrak", 90, UrunBayraklari))
    {
        SatirRengi = u => (u.Bayrak & UrunBayragi.BozukBilinen) != 0 ? BasarisizRengi : null,
    };

    private int? bekleyenKomutSayaci;
    private string? bekleyenKomutAdi;

    private TabPage SiparisSekmesi()
    {
        for (int s = 0; s < Skular.Sayi; s++)
        {
            skuKutusu.Items.Add($"{Skular.Ad(s)} ({Skular.Aciklama(s)})");
        }
        skuKutusu.SelectedIndex = 0;
        kmKutusu.ValueChanged += (_, _) => kargoEtiketi.Text = KargoTahmini((int)kmKutusu.Value);
        kargoEtiketi.Text = KargoTahmini((int)kmKutusu.Value);
        siparisDugmesi.Click += async (_, _) => await DispatcherKomutuGonderAsync(SiparisKomutu.Siparis);
        urunGetirDugmesi.Click += async (_, _) => await DispatcherKomutuGonderAsync(SiparisKomutu.UrunGetir);
        otomatikStokKutusu.Click += OtomatikStokKutusu_Click;

        ipucu.SetToolTip(siparisDugmesi,
            "ORDER_NEW komutu (komut 1, SKU, km) güvenli posta kutusundan gider (F7, AES-GCM).\n" +
            "Dispatcher stoktan bir ürün ayırır: PICK → INSPECT → TRANSFER → LOAD.\n" +
            "Stok yoksa sipariş STOK BEKLİYOR olur; otomatik stok açıksa girişe ürün gelir.");
        ipucu.SetToolTip(urunGetirDugmesi,
            "COMMAND = 2: seçilen çeşitten bir ürün giriş kapısına gelir (km kullanılmaz).\n" +
            "Bir robot onu boş bir rafa yerleştirir.");
        ipucu.SetToolTip(kmKutusu, "Teslim mesafesi, km (1-2000). 50 km'ye kadar ArdaKargo, üstü başka kargo.");

        FlowLayoutPanel komutlar = new() { Dock = DockStyle.Top, AutoSize = true, WrapContents = true, Padding = new Padding(4) };
        komutlar.Controls.AddRange(
        [
            Etiket("Ürün çeşidi:"), skuKutusu, Etiket("Mesafe (km):"), kmKutusu, kargoEtiketi,
            siparisDugmesi, urunGetirDugmesi, otomatikStokKutusu, komutSonucuEtiketi,
        ]);

        ozetListesi.Columns.Add("Sayaç", 330);
        ozetListesi.Columns.Add("Değer", 260);
        string[] alanlar =
        [
            OzSiparis, OzKargo, OzAktif, OzTutarli, OzUrun, OzKontrol, OzStok, OzGelen, OzIade,
            OzSemafor, OzAtama, OzAlarm, OzOncelik, OzKilit, OzRed, OzKomut, OzOto,
        ];
        foreach (string alan in alanlar)
        {
            ListViewItem satir = new([alan, "-"]) { UseItemStyleForSubItems = false };
            ozetListesi.Items.Add(satir);
            ozetSatirlari[alan] = satir;
        }

        TableLayoutPanel izgara = new() { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 2 };
        izgara.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 58));
        izgara.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 42));
        izgara.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
        izgara.RowStyles.Add(new RowStyle(SizeType.Percent, 50));
        izgara.Controls.Add(Kutu("Siparişler (son 16)", siparisTablosu), 0, 0);
        izgara.Controls.Add(Kutu("Dispatcher özeti", ozetListesi), 1, 0);
        izgara.Controls.Add(Kutu("İş tablosu", isTablosu), 0, 1);
        izgara.Controls.Add(Kutu("Ürünler", urunTablosu), 1, 1);

        TabPage sayfa = new("Siparişler");
        sayfa.Controls.Add(izgara);
        sayfa.Controls.Add(komutlar);
        return sayfa;
    }

    private async Task DispatcherKomutuGonderAsync(SiparisKomutu tur)
    {
        if (worker is null)
        {
            return;
        }
        int sku = Math.Max(0, skuKutusu.SelectedIndex);
        int km = (int)kmKutusu.Value;
        string ad = tur == SiparisKomutu.Siparis
            ? string.Format(Kultur, "Sipariş ({0}, {1} km)", Skular.Tablo[sku].Ad, km)
            : string.Format(Kultur, "Ürün getir ({0})", Skular.Tablo[sku].Ad);

        int? onceki = son?.Ozet?.KomutSayaci;
        string? hata = await worker.Calistir(new DispatcherKomutu(tur, sku, km));
        if (hata is null)
        {
            bekleyenKomutSayaci = onceki;
            bekleyenKomutAdi = ad;
            komutSonucuEtiketi.ForeColor = SystemColors.ControlText;
            komutSonucuEtiketi.Text = $"Son komut: {ad} gönderildi, sonuç bekleniyor…";
            Bildir($"{ad} kart tarafından kabul edildi (güvenli posta kutusu).");
        }
        else
        {
            komutSonucuEtiketi.ForeColor = KirmiziRenk;
            komutSonucuEtiketi.Text = $"Son komut: {ad} gönderilemedi: {hata}";
            Bildir($"{ad} gönderilemedi: {hata}");
        }
    }

    private async void OtomatikStokKutusu_Click(object? sender, EventArgs e)
    {
        if (worker is null)
        {
            return;
        }
        string? hata = await worker.Calistir(new CoilYazKomutu(Icd.CoilAutoRestock, !otomatikStokKutusu.Checked));
        if (hata is not null)
        {
            Bildir($"Coil {Icd.CoilAutoRestock} yazılamadı: {hata}");
        }
    }

    private void SiparisleriGoster(Anlik? a)
    {
        bool bagli = a?.Durum == BaglantiDurumu.Bagli;
        siparisDugmesi.Enabled = bagli;
        urunGetirDugmesi.Enabled = bagli;
        otomatikStokKutusu.Enabled = bagli;
        if (a?.Coiller is { Count: > Icd.CoilAutoRestock } c)
        {
            otomatikStokKutusu.Checked = c[Icd.CoilAutoRestock];
        }

        siparisTablosu.Guncelle(a?.Siparisler ?? []);
        isTablosu.Guncelle(a?.Isler ?? []);
        urunTablosu.Guncelle(a?.Urunler ?? []);

        DispatcherOzeti? o = a?.Ozet;
        KomutSonucunuGoster(o);
        OzetYaz(OzSiparis, o is null ? "-" : $"{o.SiparisAlinan} / {o.SiparisTeslim} / {o.SiparisBasarisiz} / {o.SiparisRed}");
        OzetYaz(OzKargo, o is null ? "-" : $"{o.TeslimArda} / {o.TeslimBaska}");
        OzetYaz(OzAktif, o?.AktifSiparis.ToString(Kultur) ?? "-");
        OzetYaz(OzTutarli, o is null ? "-" : o.EnvanterTutarli ? "EVET" : "HAYIR",
                o is null ? null : o.EnvanterTutarli ? YesilRenk : KirmiziRenk);
        OzetYaz(OzUrun, o is null ? "-"
            : $"{o.UrunAktif} / {o.Rafta} / {o.Tasinan} / {o.Kontrolde} / {o.Rampada} / {o.Giriste}");
        OzetYaz(OzKontrol, o?.KDolu.ToString(Kultur) ?? "-");
        OzetYaz(OzStok, o is null ? "-"
            : string.Join(", ", o.Stok.Select((n, i) => $"{Skular.Tablo[i].Ad} {n}")));
        OzetYaz(OzGelen, o is null ? "-" : $"{o.UrunGelen} / {o.GirisKomut} / {o.GirisOto}");
        OzetYaz(OzIade, o is null ? "-" : $"{o.UrunIade} / {o.BozukBildirim}");
        OzetYaz(OzSemafor, o is null ? "-" : $"{o.RampaBos} / {string.Join(", ", o.SarjBos)}");
        OzetYaz(OzAtama, o is null ? "-" : $"{o.Atama} / {o.Tekrar} / {o.GonderimDusen}");
        OzetYaz(OzAlarm, o is null ? "-" : $"{o.Alarm} / {o.EnUzunBeklemeS} s",
                o is { Alarm: > 0 } ? TuruncuRenk : null);
        OzetYaz(OzOncelik, o is null ? "-" : $"{o.Askiya} / {o.Yaslanma} / {o.EnUzunHazmatBeklemeS} s",
                o is { EnUzunHazmatBeklemeS: > 30 } ? TuruncuRenk : null);
        OzetYaz(OzKilit, o is null ? "-" : $"{o.KilitZamanAsimi} / {o.KilitSiraIhlali}",
                o is { KilitSiraIhlali: > 0 } ? KirmiziRenk : null);
        OzetYaz(OzRed, o is null ? "-" : $"{o.KaynakRed} / {o.FencingRed} / {o.RezEngellenen}");
        OzetYaz(OzKomut, o is null ? "-" : $"{o.KomutSayaci} / {o.KomutDusen} / {Adlar.Sonuc(o.SonSonuc)}");
        OzetYaz(OzOto, o is null ? "-" : o.OtomatikStok ? "açık" : "kapalı");
    }

    /// <summary>Gonderilen komutu Dispatcher isleyince (KOMUT_SAYACI artinca) sonucunu yazar.</summary>
    private void KomutSonucunuGoster(DispatcherOzeti? o)
    {
        if ((bekleyenKomutAdi is null) || (o is null) || (o.KomutSayaci == bekleyenKomutSayaci))
        {
            return;
        }
        string metin = o.SonSonuc switch
        {
            KomutSonucu.Tamam when bekleyenKomutAdi.StartsWith("Sipariş", StringComparison.Ordinal)
                => $"kabul edildi: sipariş #{o.SonSiparis}",
            KomutSonucu.Tamam => "kabul edildi: ürün girişe geldi",
            _ => $"reddedildi ({Adlar.Sonuc(o.SonSonuc)})",
        };
        komutSonucuEtiketi.ForeColor = o.SonSonuc == KomutSonucu.Tamam ? YesilRenk : KirmiziRenk;
        komutSonucuEtiketi.Text = $"Son komut: {bekleyenKomutAdi} {metin}";
        bekleyenKomutAdi = null;
        bekleyenKomutSayaci = null;
    }

    private void OzetYaz(string alan, string deger, Color? renk = null)
    {
        ListViewItem.ListViewSubItem hucre = ozetSatirlari[alan].SubItems[1];
        if (hucre.Text != deger)
        {
            hucre.Text = deger;
        }
        Color yeni = renk ?? SystemColors.WindowText;
        if (hucre.ForeColor != yeni)
        {
            hucre.ForeColor = yeni;
        }
    }

    private static string KargoTahmini(int km) =>
        km <= Icd.ArdaKargoKmAzami ? "ArdaKargo" : "Başka kargo";

    private static string UrunBayraklari(UrunKaydi u)
    {
        List<string> b = [];
        if ((u.Bayrak & UrunBayragi.BozukBilinen) != 0)
        {
            b.Add("bozuk");
        }
        if ((u.Bayrak & UrunBayragi.Paketli) != 0)
        {
            b.Add("paketli");
        }
        return b.Count == 0 ? "-" : string.Join(", ", b);
    }

    private static GroupBox Kutu(string baslik, Control icerik)
    {
        GroupBox g = new() { Text = baslik, Dock = DockStyle.Fill, Padding = new Padding(6) };
        icerik.Dock = DockStyle.Fill;
        g.Controls.Add(icerik);
        return g;
    }
}
