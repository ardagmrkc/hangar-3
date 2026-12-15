using System.Drawing.Drawing2D;
using System.Globalization;
using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// Uc deponun ustten gorunumu (F4 haritasi, Hangar.Core/Harita.cs). Dunya
/// koordinatlari mm, y yukari: uc bitisik 25 m x 25 m depo, hucre 2500 mm.
/// Duvarlar ve gecitler, raflar, bloklar, sarj / park yerleri, kontrol
/// istasyonu (K), iade rafi (I), rampalar (R), GIRIS kapisi ve TESLIM
/// yuvalari cizilir. Urunler hucrelerinde (cesidine gore renkli kare),
/// tasinan urun robotun ustunde gosterilir. Robot konumu telemetriden
/// (UDP 5001, varsayilan 500 Hz: robotun her 2 ms'lik adimi) gelir; panel
/// ekran hizinda (~60 Hz) en son konumu cizer. Telemetri yoksa Modbus robot
/// bloklari (5 Hz) kullanilir. Robotun gittigi hucre kesikli cizgiyle
/// gosterilir. Fare bir hucrenin ustundeyken o hucrenin bilgisi alt satirda
/// yazar. Cizim GDI+ ile, cift tamponlu (titremez); degismeyen katman
/// (depolar, hucreler, duvarlar) boyut degisene kadar bir bitmapte tutulur.
/// </summary>
internal sealed class HaritaPaneli : Control
{
    // Gorunen dunya penceresi (mm): GIRIS (sutun -1) ve TESLIM (satir -1) dahil.
    private const int DunyaXMin = -Harita.HucreMm - 600;
    private const int DunyaXMax = (Harita.Sutun * Harita.HucreMm) + 600;
    private const int DunyaYMin = -Harita.HucreMm - 600;
    private const int DunyaYMax = (Harita.Satir * Harita.HucreMm) + 2600;
    private const int RobotYaricapMm = 850;
    private const int DuvarMm = 260;

    private static readonly Color ZeminRengi = Color.FromArgb(0xF4, 0xF5, 0xF7);
    private static readonly Color DepoRengi = Color.White;
    private static readonly Color IzgaraRengi = Color.FromArgb(0xE6, 0xE8, 0xEC);
    private static readonly Color DuvarRengi = Color.FromArgb(0x4A, 0x50, 0x5A);

    private static readonly Dictionary<HucreTuru, (Color Renk, string Harf, string Ad)> HucreStilleri = new()
    {
        [HucreTuru.Raf] = (Color.FromArgb(0xE3, 0xD3, 0xB4), "", "Raf"),
        [HucreTuru.Blok] = (Color.FromArgb(0xA7, 0xAD, 0xB5), "", "Blok"),
        [HucreTuru.Sarj] = (Color.FromArgb(0xE4, 0xD5, 0xF2), "Ş", "Şarj"),
        [HucreTuru.Park] = (Color.FromArgb(0xD8, 0xE8, 0xF8), "P", "Park"),
        [HucreTuru.Kontrol] = (Color.FromArgb(0xFF, 0xD9, 0xA8), "K", "Kontrol istasyonu"),
        [HucreTuru.Iade] = (Color.FromArgb(0xF6, 0xC6, 0xC6), "İ", "İade rafı"),
        [HucreTuru.Rampa] = (Color.FromArgb(0xC8, 0xE6, 0xC9), "R", "Rampa"),
        [HucreTuru.Giris] = (Color.FromArgb(0xC8, 0xE6, 0xC9), "G", "Giriş kapısı"),
        [HucreTuru.Teslim] = (Color.FromArgb(0xB2, 0xDF, 0xDB), "T", "Teslim yeri"),
    };

