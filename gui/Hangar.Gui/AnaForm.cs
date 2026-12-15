using System.Globalization;
using System.Net;
using System.Net.Sockets;
using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// HANGAR-3 GUI: baglanti, sistem bilgisi, robot tablosu, harita, siparisler
/// (F4; AnaForm.Siparisler.cs), mod ve guvenlik, fault ve kara kutu, log (F5;
/// AnaForm.F5.cs), ayarlar. Karta yalnizca ModbusWorker erisir; bu form goruntuleri (Anlik)
/// IProgress ile UI thread'inde alir ve komutlari worker'a verir. Telemetri
/// (UDP 5001), otobus aynasi (UDP 5002) ve log (UDP 5003) 10 Hz okunur;
/// yalnizca "Kart IP" kutusundaki adresten gelen paketler kabul edilir.
/// </summary>
internal sealed partial class AnaForm : Form
{
    private static readonly Color YesilRenk = Color.FromArgb(0x1E, 0x7B, 0x34);
    private static readonly Color KirmiziRenk = Color.FromArgb(0xC6, 0x28, 0x28);
    private static readonly Color TuruncuRenk = Color.FromArgb(0xB2, 0x6A, 0x00);
    private static readonly Color ArizaSatirRengi = Color.FromArgb(0xFD, 0xE7, 0xE7);
    private static readonly CultureInfo Kultur = CultureInfo.CurrentCulture;

    private const string AlanBaglanti = "Bağlantı";
    private const string AlanOturum = "SESSION_ID";
    private const string AlanSurumOzeti = "BUILD_HASH";
    private const string AlanFw = "FW sürümü";
    private const string AlanSistem = "Sistem durumu";
    private const string AlanCalisma = "Çalışma süresi";
    private const string AlanReset = "Son reset nedeni";
    private const string AlanRobot = "Robot sayısı";
    private const string AlanModlar = "Depo modları";
    private const string AlanCpu = "CPU yükü";
    private const string AlanIsler = "Aktif / bekleyen iş";
    private const string AlanLogKaybi = "Log kaybı (LOG_DROPS)";
    private const string AlanPolis = "Ağ polisi kaybı (NET_POLICED_DROPS)";
    private const string AlanTampon = "En az boş ağ tamponu";
    private const string AlanDiEstop = "ESTOP_ACTIVE (DI 0)";
    private const string AlanDiAriza = "ANY_FAULT (DI 1)";
    private const string AlanDiOturum = "SECURE_SESSION_READY (DI 2)";
    private const string AlanDiAcilis = "LAST_BOOT_WAS_FAULT (DI 3)";
    private const int MesajSuresiMs = 5000;
    private const string AlanIstek = "İstek / istisna";
    private const string AlanGecikme = "Gecikme (FC04 0-21)";
    private const string AlanYeniden = "Yeniden bağlanma / oturum değişimi";
    private const string AlanHata = "Son hata";
    private const int HaritaPeriyotMs = 100;
    private const int CizimPeriyotMs = 15;      // ~60 Hz (Windows zamanlayicisi 15,6 ms)
    private const double TelemetriUyariMs = 3000;

    private readonly Font buyukYazi = new("Segoe UI", 18F, FontStyle.Bold);
    private readonly Font estopYazisi = new("Segoe UI", 16F, FontStyle.Bold);
    private readonly ToolTip ipucu = new() { AutoPopDelay = 15000 };

    private readonly TextBox ipKutusu = new() { Text = "192.168.10.2", Width = 140 };
    private readonly NumericUpDown portKutusu = new() { Minimum = 1, Maximum = 65535, Value = Icd.TcpPort, Width = 80 };
    private readonly Button baglanDugmesi = new() { Text = "Bağlan", AutoSize = true };
    private readonly Label baglantiEtiketi = new() { Text = "Bağlı değil", AutoSize = true, Anchor = AnchorStyles.Left };

    private readonly TabControl sekmeler = new() { Dock = DockStyle.Fill };
    private readonly ListView sistemListesi = new()
    {
        View = View.Details,
        FullRowSelect = true,
        GridLines = true,
        Dock = DockStyle.Fill,
        HeaderStyle = ColumnHeaderStyle.Nonclickable,
    };
    private readonly Dictionary<string, ListViewItem> sistemSatirlari = [];

    private readonly CiftTamponluTablo robotTablosu = new();
    private IReadOnlyList<RobotKaydi> robotlar = [];

