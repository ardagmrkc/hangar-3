using System.Drawing.Drawing2D;
using System.Globalization;
using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// Uc deponun ustten gorunumu (dokuman, "Harita ekrani"). Dunya koordinatlari
/// mm: depo k'nin orijini (40000 k, 0), 6 x 6 hucre, hucre 4000 mm; transfer
/// koridoru y = -4000. Robotlar durumlarina gore renklenir, arizali robot
/// kirmizi; z > 0 ise yuksekligi yazilir, hareket yonu kisa bir okla
/// gosterilir. Cizim GDI+ ile, cift tamponlu (titremez); 10 Hz guncellenir.
/// </summary>
internal sealed class HaritaPaneli : Control
{
    // Gorunen dunya penceresi (mm): depolarin cevresinde pay birakilir.
    private const int DunyaXMin = -3000;
    private const int DunyaXMax = (2 * Icd.DepoAraligiMm) + (Icd.IzgaraKenar * Icd.HucreMm) + 3000;
    private const int DunyaYMin = Icd.KoridorYMm - 3000;
    private const int DunyaYMax = (Icd.IzgaraKenar * Icd.HucreMm) + 5000;
    private const int RobotYaricapMm = 1100;
    private const int KoridorIlkXMm = Icd.HucreMm / 2;
    private const int KoridorSonXMm = (2 * Icd.DepoAraligiMm) + (Icd.IzgaraKenar * Icd.HucreMm) - (Icd.HucreMm / 2);

    private static readonly Color ZeminRengi = Color.FromArgb(0xF4, 0xF5, 0xF7);
    private static readonly Color DepoRengi = Color.White;
    private static readonly Color IzgaraRengi = Color.FromArgb(0xD5, 0xD8, 0xDD);
    private static readonly Color KoridorRengi = Color.FromArgb(0xE3, 0xE6, 0xEA);

    private static readonly Dictionary<RobotDurumu, (Color Renk, string Ad)> DurumRenkleri = new()
    {
        [RobotDurumu.Idle] = (Color.FromArgb(0x75, 0x75, 0x75), "Boşta"),
        [RobotDurumu.Moving] = (Color.FromArgb(0x15, 0x65, 0xC0), "Harekette"),
        [RobotDurumu.Working] = (Color.FromArgb(0x2E, 0x7D, 0x32), "Çalışıyor"),
        [RobotDurumu.Charging] = (Color.FromArgb(0x6A, 0x1B, 0x9A), "Şarjda"),
        [RobotDurumu.Fault] = (Color.FromArgb(0xD3, 0x2F, 0x2F), "Arıza"),
        [RobotDurumu.Stopped] = (Color.FromArgb(0xE6, 0x51, 0x00), "Durdu (E-STOP)"),
    };

    private readonly Font yazi;
    private readonly Font kucukYazi;
    private readonly Font baslikYazi;
    private IReadOnlyList<TelemetriKaydi> robotlar = [];
    private IReadOnlyDictionary<byte, RobotTipi> tipler = new Dictionary<byte, RobotTipi>();
    private float olcek = 1f;
    private PointF koken;