    private static readonly Dictionary<RobotDurumu, (Color Renk, string Ad)> DurumRenkleri = new()
    {
        [RobotDurumu.Idle] = (Color.FromArgb(0x75, 0x75, 0x75), "Boşta"),
        [RobotDurumu.Moving] = (Color.FromArgb(0x15, 0x65, 0xC0), "Harekette"),
        [RobotDurumu.Working] = (Color.FromArgb(0x2E, 0x7D, 0x32), "Çalışıyor"),
        [RobotDurumu.Charging] = (Color.FromArgb(0x6A, 0x1B, 0x9A), "Şarjda"),
        [RobotDurumu.Fault] = (Color.FromArgb(0xD3, 0x2F, 0x2F), "Arıza"),
        [RobotDurumu.Stopped] = (Color.FromArgb(0xE6, 0x51, 0x00), "Durdu (E-STOP)"),
    };

    /// <summary>Urun cesidi renkleri (renk koru dostu palet).</summary>
    internal static readonly Color[] SkuRenkleri =
    [
        Color.FromArgb(0x00, 0x72, 0xB2),
        Color.FromArgb(0x00, 0x9E, 0x73),
        Color.FromArgb(0xD5, 0x5E, 0x00),
        Color.FromArgb(0x8E, 0x5B, 0xA8),
        Color.FromArgb(0xE6, 0x9F, 0x00),
        Color.FromArgb(0x56, 0xB4, 0xE9),
    ];

    private readonly record struct RobotCizim(
        byte Id, RobotDurumu Durum, int X, int Y, int Z, int Vx, int Vy, byte Ariza);

    private readonly Font yazi;
    private readonly Font kucukYazi;
    private readonly Font baslikYazi;
    private readonly Font hucreYazisi;
    private List<RobotCizim> robotlar = [];
    private bool telemetridenMi;
    private IReadOnlyList<RobotKaydi> modbusRobotlari = [];
    private IReadOnlyList<UrunKaydi> urunler = [];
    private ushort arizaliMaske;
    private float olcek = 1f;
    private PointF koken;
    private (int Sutun, int Satir)? fareHucresi;
    private Bitmap? zemin;      // statik katman (OnPaint'teki olcek ve kokenle)