    private readonly Button estopDugmesi = new()
    {
        Text = "ACİL DURDUR\n(E-STOP)",
        BackColor = Color.FromArgb(0xC6, 0x28, 0x28),
        ForeColor = Color.White,
        FlatStyle = FlatStyle.Flat,
        Size = new Size(300, 110),
        Margin = new Padding(8),
    };
    private readonly Label sistemDurumuEtiketi = new() { Text = "-", AutoSize = true, Margin = new Padding(8, 4, 8, 4) };
    private readonly NumericUpDown telemKutusu = new()
    {
        Minimum = Icd.TelemPeriyotAsgari,
        Maximum = Icd.TelemPeriyotAzami,
        Increment = 10,
        Value = Icd.TelemPeriyotVarsayilan,
        Width = 90,
    };
    private readonly ComboBox logKutusu = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 110 };
    private readonly TextBox tohumKutusu = new() { Text = "00000000", Width = 110 };
    private readonly Button ayarYazDugmesi = new() { Text = "Ayarları karta yaz (FC16)", AutoSize = true };
    private readonly Button ayarGetirDugmesi = new() { Text = "Karttaki değerleri getir", AutoSize = true };
    private readonly Button filoUretDugmesi = new() { Text = "Filoyu bu tohumla yeniden üret", AutoSize = true };
    private readonly CheckBox telemetriKutusu = new() { Text = "TELEMETRY_ENABLE (coil 1)", AutoSize = true, AutoCheck = false };
    private readonly CheckBox logAkisiKutusu = new() { Text = "LOG_STREAM_ENABLE (coil 2)", AutoSize = true, AutoCheck = false };

    private readonly ToolStripStatusLabel durumYazisi = new() { Spring = true, TextAlign = ContentAlignment.MiddleLeft };
    // Sayaclar solda ve sabit genislikte: StatusStrip (Table yerlesimi) Spring
    // etiketinden SONRA gelen ogeyi, metni uzayinca tasirip gizliyordu.
    private readonly ToolStripStatusLabel istekYazisi = new()
    {
        AutoSize = false,
        TextAlign = ContentAlignment.MiddleLeft,
        BorderSides = ToolStripStatusLabelBorderSides.Right,
    };

    private readonly HaritaPaneli harita = new() { Dock = DockStyle.Fill };
    private readonly Label haritaDurumu = new() { AutoSize = true, Margin = new Padding(8, 6, 8, 2) };
    private readonly Label telemetriUyarisi = new()
    {
        AutoSize = true,
        Visible = false,
        ForeColor = Color.FromArgb(0xC6, 0x28, 0x28),
        Margin = new Padding(8, 2, 8, 8),
    };
    private readonly System.Windows.Forms.Timer haritaZamanlayici = new() { Interval = HaritaPeriyotMs };
    private readonly System.Windows.Forms.Timer cizimZamanlayici = new() { Interval = CizimPeriyotMs };
    private UdpDinleyici? udp;
    private long udpBaslangic;

    private ModbusWorker? worker;
    private int nesil;
    private Anlik? son;
    private ushort arizaliMaske;    // F6: son anliktaki Dispatcher devir blogundan (harita icin)
    private bool ayarlarGeldi;
    private int bilinenOturumDegisimi;
    private string? islemMesaji;
    private long islemMesajiBitis;

    public AnaForm()
    {
        Text = "HANGAR-3 Kontrol Paneli (GUI v1)";
        AutoScaleMode = AutoScaleMode.Dpi;
        // Olculer 96 DPI'a gore; ekran olcegine (125%, 150%) gore buyutulur.
        MinimumSize = LogicalToDeviceUnits(new Size(960, 600));
        Size = LogicalToDeviceUnits(new Size(1320, 760));
        StartPosition = FormStartPosition.CenterScreen;

        FlowLayoutPanel ust = new()
        {
            Dock = DockStyle.Top,
            AutoSize = true,
            Padding = new Padding(8, 8, 8, 4),
            WrapContents = false,
        };
        ust.Controls.AddRange([Etiket("Kart IP:"), ipKutusu, Etiket("Port:"), portKutusu, baglanDugmesi, baglantiEtiketi]);

        sekmeler.TabPages.Add(SistemSekmesi());
        sekmeler.TabPages.Add(RobotSekmesi());
        sekmeler.TabPages.Add(HaritaSekmesi());
        sekmeler.TabPages.Add(SiparisSekmesi());
        sekmeler.TabPages.Add(GuvenlikSekmesi());
        sekmeler.TabPages.Add(FaultSekmesi());
        sekmeler.TabPages.Add(DevirSekmesi());
        sekmeler.TabPages.Add(GuvenlikF7Sekmesi());
        sekmeler.TabPages.Add(ZamanlamaSekmesi());
        sekmeler.TabPages.Add(LogSekmesi());
        sekmeler.TabPages.Add(AyarSekmesi());

        // Boyut tutamagi kapali: 125% olcekte Spring etiketi tutamak payini
        // birkac piksel eksik hesaplayip tasiyor ve gizleniyordu.
        StatusStrip durumCubugu = new() { SizingGrip = false };
        istekYazisi.Width = LogicalToDeviceUnits(330);
        durumCubugu.Items.AddRange([istekYazisi, durumYazisi]);

        // Dock sirasi: once Fill, sonra ust ve alt seritler.
        Controls.Add(sekmeler);
        Controls.Add(ust);
        Controls.Add(durumCubugu);

        baglanDugmesi.Click += BaglanDugmesi_Click;
        estopDugmesi.Click += EstopDugmesi_Click;
        ayarYazDugmesi.Click += AyarYazDugmesi_Click;
        ayarGetirDugmesi.Click += (_, _) => AyarlariDoldur(son?.Ayarlar);
        filoUretDugmesi.Click += FiloUretDugmesi_Click;
        haritaZamanlayici.Tick += (_, _) =>
        {
            HaritayiGoster();
            LoguGoster();
        };
        cizimZamanlayici.Tick += (_, _) => HaritayiCiz();
        ipKutusu.TextChanged += (_, _) => KaynagiUygula();
        telemetriKutusu.Click += CoilKutusu_Click;
        logAkisiKutusu.Click += CoilKutusu_Click;

        ipucu.SetToolTip(estopDugmesi,
            "Coil 0 (ESTOP_ENGAGE) = 1 yazar. Şifresizdir ve tek tıkla gider (HNG-S-02).\n" +
            "Coil'den kaldırılamaz; ESTOP_RELEASE sistem komutuyla (geçici, F7'de güvenli komutla) kalkar.");
        ipucu.SetToolTip(tohumKutusu, "Filo üretim tohumu, 8 haneli onaltılık. 0 = donanım RNG.\n" +
            "Örnek: 00000049 (73) 16 robot, 00003039 (12345) 12 robot üretir.");
        ipucu.SetToolTip(telemKutusu, $"Telemetri periyodu, ms ({Icd.TelemPeriyotAsgari}-{Icd.TelemPeriyotAzami}). " +
            $"Varsayılan {Icd.TelemPeriyotVarsayilan} ms: 500 Hz, robotların her 2 ms'lik adımı.");
        ipucu.SetToolTip(ipKutusu, "Kartın adresi. Telemetri (UDP 5001-5002) yalnızca bu adresten kabul edilir.\n" +
            "Bu bilgisayarda çalışan modbus_sim'i izlemek için 127.0.0.1 yazın.");

        Goster(null);
    }

    protected override void OnLoad(EventArgs e)
    {
        base.OnLoad(e);
        F5Baslat();
        // Telemetri Modbus baglantisindan bagimsiz akar: form acilinca dinlenir.
        // F7: yalnizca GMAC etiketi tutan telemetri gosterilir; anahtar ve
        // sayac Modbus baglantisindan (SESSION_ID, IN 2091-2092) gelir.
        udp = new UdpDinleyici(dogrulayici: new TelemetriDogrulayici());
        udp.Baslat();
        udpBaslangic = Environment.TickCount64;
        KaynagiUygula();
        haritaZamanlayici.Start();
        cizimZamanlayici.Start();
    }

    protected override async void OnFormClosing(FormClosingEventArgs e)
    {
        haritaZamanlayici.Stop();
        cizimZamanlayici.Stop();
        if (worker is not null)
        {
            // Once baglantiyi duzgun kapat (FIN), sonra pencereyi kapat.
            e.Cancel = true;
            await KapatAsync();
            Close();
            return;
        }
        base.OnFormClosing(e);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            ipucu.Dispose();
            haritaZamanlayici.Dispose();
            cizimZamanlayici.Dispose();
            udp?.Dispose();
            F5Kapat();
            buyukYazi.Dispose();
            estopYazisi.Dispose();
        }
        base.Dispose(disposing);
    }

    // ------------------------------------------------------------------ sekmeler

    private TabPage SistemSekmesi()
    {
        sistemListesi.Columns.Add("Alan", 280);
        sistemListesi.Columns.Add("Değer", 560);
        string[] alanlar =
        [
            AlanBaglanti, AlanOturum, AlanSurumOzeti, AlanFw, AlanSistem, AlanCalisma, AlanReset,
            AlanRobot, AlanModlar, AlanCpu, AlanIsler, AlanLogKaybi, AlanPolis, AlanTampon,
            AlanDiEstop, AlanDiAriza, AlanDiOturum, AlanDiAcilis, AlanIstek, AlanGecikme, AlanYeniden, AlanHata,
        ];
        foreach (string alan in alanlar)
        {
            ListViewItem satir = new([alan, "-"]);
            sistemListesi.Items.Add(satir);
            sistemSatirlari[alan] = satir;
        }

        TabPage sayfa = new("Sistem");
        sayfa.Controls.Add(sistemListesi);
        return sayfa;
    }

    private TabPage RobotSekmesi()
    {
        robotTablosu.Dock = DockStyle.Fill;
        robotTablosu.ReadOnly = true;
        robotTablosu.VirtualMode = true;
        robotTablosu.AllowUserToAddRows = false;
        robotTablosu.AllowUserToDeleteRows = false;
        robotTablosu.AllowUserToResizeRows = false;
        robotTablosu.RowHeadersVisible = false;
        robotTablosu.SelectionMode = DataGridViewSelectionMode.FullRowSelect;
        robotTablosu.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
        robotTablosu.BackgroundColor = SystemColors.Window;

        // En dar genislik (96 DPI): baslik ve en uzun deger (HAZMAT'in 5 yetenegi) kesilmesin.
        (string Baslik, int Agirlik, int EnDar, bool Sayi)[] sutunlar =
        [
            ("ID", 45, 45, false), ("Tip", 85, 85, false), ("Depo", 50, 50, false), ("Durum", 85, 85, false),
            ("Yetenekler", 250, 250, false), ("Etkin yetenekler", 250, 250, false),
            ("X (mm)", 65, 65, true), ("Y (mm)", 65, 65, true), ("Z (mm)", 65, 65, true),
            ("Batarya", 65, 65, true), ("Arıza", 50, 50, true), ("İş", 40, 40, true), ("Dönem", 60, 60, true),
            ("HB yaşı (ms)", 95, 95, true), ("Ürün", 50, 50, true), ("Hedef", 65, 65, false),
        ];
        foreach ((string baslik, int agirlik, int enDar, bool sayi) in sutunlar)
        {
            DataGridViewTextBoxColumn s = new()
            {
                HeaderText = baslik,
                FillWeight = agirlik,
                MinimumWidth = LogicalToDeviceUnits(enDar),
                SortMode = DataGridViewColumnSortMode.NotSortable,
            };
            if (sayi)
            {
                s.DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleRight;
            }
            robotTablosu.Columns.Add(s);
        }
        robotTablosu.CellValueNeeded += RobotHucresi;
        robotTablosu.CellFormatting += RobotSatirRengi;

        TabPage sayfa = new("Robotlar");
        sayfa.Controls.Add(robotTablosu);
        return sayfa;
    }

    private TabPage HaritaSekmesi()
    {
        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 3 };
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.Controls.Add(harita, 0, 0);
        duzen.Controls.Add(haritaDurumu, 0, 1);
        duzen.Controls.Add(telemetriUyarisi, 0, 2);

        TabPage sayfa = new("Harita");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    private TabPage AyarSekmesi()
    {
        logKutusu.Items.AddRange(["ERROR", "WARN", "INFO", "DEBUG"]);
        logKutusu.SelectedIndex = (int)LogSeviyesi.Info;

        TableLayoutPanel ayarTablosu = new() { AutoSize = true, ColumnCount = 2, Margin = new Padding(8) };
        ayarTablosu.Controls.Add(Etiket($"TELEM_PERIOD_MS ({Icd.TelemPeriyotAsgari}-{Icd.TelemPeriyotAzami}):"), 0, 0);
        ayarTablosu.Controls.Add(telemKutusu, 1, 0);
        ayarTablosu.Controls.Add(Etiket("LOG_LEVEL:"), 0, 1);
        ayarTablosu.Controls.Add(logKutusu, 1, 1);

        FlowLayoutPanel ayarDugmeleri = new() { AutoSize = true, WrapContents = false };
        ayarDugmeleri.Controls.AddRange([ayarYazDugmesi, ayarGetirDugmesi]);

        FlowLayoutPanel ayarlar = Dikey();
        ayarlar.Controls.AddRange(
        [
            ayarTablosu,
            ayarDugmeleri,
            Not("Holding register 0-1 tek istekte yazılır (FC16); kart biri\n" +
                "geçersizse hiçbirini yazmaz (exception 03)."),
        ]);

        TableLayoutPanel tohumTablosu = new() { AutoSize = true, ColumnCount = 2, Margin = new Padding(8) };
        tohumTablosu.Controls.Add(Etiket("RNG_SEED (hex, 0 = donanım RNG):"), 0, 0);
        tohumTablosu.Controls.Add(tohumKutusu, 1, 0);

        FlowLayoutPanel filo = Dikey();
        filo.Controls.AddRange(
        [
            tohumTablosu,
            filoUretDugmesi,
            Not("Güvenli posta kutusundan FILO_URET komutuyla gider (F7; yalnızca\n" +
                "Debug derlemesi ve simülatör). Tohum karttakinden farklıysa\n" +
                "filo bu tohumla yeniden üretilir; register her zaman kullanılan\n" +
                "tohumu gösterir (0 yazılırsa donanım RNG'nin seçtiği)."),
        ]);

        FlowLayoutPanel coilPaneli = Dikey();
        coilPaneli.Controls.AddRange(
        [
            telemetriKutusu,
            logAkisiKutusu,
            Not("Tıklayınca karta yazılır (FC05); işaret karttaki\nson okunan değeri gösterir."),
        ]);

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 2, Padding = new Padding(8) };
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(Grup("Ayarlar (holding register 0-1)", ayarlar), 0, 0);
        duzen.Controls.Add(Grup("Filo (RNG_SEED, holding register 2-3)", filo), 1, 0);
        duzen.Controls.Add(Grup("Coil'ler", coilPaneli), 0, 1);

        TabPage sayfa = new("Ayarlar");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    // ------------------------------------------------------------------ olaylar

    private async void BaglanDugmesi_Click(object? sender, EventArgs e)
    {
        if (worker is not null)
        {
            await KapatAsync();
            return;
        }

        string ip = ipKutusu.Text.Trim();
        if (!IPAddress.TryParse(ip, out IPAddress? adres) || (adres.AddressFamily != AddressFamily.InterNetwork))
        {
            MessageBox.Show(this, "Geçerli bir IPv4 adresi girin (örnek: 192.168.10.2).", Text,
                            MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }

        udp?.KaynakSec(adres);
        logDinleyici?.KaynakSec(adres);
        // Eski worker'in gec gelen goruntuleri yeni baglantiyi ezmesin.
        int benimNesil = ++nesil;
        Progress<Anlik> ilerleme = new(a =>
        {
            if (benimNesil == nesil)
            {
                Goster(a);
            }
        });
        ayarlarGeldi = false;
        bilinenOturumDegisimi = 0;
        OnPaylasimliAnahtar psk;
        try
        {
            psk = OnPaylasimliAnahtar.Yukle();
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException
                                      or FormatException or OverflowException)
        {
            MessageBox.Show(this, $"PSK okunamadı, örnek anahtar kullanılacak: {ex.Message}", Text,
                            MessageBoxButtons.OK, MessageBoxIcon.Warning);
            psk = OnPaylasimliAnahtar.OrnekAnahtar;
        }
        worker = new ModbusWorker(new EasyModbusBaglanti(), ip, (int)portKutusu.Value, ilerleme, psk);
        worker.Baslat();
        Bildir(psk.Ornek
            ? "Uyarı: herkese açık örnek PSK kullanılıyor (secrets.h bulunamadı); kart gerçek anahtarla derlendiyse güvenli komutlar reddedilir."
            : $"Güvenli komutlar için PSK: {psk.Kaynak}");
        baglanDugmesi.Text = "Bağlantıyı kes";
        ipKutusu.Enabled = false;
        portKutusu.Enabled = false;
    }

    private async Task KapatAsync()
    {
        ModbusWorker? w = worker;
        if (w is null)
        {
            return;
        }
        worker = null;
        baglanDugmesi.Enabled = false;
        try
        {
            await w.DisposeAsync();
        }
        finally
        {
            baglanDugmesi.Enabled = true;
            baglanDugmesi.Text = "Bağlan";
            ipKutusu.Enabled = true;
            portKutusu.Enabled = true;
        }
    }

    private async void EstopDugmesi_Click(object? sender, EventArgs e)
    {
        if (worker is null)
        {
            Bildir("E-STOP gönderilemedi: karta bağlı değil");
            MessageBox.Show(this, "E-STOP gönderilemedi: karta bağlı değil.", Text,
                            MessageBoxButtons.OK, MessageBoxIcon.Error);
            return;
        }

        string? hata = await worker.Calistir(ModbusKomut.EstopKur);
        if (hata is null)
        {
            Bildir("E-STOP gönderildi (coil 0 = 1). Kaldırmak: \"Mod ve güvenlik\" sekmesinde ESTOP_RELEASE.");
        }
        else
        {
            MessageBox.Show(this, $"E-STOP gönderilemedi: {hata}", Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async void AyarYazDugmesi_Click(object? sender, EventArgs e)
    {
        if (worker is null)
        {
            return;
        }

        // Yalnizca 0-1: tohum (2-3) ayri dugmeyle yazilir, yoksa her kayitta
        // filo yeniden uretilebilirdi.
        ushort[] degerler =
        [
            (ushort)telemKutusu.Value,
            (ushort)Math.Max(0, logKutusu.SelectedIndex),
        ];
        ayarYazDugmesi.Enabled = false;
        string? hata = await worker.Calistir(new HoldingYazKomutu(Icd.HrTelemPeriodMs, degerler));
        ayarYazDugmesi.Enabled = worker is not null;
        if (hata is null)
        {
            Bildir("Ayarlar karta yazıldı (FC16, holding 0-1).");
        }
        else
        {
            MessageBox.Show(this, $"Ayarlar yazılamadı: {hata}", Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async void FiloUretDugmesi_Click(object? sender, EventArgs e)
    {
        if (worker is null)
        {
            return;
        }

        string metin = tohumKutusu.Text.Trim();
        if (metin.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
        {
            metin = metin[2..];
        }
        if ((metin.Length is 0 or > 8)
            || !uint.TryParse(metin, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out uint tohum))
        {
            MessageBox.Show(this, "RNG_SEED en fazla 8 haneli onaltılık bir sayı olmalı (örnek: 00000049).", Text,
                            MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }

        filoUretDugmesi.Enabled = false;
        string? hata = await worker.Calistir(new FiloUretKomutu(tohum));
        filoUretDugmesi.Enabled = worker is not null;
        if (hata is null)
        {
            // Kart kullanilan tohumu geri okutur (0 yazildiysa RNG'nin sectigi): alanlari tazele.
            ayarlarGeldi = false;
            Bildir($"FILO_URET 0x{tohum:X8} kabul edildi: tohum farklıysa filo yeniden üretildi.");
        }
        else
        {
            MessageBox.Show(this, $"Tohum yazılamadı: {hata}", Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async void CoilKutusu_Click(object? sender, EventArgs e)
    {
        if ((worker is null) || (sender is not CheckBox kutu))
        {
            return;
        }
        int adres = (kutu == telemetriKutusu) ? Icd.CoilTelemetryEnable : Icd.CoilLogStreamEnable;
        string? hata = await worker.Calistir(new CoilYazKomutu(adres, !kutu.Checked));
        if (hata is not null)
        {
            Bildir($"Coil {adres} yazılamadı: {hata}");
        }
    }

    // ------------------------------------------------------------------ goruntu

    private void Goster(Anlik? a)
    {
        son = a;
        arizaliMaske = TaniCozucu.Devir(a?.DevirBlogu)?.ArizaliMaske ?? 0;
        udp?.OturumAyarla(a?.TelemetriOturumu);
        BaglantiDurumu durum = a?.Durum ?? BaglantiDurumu.Kesik;
        (string metin, Color renk) = durum switch
        {
            BaglantiDurumu.Bagli => ($"Bağlı: {a!.Hedef}", YesilRenk),
            BaglantiDurumu.Baglaniyor => ($"Bağlanıyor: {a!.Hedef}", TuruncuRenk),
            BaglantiDurumu.Bekliyor => (string.Format(Kultur, "Bağlantı yok: {0:F1} s sonra yeniden denenecek",
                                                      a!.SonrakiDenemeMs / 1000.0), KirmiziRenk),
            _ => ("Bağlı değil", SystemColors.ControlText),
        };
        baglantiEtiketi.Text = metin;
        baglantiEtiketi.ForeColor = renk;
        durumYazisi.Text = (Environment.TickCount64 < islemMesajiBitis) ? islemMesaji
            : a?.SonHata is null ? metin
            : $"{metin}  |  Son hata: {a.SonHata}";
        istekYazisi.Text = a is null ? string.Empty
            : string.Format(Kultur, "İstek {0:N0} / istisna {1:N0}  |  gecikme {2:F1} ms",
                            a.IstekSayisi, a.IstisnaSayisi, a.SonGecikmeMs);

        if ((a is not null) && (a.OturumDegisimSayisi > bilinenOturumDegisimi))
        {
            // Kart yeniden basladi: ayarlar varsayilana dondu, alanlari tazele.
            bilinenOturumDegisimi = a.OturumDegisimSayisi;
            ayarlarGeldi = false;
        }

        SistemiGoster(a, metin);
        RobotlariGoster(a);
        GuvenligiGoster(a);
        SiparisleriGoster(a);
        F5Goster(a);
        F6Goster(a);
        F7Goster(a);
        F8Goster(a);
    }

    private void SistemiGoster(Anlik? a, string baglantiMetni)
    {
        Yaz(AlanBaglanti, baglantiMetni);
        SistemBilgisi? s = a?.Sistem;
        Yaz(AlanOturum, s is null ? "-" : $"{s.OturumKimligi:X16}");
        Yaz(AlanSurumOzeti, s is null ? "-" : $"{s.SurumOzeti:X8} (git kısa özeti, derlemede build_info.h)");
        Yaz(AlanFw, s is null ? "-" : $"{s.FwSurumu >> 8}.{s.FwSurumu & 0xFF} (0x{s.FwSurumu:X4})");
        Yaz(AlanSistem, s is null ? "-" : Adlar.Sistemin(s.Durum));
        Yaz(AlanCalisma, s is null ? "-" : Sure(s.CalismaS));
        Yaz(AlanReset, s is null ? "-" : Adlar.Reset(s.SonReset));
        Yaz(AlanRobot, s is null ? "-" : s.RobotSayisi.ToString(Kultur));
        Yaz(AlanModlar, s is null ? "-" : DepoModlari(s));
        Yaz(AlanCpu, s is null ? "-" : string.Format(Kultur, "%{0:F1} (Idle görevinin çalışma süresinden)", s.CpuYukuBinde / 10.0));
        Yaz(AlanIsler, s is null ? "-" : $"{s.AktifIs} / {s.BekleyenIs}");
        Yaz(AlanLogKaybi, s?.LogKaybi.ToString(Kultur) ?? "-");
        Yaz(AlanPolis, s?.PolisKaybi.ToString(Kultur) ?? "-");
        Yaz(AlanTampon, s?.MinBosTampon.ToString(Kultur) ?? "-");

        IReadOnlyList<bool>? d = a?.DiscreteGirisler;
        Yaz(AlanDiEstop, Bit(d, Icd.DiEstopActive));
        Yaz(AlanDiAriza, Bit(d, Icd.DiAnyFault));
        Yaz(AlanDiOturum, Bit(d, Icd.DiSecureSessionReady) + " (F7: güvenli oturum)");
        Yaz(AlanDiAcilis, Bit(d, Icd.DiLastBootWasFault));
        Yaz(AlanIstek, a is null ? "-" : string.Format(Kultur, "{0:N0} / {1:N0}", a.IstekSayisi, a.IstisnaSayisi));
        Yaz(AlanGecikme, (a?.SonGecikmeMs > 0) ? string.Format(Kultur, "{0:F2} ms", a.SonGecikmeMs) : "-");
        Yaz(AlanYeniden, a is null ? "-" : $"{a.YenidenBaglanmaSayisi} / {a.OturumDegisimSayisi}");
        Yaz(AlanHata, a?.SonHata ?? "-");
    }

    private void RobotlariGoster(Anlik? a)
    {
        robotlar = a?.Robotlar ?? [];
        if (robotTablosu.RowCount != robotlar.Count)
        {
            robotTablosu.RowCount = robotlar.Count;
        }
        robotTablosu.Invalidate();
    }

    private void GuvenligiGoster(Anlik? a)
    {
        SistemBilgisi? s = a?.Sistem;
        sistemDurumuEtiketi.Text = s is null ? "-" : Adlar.Sistemin(s.Durum);
        sistemDurumuEtiketi.ForeColor = s?.Durum switch
        {
            SistemDurumu.Run => YesilRenk,
            SistemDurumu.Estop => KirmiziRenk,
            null => SystemColors.ControlText,
            _ => TuruncuRenk,
        };

        if (a?.Coiller is { } c)
        {
            telemetriKutusu.Checked = c[Icd.CoilTelemetryEnable];
            logAkisiKutusu.Checked = c[Icd.CoilLogStreamEnable];
        }
        if (!ayarlarGeldi && (a?.Ayarlar is { } h))
        {
            AyarlariDoldur(h);
            ayarlarGeldi = true;
        }

        bool bagli = a?.Durum == BaglantiDurumu.Bagli;
        ayarYazDugmesi.Enabled = bagli;
        ayarGetirDugmesi.Enabled = bagli;
        filoUretDugmesi.Enabled = bagli;
        telemetriKutusu.Enabled = bagli;
        logAkisiKutusu.Enabled = bagli;
        // E-STOP dugmesi hicbir durumda gizlenmez / pasif olmaz.
    }

    /// <summary>
    /// Harita ekran hizinda (~60 Hz) en son telemetriyle cizilir: telemetri
    /// 500 Hz geldigi icin robot her karede gercek konumundadir (ara deger
    /// tahmini gerekmez). Harita sekmesi gorunmuyorsa cizilmez.
    /// </summary>
    private void HaritayiCiz()
    {
        if ((udp is null) || !harita.Visible)
        {
            return;
        }
        harita.Guncelle(udp.TelemetriRobotlari(), robotlar, son?.Urunler ?? [], arizaliMaske);
    }

    private void HaritayiGoster()
    {
        if (udp is null)
        {
            return;
        }
        UdpAnlik u = udp.Anlik();

        string yas = double.IsPositiveInfinity(u.SonTelemetriYasiMs)
            ? "hiç gelmedi"
            : string.Format(Kultur, "{0:N0} ms önce", u.SonTelemetriYasiMs);
        string metin = string.Format(Kultur,
            "Telemetri (UDP {0}, kaynak {10}): {1:F1} Hz, {2:N0} çerçeve, {3} robot, SEQ boşluğu {4:N0}, CRC hatası {5:N0}, son paket {6}" +
            "   |   Otobüs (UDP {7}): {8:N0} çerçeve, son 1 s'de {9} robottan heartbeat",
            Icd.UdpTelemetriPortu, u.TelemetriHz, u.TelemetriSayisi, u.Robotlar.Count, u.SiraBoslugu, u.CrcHatasi, yas,
            Icd.UdpBusPortu, u.BusSayisi, u.CanliRobotSayisi, u.BeklenenKaynak ?? "hepsi");
        if (u.YabanciPaket > 0)
        {
            metin += string.Format(Kultur, "   |   Başka adresten gelen {0:N0} paket yok sayıldı (son: {1})",
                                   u.YabanciPaket, u.SonYabanciKaynak);
        }
        if (u.EstopSayisi > 0)
        {
            metin += string.Format(Kultur, "   |   E-STOP çerçevesi: {0}", u.EstopSayisi);
        }
        if (u.GmacDenetimi)
        {
            metin += string.Format(Kultur, "   |   GMAC hatası {0:N0}", u.GmacHatasi);
            if (u.EtiketsizTelemetri > 0)
            {
                metin += string.Format(Kultur, ", etiketsiz {0:N0}", u.EtiketsizTelemetri);
            }
        }
        if (haritaDurumu.Text != metin)
        {
            haritaDurumu.Text = metin;
        }

        string? uyari = TelemetriUyarisi(u);
        telemetriUyarisi.Visible = uyari is not null;
        if ((uyari is not null) && (telemetriUyarisi.Text != uyari))
        {
            telemetriUyarisi.Text = uyari;
        }
    }

    /// <summary>3 s telemetri gelmezse nedenini tahmin eder.</summary>
    private string? TelemetriUyarisi(UdpAnlik u)
    {
        if (u.Hata is not null)
        {
            return u.Hata + " Başka bir program (ikinci GUI, telemetri_test.py) portu tutuyor olabilir.";
        }
        if ((u.SonTelemetriYasiMs < TelemetriUyariMs) || (Environment.TickCount64 - udpBaslangic < TelemetriUyariMs))
        {
            return null;
        }
        // F7: telemetri geliyor ama son 3 s'de hepsi GMAC denetiminde atildi
        if (u.SonReddedilenYasiMs < TelemetriUyariMs)
        {
            if (!u.GmacOturumu)
            {
                return "Telemetri geliyor ama doğrulanamıyor: GMAC anahtarı Modbus oturumundan (SESSION_ID) türetilir. " +
                       "Karta bağlanın; doğrulanmamış telemetri gösterilmez.";
            }
            return string.Format(Kultur,
                "Telemetri geliyor ama GMAC doğrulaması tutmuyor ({0:N0} hatalı, {1:N0} etiketsiz çerçeve atıldı): " +
                "PSK farklı (secrets.h), kart F7 öncesi yazılımda ya da çerçeveler değiştiriliyor.",
                u.GmacHatasi, u.EtiketsizTelemetri);
        }
        if (u.SonYabanciYasiMs < TelemetriUyariMs)
        {
            string ek = u.SonYabanciKaynak == "127.0.0.1"
                ? " Bu bilgisayarda açık bir modbus_sim olabilir; onu izlemek için Kart IP'yi 127.0.0.1 yapın."
                : string.Empty;
            return $"Telemetri gelmiyor: yalnızca {u.BeklenenKaynak} adresinden kabul ediliyor, " +
                   $"{u.SonYabanciKaynak} adresinden gelen paketler yok sayılıyor.{ek}";
        }
        if (son?.Coiller is { } c && !c[Icd.CoilTelemetryEnable])
        {
            return "Telemetri gelmiyor: TELEMETRY_ENABLE (coil 1) kapalı. Ayarlar sekmesinden açın.";
        }
        if (son?.Durum == BaglantiDurumu.Bagli)
        {
            return "3 s'dir telemetri gelmiyor ama Modbus bağlı: büyük olasılıkla Windows güvenlik duvarı UDP'yi düşürüyor.\n" +
                   "Yönetici PowerShell'de (arayüz adı: Get-NetIPAddress -IPAddress 192.168.10.1):\n" +
                   "  Set-NetConnectionProfile -InterfaceAlias \"Ethernet 2\" -NetworkCategory Private\n" +
                   "  New-NetFirewallRule -DisplayName \"HANGAR-3 UDP 5001-5003\" -Direction Inbound -Protocol UDP " +
                   "-LocalPort 5001-5003 -Action Allow -Profile Private";
        }
        return "Telemetri gelmiyor: kart açık mı, kablo takılı mı? (Modbus bağlantısı da yok.)";
    }

    private void AyarlariDoldur(IReadOnlyList<ushort>? h)
    {
        if (h is null)
        {
            return;
        }
        telemKutusu.Value = Math.Clamp((int)h[Icd.HrTelemPeriodMs], Icd.TelemPeriyotAsgari, Icd.TelemPeriyotAzami);
        logKutusu.SelectedIndex = h[Icd.HrLogLevel] < logKutusu.Items.Count ? h[Icd.HrLogLevel] : -1;
        tohumKutusu.Text = $"{Cozucu.U32(h[Icd.HrRngSeed], h[Icd.HrRngSeed + 1]):X8}";
    }

    private void RobotHucresi(object? sender, DataGridViewCellValueEventArgs e)
    {
        if ((e.RowIndex < 0) || (e.RowIndex >= robotlar.Count))
        {
            return;
        }
        RobotKaydi r = robotlar[e.RowIndex];
        e.Value = e.ColumnIndex switch
        {
            0 => $"0x{r.Id:X2}",
            1 => Adlar.Tip(r.Tip),
            2 => Adlar.Depo(r.Depo),
            3 => Adlar.Durum(r.Durum),
            4 => Adlar.Yetenekler(r.Yetenekler),
            5 => Adlar.Yetenekler(r.EtkinYetenekler),
            6 => r.XMm.ToString("N0", Kultur),
            7 => r.YMm.ToString("N0", Kultur),
            8 => r.ZMm.ToString("N0", Kultur),
            9 => $"%{r.BataryaYuzde}",
            10 => r.ArizaKodu == 0 ? "-" : $"0x{r.ArizaKodu:X2}",
            11 => r.IsKimligi == 0 ? "-" : r.IsKimligi.ToString(Kultur),
            12 => r.IsDonemi.ToString(Kultur),
            13 => r.HbYasiMs.ToString(Kultur),
            14 => r.Urun == 0 ? "-" : $"#{r.Urun}",
            15 => Adlar.Hucre(r.Hedef),
            _ => null,
        };
    }

    private void RobotSatirRengi(object? sender, DataGridViewCellFormattingEventArgs e)
    {
        if ((e.RowIndex < 0) || (e.RowIndex >= robotlar.Count) || (e.CellStyle is null))
        {
            return;
        }
        RobotKaydi r = robotlar[e.RowIndex];
        int k = r.Id - Icd.DugumRobotIlk;
        bool dispatcherArizali = (k >= 0) && (k < Icd.AzamiRobot) && (((dispatcherArizaliMaske >> k) & 1) != 0);
        if ((r.Durum == RobotDurumu.Fault) || (r.ArizaKodu != 0) || dispatcherArizali)
        {
            e.CellStyle.BackColor = ArizaSatirRengi;
        }
        if ((e.ColumnIndex == 9) && (r.BataryaYuzde < 20))
        {
            e.CellStyle.ForeColor = KirmiziRenk;
        }
    }

    // ------------------------------------------------------------------ yardimcilar

    /// <summary>Telemetri kaynagini IP kutusundaki gecerli IPv4 adrese ayarlar.</summary>
    private void KaynagiUygula()
    {
        if ((udp is null) || !IPAddress.TryParse(ipKutusu.Text.Trim(), out IPAddress? a)
            || (a.AddressFamily != AddressFamily.InterNetwork))
        {
            return;
        }
        if (udp.Anlik().BeklenenKaynak != a.ToString())
        {
            udp.KaynakSec(a);
            logDinleyici?.KaynakSec(a);
            udpBaslangic = Environment.TickCount64;     // uyari icin yeniden 3 s bekle
        }
    }

    private void Yaz(string alan, string deger)
    {
        ListViewItem.ListViewSubItem hucre = sistemSatirlari[alan].SubItems[1];
        if (hucre.Text != deger)
        {
            hucre.Text = deger;
        }
    }

    private static string Bit(IReadOnlyList<bool>? d, int i) => d is null ? "-" : d[i] ? "1" : "0";

    /// <summary>Islem sonucunu durum cubugunda birkac saniye tutar (goruntu ezmesin).</summary>
    private void Bildir(string mesaj)
    {
        islemMesaji = mesaj;
        islemMesajiBitis = Environment.TickCount64 + MesajSuresiMs;
        durumYazisi.Text = mesaj;
    }

    private static string DepoModlari(SistemBilgisi s) =>
        string.Join(", ", s.DepoModlari.Select((m, i) => $"{Adlar.Depo((byte)i)}: {Adlar.Mod(m)}"));

    private static string Sure(uint saniye)
    {
        TimeSpan t = TimeSpan.FromSeconds(saniye);
        return string.Format(Kultur, "{0} g {1:D2}:{2:D2}:{3:D2} ({4:N0} s)",
                             (int)t.TotalDays, t.Hours, t.Minutes, t.Seconds, saniye);
    }

    private static Label Etiket(string metin) =>
        new() { Text = metin, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(8, 6, 4, 4) };

    private static Label Not(string metin) =>
        new() { Text = metin, AutoSize = true, ForeColor = SystemColors.GrayText, Margin = new Padding(8, 8, 8, 4) };

    private static FlowLayoutPanel Dikey() =>
        new() { FlowDirection = FlowDirection.TopDown, AutoSize = true, WrapContents = false, Dock = DockStyle.Fill };

    private static GroupBox Grup(string baslik, Control icerik)
    {
        GroupBox g = new() { Text = baslik, Dock = DockStyle.Fill, AutoSize = true, Padding = new Padding(8) };
        g.Controls.Add(icerik);
        return g;
    }
}