    public HaritaPaneli()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint |
                 ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        yazi = new Font("Segoe UI", 8.25F, FontStyle.Bold);
        kucukYazi = new Font("Segoe UI", 7.5F);
        baslikYazi = new Font("Segoe UI", 11F, FontStyle.Bold);
        BackColor = ZeminRengi;
    }

    /// <summary>Son telemetri kayitlari ve (Modbus'tan bilinen) robot tipleri.</summary>
    public void Guncelle(IReadOnlyList<TelemetriKaydi> yeniRobotlar, IReadOnlyDictionary<byte, RobotTipi> yeniTipler)
    {
        robotlar = yeniRobotlar;
        tipler = yeniTipler;
        Invalidate();
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            yazi.Dispose();
            kucukYazi.Dispose();
            baslikYazi.Dispose();
        }
        base.Dispose(disposing);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        Graphics g = e.Graphics;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
        g.Clear(BackColor);

        int lejantYuksekligi = LogicalToDeviceUnits(28);
        RectangleF alan = new(LogicalToDeviceUnits(8), LogicalToDeviceUnits(8),
                              Math.Max(1, Width - LogicalToDeviceUnits(16)),
                              Math.Max(1, Height - LogicalToDeviceUnits(16) - lejantYuksekligi));
        olcek = Math.Min(alan.Width / (DunyaXMax - DunyaXMin), alan.Height / (float)(DunyaYMax - DunyaYMin));
        float genislik = (DunyaXMax - DunyaXMin) * olcek;
        float yukseklik = (DunyaYMax - DunyaYMin) * olcek;
        koken = new PointF(alan.X + ((alan.Width - genislik) / 2), alan.Y + ((alan.Height - yukseklik) / 2));

        KoridoruCiz(g);
        for (int d = 0; d < Icd.DepoSayisi; d++)
        {
            DepoyuCiz(g, d);
        }
        foreach (TelemetriKaydi r in robotlar)
        {
            RobotuCiz(g, r);
        }
        LejantiCiz(g, new PointF(alan.X, alan.Bottom + LogicalToDeviceUnits(6)));

        if (robotlar.Count == 0)
        {
            using StringFormat orta = new() { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
            g.DrawString("Telemetri bekleniyor (UDP 5001)…", baslikYazi, SystemBrushes.GrayText, alan, orta);
        }
    }

    // Dunya (mm, y yukari) -> ekran (piksel, y asagi)
    private PointF Ekran(int xMm, int yMm) =>
        new(koken.X + ((xMm - DunyaXMin) * olcek), koken.Y + ((DunyaYMax - yMm) * olcek));

    private float Piksel(int mm) => mm * olcek;

    private void KoridoruCiz(Graphics g)
    {
        PointF a = Ekran(KoridorIlkXMm, Icd.KoridorYMm);
        PointF b = Ekran(KoridorSonXMm, Icd.KoridorYMm);
        using Pen bant = new(KoridorRengi, Math.Max(4f, Piksel(2400))) { StartCap = LineCap.Round, EndCap = LineCap.Round };
        g.DrawLine(bant, a, b);
        using Pen cizgi = new(IzgaraRengi, 1f) { DashStyle = DashStyle.Dash };
        g.DrawLine(cizgi, a, b);
        g.DrawString("Transfer koridoru (y = −4000)", kucukYazi, SystemBrushes.GrayText,
                     new PointF(a.X, b.Y + Math.Max(4f, Piksel(1400))));
    }

    private void DepoyuCiz(Graphics g, int depo)
    {
        int x0 = depo * Icd.DepoAraligiMm;
        int kenar = Icd.IzgaraKenar * Icd.HucreMm;
        PointF solUst = Ekran(x0, kenar);
        RectangleF r = new(solUst.X, solUst.Y, Piksel(kenar), Piksel(kenar));

        using SolidBrush zemin = new(DepoRengi);
        g.FillRectangle(zemin, r);
        using Pen izgara = new(IzgaraRengi, 1f);
        for (int i = 1; i < Icd.IzgaraKenar; i++)
        {
            float x = r.X + Piksel(i * Icd.HucreMm);
            float y = r.Y + Piksel(i * Icd.HucreMm);
            g.DrawLine(izgara, x, r.Top, x, r.Bottom);
            g.DrawLine(izgara, r.Left, y, r.Right, y);
        }
        // 0. satirdan koridora inisler
        using Pen inis = new(IzgaraRengi, 1f) { DashStyle = DashStyle.Dot };
        for (int s = 0; s < Icd.IzgaraKenar; s++)
        {
            int x = x0 + (s * Icd.HucreMm) + (Icd.HucreMm / 2);
            g.DrawLine(inis, Ekran(x, 0), Ekran(x, Icd.KoridorYMm));
        }
        using Pen cerceve = new(Color.FromArgb(0x90, 0x96, 0xA0), 1.5f);
        g.DrawRectangle(cerceve, r.X, r.Y, r.Width, r.Height);
        g.DrawString($"Depo {Adlar.Depo((byte)depo)}", baslikYazi, Brushes.DimGray,
                     new PointF(r.X, r.Y - baslikYazi.GetHeight(g) - 2));
    }

    private void RobotuCiz(Graphics g, TelemetriKaydi r)
    {
        PointF m = Ekran(r.XMm, r.YMm);
        float yaricap = Math.Max(LogicalToDeviceUnits(7), Piksel(RobotYaricapMm));
        (Color renk, _) = DurumRenkleri.GetValueOrDefault(r.Durum, (Color.Black, "?"));
        if (r.ArizaKodu != 0)
        {
            renk = DurumRenkleri[RobotDurumu.Fault].Renk;
        }
        bool drone = tipler.TryGetValue(r.Id, out RobotTipi tip) && (tip == RobotTipi.Sayim);

        // Hiz oku: 1 s'de gidilecek yol
        if ((r.VxMmS != 0) || (r.VyMmS != 0))
        {
            using AdjustableArrowCap uc = new(3, 3);
            using Pen ok = new(Color.FromArgb(160, renk), 2f) { CustomEndCap = uc };
            g.DrawLine(ok, m, Ekran(r.XMm + r.VxMmS, r.YMm + r.VyMmS));
        }

        RectangleF daire = new(m.X - yaricap, m.Y - yaricap, 2 * yaricap, 2 * yaricap);
        using SolidBrush dolgu = new(renk);
        if (drone)
        {
            // Drone: elmas
            PointF[] elmas =
            [
                new(m.X, m.Y - yaricap), new(m.X + yaricap, m.Y),
                new(m.X, m.Y + yaricap), new(m.X - yaricap, m.Y),
            ];
            g.FillPolygon(dolgu, elmas);
        }
        else
        {
            g.FillEllipse(dolgu, daire);
        }
        if (r.ZMm > 0)
        {
            using Pen halka = new(Color.Black, 1.5f);
            g.DrawEllipse(halka, RectangleF.Inflate(daire, 2, 2));
        }

        using StringFormat orta = new() { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center };
        g.DrawString(r.Id.ToString("X2", CultureInfo.InvariantCulture), yazi, Brushes.White, m, orta);
        if (r.ZMm > 0)
        {
            string z = string.Format(CultureInfo.CurrentCulture, "z {0:N0}", r.ZMm);
            g.DrawString(z, kucukYazi, Brushes.Black, new PointF(m.X + yaricap + 2, m.Y - yaricap));
        }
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
            x += g.MeasureString(ad, kucukYazi).Width + LogicalToDeviceUnits(12);
        }
        string ek = "◆ drone (SAYIM)   ◯ siyah halka: z > 0   ok: 1 s'lik yol";
        g.DrawString(ek, kucukYazi, SystemBrushes.GrayText, x, nokta.Y);
    }
}