    public HaritaPaneli()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                 ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        yazi = new Font("Segoe UI", 7.5F, FontStyle.Bold);
        kucukYazi = new Font("Segoe UI", 7.5F);
        baslikYazi = new Font("Segoe UI", 11F, FontStyle.Bold);
        hucreYazisi = new Font("Segoe UI", 7F, FontStyle.Bold);
        BackColor = ZeminRengi;
    }

    /// <summary>
    /// Telemetri kayitlari (konum, 10 Hz), Modbus robot bloklari (tip, hedef,
    /// tasinan urun; telemetri yoksa konum), urun tablosu ve F6: Dispatcher'in
    /// arizali saydigi robotlar (bit k; COMM / TAKILI robotun kendi durumu
    /// FAULT degildir, kirmizi halkayla gosterilir).
    /// </summary>
    public void Guncelle(IReadOnlyList<TelemetriKaydi> telemetri, IReadOnlyList<RobotKaydi> modbus,
                         IReadOnlyList<UrunKaydi> yeniUrunler, ushort yeniArizaliMaske = 0)
    {
        modbusRobotlari = modbus;
        urunler = yeniUrunler;
        arizaliMaske = yeniArizaliMaske;
        telemetridenMi = telemetri.Count > 0;
        robotlar = telemetridenMi
            ? [.. telemetri.Select(t => new RobotCizim(t.Id, t.Durum, t.XMm, t.YMm, t.ZMm, t.VxMmS, t.VyMmS, t.ArizaKodu))]
            : [.. modbus.Select(m => new RobotCizim(m.Id, m.Durum, m.XMm, m.YMm, m.ZMm, 0, 0, m.ArizaKodu))];
        Invalidate();
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            yazi.Dispose();
            kucukYazi.Dispose();
            baslikYazi.Dispose();
            hucreYazisi.Dispose();
            zemin?.Dispose();
        }
        base.Dispose(disposing);
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (olcek <= 0)
        {
            return;
        }
        float xMm = ((e.X - koken.X) / olcek) + DunyaXMin;
        float yMm = DunyaYMax - ((e.Y - koken.Y) / olcek);
        int sutun = (int)Math.Floor(xMm / Harita.HucreMm);
        int satir = (int)Math.Floor(yMm / Harita.HucreMm);
        (int, int)? yeni = Harita.Tur(sutun, satir) == HucreTuru.Dis ? null : (sutun, satir);
        if (yeni != fareHucresi)
        {
            fareHucresi = yeni;
            Invalidate();
        }
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        fareHucresi = null;
        Invalidate();
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        Graphics g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
        g.Clear(BackColor);

        int altPay = LogicalToDeviceUnits(46);
        RectangleF alan = new(LogicalToDeviceUnits(8), LogicalToDeviceUnits(4),
                              Math.Max(1, Width - LogicalToDeviceUnits(16)),
                              Math.Max(1, Height - LogicalToDeviceUnits(8) - altPay));
        olcek = Math.Min(alan.Width / (DunyaXMax - DunyaXMin), alan.Height / (float)(DunyaYMax - DunyaYMin));
        float genislik = (DunyaXMax - DunyaXMin) * olcek;
        float yukseklik = (DunyaYMax - DunyaYMin) * olcek;
        koken = new PointF(alan.X + ((alan.Width - genislik) / 2), alan.Y + ((alan.Height - yukseklik) / 2));

        ZeminiCiz(g);
        Dictionary<byte, ushort> tasinan = UrunleriCiz(g);
        HedefleriCiz(g);
        foreach (RobotCizim r in robotlar)
        {
            RobotuCiz(g, r, tasinan);
        }
        if (fareHucresi is { } h)
        {
            HucreyiVurgula(g, h.Sutun, h.Satir);
        }

        float y = alan.Bottom + LogicalToDeviceUnits(4);
        LejantiCiz(g, new PointF(alan.X, y));
        g.DrawString(AltSatir(), kucukYazi, Brushes.Black, alan.X, y + LogicalToDeviceUnits(20));

        if (robotlar.Count == 0)
        {
            using StringFormat orta = new() { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
            using SolidBrush perde = new(Color.FromArgb(170, Color.White));
            RectangleF kutu = new(alan.X + (alan.Width / 4), alan.Y + (alan.Height / 2) - 20, alan.Width / 2, 40);
            g.FillRectangle(perde, kutu);
            g.DrawString("Telemetri bekleniyor (UDP 5001)…", baslikYazi, SystemBrushes.GrayText, kutu, orta);
        }
    }

    /// <summary>
    /// Depolar, hucreler ve duvarlar her karede ayni: panel boyutu degisene
    /// kadar bitmapte tutulur, karede yalnizca kopyalanir (60 Hz'de GDI+
    /// yukunun cogu buydu). Bitmap ekranla ayni DPI'da (yazilar ayni boyda).
    /// </summary>
    private void ZeminiCiz(Graphics g)
    {
        Size boy = new(Math.Max(1, Width), Math.Max(1, Height));
        if ((zemin is null) || (zemin.Size != boy) || (zemin.HorizontalResolution != g.DpiX))
        {
            zemin?.Dispose();
            zemin = new Bitmap(boy.Width, boy.Height);
            zemin.SetResolution(g.DpiX, g.DpiY);
            using Graphics z = Graphics.FromImage(zemin);
            z.SmoothingMode = SmoothingMode.AntiAlias;
            z.TextRenderingHint = System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
            z.Clear(BackColor);
            DepolariCiz(z);
            HucreleriCiz(z);
            DuvarlariCiz(z);
        }
        g.DrawImageUnscaled(zemin, 0, 0);
    }

    // Dunya (mm, y yukari) -> ekran (piksel, y asagi)
    private PointF Ekran(float xMm, float yMm) =>
        new(koken.X + ((xMm - DunyaXMin) * olcek), koken.Y + ((DunyaYMax - yMm) * olcek));

    private float Piksel(float mm) => mm * olcek;

    private RectangleF HucreDortgeni(int sutun, int satir, float icPayMm = 0)
    {
        PointF solUst = Ekran((sutun * Harita.HucreMm) + icPayMm, ((satir + 1) * Harita.HucreMm) - icPayMm);
        float kenar = Piksel(Harita.HucreMm - (2 * icPayMm));
        return new RectangleF(solUst.X, solUst.Y, kenar, kenar);
    }

    private void DepolariCiz(Graphics g)
    {
        using SolidBrush zemin = new(DepoRengi);
        using Pen izgara = new(IzgaraRengi, 1f);
        for (int d = 0; d < Icd.DepoSayisi; d++)
        {
            int x0 = d * Harita.DepoMm;
            PointF solUst = Ekran(x0, Harita.DepoMm);
            RectangleF r = new(solUst.X, solUst.Y, Piksel(Harita.DepoMm), Piksel(Harita.DepoMm));
            g.FillRectangle(zemin, r);
            for (int i = 1; i < Harita.DepoKenar; i++)
            {
                float x = r.X + Piksel(i * Harita.HucreMm);
                float y = r.Y + Piksel(i * Harita.HucreMm);
                g.DrawLine(izgara, x, r.Top, x, r.Bottom);
                g.DrawLine(izgara, r.Left, y, r.Right, y);
            }
            g.DrawString($"Depo {Adlar.Depo((byte)d)}", baslikYazi, Brushes.DimGray,
                         new PointF(r.X, r.Y - baslikYazi.GetHeight(g) - Piksel(DuvarMm)));
        }
    }

    private void HucreleriCiz(Graphics g)
    {
        using StringFormat orta = new() { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
        for (int satir = -1; satir <= Harita.Satir; satir++)
        {
            for (int sutun = -1; sutun <= Harita.Sutun; sutun++)
            {
                HucreTuru t = Harita.Tur(sutun, satir);
                if (!HucreStilleri.TryGetValue(t, out (Color Renk, string Harf, string Ad) stil))
                {
                    continue;
                }
                RectangleF r = HucreDortgeni(sutun, satir, 60);
                using SolidBrush dolgu = new(stil.Renk);
                g.FillRectangle(dolgu, r);
                if (t == HucreTuru.Blok)
                {
                    using HatchBrush tarama = new(HatchStyle.WideDownwardDiagonal, Color.FromArgb(0x8A, 0x90, 0x99), stil.Renk);
                    g.FillRectangle(tarama, r);
                }
                // F6: servis robotunun park yeri "S"
                string harfi = (t == HucreTuru.Park) && Harita.ServisParkiMi(sutun, satir) ? "S" : stil.Harf;
                if ((harfi.Length > 0) && (r.Width > 14))
                {
                    using SolidBrush harf = new(Color.FromArgb(150, 0x30, 0x30, 0x30));
                    g.DrawString(harfi, hucreYazisi, harf, r, orta);
                }
            }
        }
    }

    private void DuvarlariCiz(Graphics g)
    {
        using Pen duvar = new(DuvarRengi, Math.Max(2f, Piksel(DuvarMm))) { StartCap = LineCap.Square, EndCap = LineCap.Square };
        int h = Harita.HucreMm;
        int xSag = Harita.Sutun * h;
        int yUst = Harita.Satir * h;

        // Ust duvar tam; sol duvarda uc GIRIS, alt duvarda TESLIM acikligi var.
        g.DrawLine(duvar, Ekran(0, yUst), Ekran(xSag, yUst));
        g.DrawLine(duvar, Ekran(xSag, 0), Ekran(xSag, yUst));
        int yAlt = 0;
        foreach (int satir in Harita.GirisSatirlari.Order())
        {
            if (satir * h > yAlt)
            {
                g.DrawLine(duvar, Ekran(0, yAlt), Ekran(0, satir * h));
            }
            yAlt = (satir + 1) * h;
        }
        g.DrawLine(duvar, Ekran(0, yAlt), Ekran(0, yUst));
        g.DrawLine(duvar, Ekran(0, 0), Ekran(Harita.TeslimSutunu0 * h, 0));
        g.DrawLine(duvar, Ekran((Harita.TeslimSutunu1 + 1) * h, 0), Ekran(xSag, 0));

        // Depolar arasi duvarlar: gecit satirlari acik.
        foreach (int sutun in new[] { Harita.DepoKenar - 1, (2 * Harita.DepoKenar) - 1 })
        {
            int x = (sutun + 1) * h;
            for (int satir = 0; satir < Harita.Satir; satir++)
            {
                if (Harita.SagdaDuvar(sutun, satir))
                {
                    g.DrawLine(duvar, Ekran(x, satir * h), Ekran(x, (satir + 1) * h));
                }
            }
        }
    }

    /// <summary>Urunleri hucrelerine cizer; tasinanlari robot id -> urun id olarak dondurur.</summary>
    private Dictionary<byte, ushort> UrunleriCiz(Graphics g)
    {
        Dictionary<byte, ushort> tasinan = [];
        Dictionary<ushort, List<UrunKaydi>> hucrede = [];
        foreach (UrunKaydi u in urunler)
        {
            if ((u.Durum == UrunDurumu.Tasiniyor) && (u.Tutan != 0))
            {
                tasinan[u.Tutan] = u.Id;
            }
            else if (Harita.Gecerli(u.Dugum))
            {
                if (!hucrede.TryGetValue(u.Dugum, out List<UrunKaydi>? liste))
                {
                    liste = [];
                    hucrede[u.Dugum] = liste;
                }
                liste.Add(u);
            }
        }

        foreach ((ushort dugum, List<UrunKaydi> liste) in hucrede)
        {
            RectangleF r = HucreDortgeni(Harita.SutunNo(dugum), Harita.SatirNo(dugum), 260);
            float kare = r.Width / 2;
            for (int i = 0; i < Math.Min(liste.Count, 4); i++)
            {
                RectangleF k = new(r.X + ((i % 2) * kare), r.Y + ((i / 2) * kare), kare, kare);
                UrunKaresi(g, RectangleF.Inflate(k, -1, -1), liste[i]);
            }
            if (liste.Count > 4)
            {
                g.DrawString($"+{liste.Count - 4}", kucukYazi, Brushes.Black, r.Right, r.Top);
            }
        }
        return tasinan;
    }

    private static void UrunKaresi(Graphics g, RectangleF k, UrunKaydi u)
    {
        Color renk = (u.Sku < SkuRenkleri.Length) ? SkuRenkleri[u.Sku] : Color.Black;
        using SolidBrush dolgu = new(renk);
        g.FillRectangle(dolgu, k);
        if ((u.Bayrak & UrunBayragi.Paketli) != 0)
        {
            using Pen paket = new(Color.Black, 1.5f);
            g.DrawRectangle(paket, k.X, k.Y, k.Width, k.Height);
        }
        if ((u.Bayrak & UrunBayragi.BozukBilinen) != 0)
        {
            using Pen carpi = new(Color.FromArgb(0xD3, 0x2F, 0x2F), 2f);
            g.DrawLine(carpi, k.Left, k.Top, k.Right, k.Bottom);
            g.DrawLine(carpi, k.Right, k.Top, k.Left, k.Bottom);
        }
    }

    private void HedefleriCiz(Graphics g)
    {
        Dictionary<byte, RobotCizim> konum = robotlar.ToDictionary(r => r.Id);
        foreach (RobotKaydi m in modbusRobotlari)
        {
            if (!Harita.Gecerli(m.Hedef) || !konum.TryGetValue(m.Id, out RobotCizim r))
            {
                continue;
            }
            (int hx, int hy) = Harita.Merkez(m.Hedef);
            Color renk = DurumRenkleri.GetValueOrDefault(r.Durum, (Color.Black, "?")).Item1;
            using Pen kesikli = new(Color.FromArgb(120, renk), 1.5f) { DashStyle = DashStyle.Dash };
            PointF a = Ekran(r.X, r.Y);
            PointF b = Ekran(hx, hy);
            g.DrawLine(kesikli, a, b);
            float c = Math.Max(3f, Piksel(450));
            using Pen arti = new(Color.FromArgb(170, renk), 1.5f);
            g.DrawEllipse(arti, b.X - c, b.Y - c, 2 * c, 2 * c);
        }
    }

    private void RobotuCiz(Graphics g, RobotCizim r, Dictionary<byte, ushort> tasinan)
    {
        PointF m = Ekran(r.X, r.Y);
        float yaricap = Math.Max(LogicalToDeviceUnits(6), Piksel(RobotYaricapMm));
        Color renk = DurumRenkleri.GetValueOrDefault(r.Durum, (Color.Black, "?")).Item1;
        int sira = r.Id - Icd.DugumRobotIlk;
        bool dispatcherArizali = (sira >= 0) && (sira < Icd.AzamiRobot) && (((arizaliMaske >> sira) & 1) != 0);
        if ((r.Ariza != 0) || dispatcherArizali)
        {
            renk = DurumRenkleri[RobotDurumu.Fault].Renk;
        }
        RobotTipi? tip = modbusRobotlari.FirstOrDefault(k => k.Id == r.Id)?.Tip;

        // Hiz oku: 1 s'de gidilecek yol
        if ((r.Vx != 0) || (r.Vy != 0))
        {
            using AdjustableArrowCap uc = new(3, 3);
            using Pen ok = new(Color.FromArgb(160, renk), 2f) { CustomEndCap = uc };
            g.DrawLine(ok, m, Ekran(r.X + r.Vx, r.Y + r.Vy));
        }

        RectangleF daire = new(m.X - yaricap, m.Y - yaricap, 2 * yaricap, 2 * yaricap);
        using SolidBrush dolgu = new(renk);
        if (tip == RobotTipi.Sayim)
        {
            // Drone: elmas
            PointF[] elmas =
            [
                new(m.X, m.Y - yaricap), new(m.X + yaricap, m.Y),
                new(m.X, m.Y + yaricap), new(m.X - yaricap, m.Y),
            ];
            g.FillPolygon(dolgu, elmas);
        }
        else if (tip == RobotTipi.Servis)
        {
            // F6 servis robotu: kare
            g.FillRectangle(dolgu, RectangleF.Inflate(daire, -yaricap * 0.1f, -yaricap * 0.1f));
        }
        else
        {
            g.FillEllipse(dolgu, daire);
        }
        if (r.Z > 0)
        {
            using Pen halka = new(Color.Black, 1.5f);
            g.DrawEllipse(halka, RectangleF.Inflate(daire, 2, 2));
        }
        if (dispatcherArizali)
        {
            using Pen ariza = new(renk, 2.5f);
            g.DrawEllipse(ariza, RectangleF.Inflate(daire, 5, 5));
        }

        using StringFormat orta = new() { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
        g.DrawString(r.Id.ToString("X2", CultureInfo.InvariantCulture), yazi, Brushes.White, m, orta);

        // Tasinan urun: robotun sag ustunde kucuk kare
        if (tasinan.TryGetValue(r.Id, out ushort urunId) && (urunler.FirstOrDefault(u => u.Id == urunId) is { } u))
        {
            float k = Math.Max(6f, yaricap * 0.9f);
            UrunKaresi(g, new RectangleF(m.X + (yaricap * 0.5f), m.Y - (yaricap * 1.4f), k, k), u);
        }
    }

    private void HucreyiVurgula(Graphics g, int sutun, int satir)
    {
        using Pen vurgu = new(Color.FromArgb(0x15, 0x65, 0xC0), 2f);
        RectangleF r = HucreDortgeni(sutun, satir);
        g.DrawRectangle(vurgu, r.X, r.Y, r.Width, r.Height);
    }

    /// <summary>Fare altindaki hucrenin aciklamasi (yoksa kisa yardim).</summary>
    private string AltSatir()
    {
        string kaynak = telemetridenMi ? "Konum: telemetri (10 Hz)" : "Konum: Modbus (5 Hz; telemetri yok)";
        if (fareHucresi is not { } h)
        {
            return kaynak + "   |   Bir hücrenin bilgisini görmek için fareyi üstüne getirin.";
        }
        HucreTuru t = Harita.Tur(h.Sutun, h.Satir);
        string ad = HucreStilleri.TryGetValue(t, out (Color Renk, string Harf, string Ad) stil) ? stil.Ad : "Koridor";
        if ((t == HucreTuru.Park) && Harita.ServisParkiMi(h.Sutun, h.Satir))
        {
            ad = "Servis robotunun park yeri";
        }
        ushort dugum = Harita.Dugum(h.Sutun, h.Satir);
        string metin = string.Format(CultureInfo.CurrentCulture, "Hücre ({0}, {1}) düğüm {2}: {3}", h.Sutun, h.Satir, dugum, ad);
        if (Harita.Icerde(h.Sutun, h.Satir))
        {
            metin += $", depo {Adlar.Depo((byte)(h.Sutun / Harita.DepoKenar))}";
        }
        List<string> burada = [.. urunler.Where(u => u.Dugum == dugum).Select(UrunMetni)];
        if (burada.Count > 0)
        {
            metin += "   |   Ürünler: " + string.Join(", ", burada);
        }
        List<string> gelen = [.. modbusRobotlari.Where(m => m.Hedef == dugum).Select(m => m.Id.ToString("X2", CultureInfo.InvariantCulture))];
        if (gelen.Count > 0)
        {
            metin += "   |   Buraya giden robot: " + string.Join(", ", gelen);
        }
        return metin;
    }

    internal static string UrunMetni(UrunKaydi u)
    {
        string ek = (u.Bayrak & UrunBayragi.BozukBilinen) != 0 ? " (bozuk)"
            : (u.Bayrak & UrunBayragi.Paketli) != 0 ? " (paketli)" : string.Empty;
        return $"#{u.Id} {Skular.Ad(u.Sku)}{ek}";
    }

    private void LejantiCiz(Graphics g, PointF nokta)
    {
        float x = nokta.X;
        float kare = LogicalToDeviceUnits(10);
        foreach ((Color renk, string ad) in DurumRenkleri.Values)
        {
            using SolidBrush b = new(renk);
            g.FillEllipse(b, x, nokta.Y + 2, kare, kare);
            x += kare + 4;
            g.DrawString(ad, kucukYazi, Brushes.Black, x, nokta.Y);
            x += g.MeasureString(ad, kucukYazi).Width + LogicalToDeviceUnits(10);
        }
        x += LogicalToDeviceUnits(6);
        for (int s = 0; s < SkuRenkleri.Length; s++)
        {
            using SolidBrush b = new(SkuRenkleri[s]);
            g.FillRectangle(b, x, nokta.Y + 2, kare, kare);
            x += kare + 3;
            string ad = Skular.Tablo[s].Ad;
            g.DrawString(ad, kucukYazi, Brushes.Black, x, nokta.Y);
            x += g.MeasureString(ad, kucukYazi).Width + LogicalToDeviceUnits(6);
        }
        string ek = "  ✕ bozuk  ▢ paketli  ◆ drone  ■ servis robotu  S servis parkı  - - hedef  ◯ arızalı (Dispatcher)";
        g.DrawString(ek, kucukYazi, SystemBrushes.GrayText, x, nokta.Y);
    }
}
