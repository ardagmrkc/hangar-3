using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// F5 sekmeleri: "Mod ve guvenlik" (E-STOP, depo modlari, CAPS_OVERRIDE),
/// "Fault ve kara kutu" (fault kaydi 400-431, addr2line, BLACKBOX_DUMP,
/// FAULT_INJECT) ve "Log" (UDP 5003, SQLite, SEQ boslugu gostergesi).
/// Komutlar ModbusWorker'a verilir; F7'den beri guvenli posta kutusundan gider.
/// </summary>
internal sealed partial class AnaForm
{
    private static readonly Color BoslukRengi = Color.FromArgb(0xFF, 0xF0, 0xC8);
    private static readonly Color KaraKutuRengi = Color.FromArgb(0xEC, 0xEF, 0xF6);

    private const string FAlanTip = "Fault tipi";
    private const string FAlanGorev = "Görev";
    private const string FAlanYer = "Kaynak satırı (PC)";
    private const string FAlanPc = "PC";
    private const string FAlanLr = "LR (dönüş adresi)";
    private const string FAlanCfsr = "CFSR";
    private const string FAlanHfsr = "HFSR";
    private const string FAlanMmfar = "MMFAR";
    private const string FAlanBfar = "BFAR";
    private const string FAlanXpsr = "xPSR";
    private const string FAlanExc = "EXC_RETURN";
    private const string FAlanTick = "Fault anı (çalışma süresi)";
    private const string FAlanSatir = "ASSERT satırı";
    private const string FAlanWdg = "WDG maskesi (check-in yapmayan)";
    private const string FAlanArdisik = "Ardışık fault / IWDG";
    private const string FAlanReset = "Son reset nedeni";
    private const string FAlanAcilis = "LAST_BOOT_WAS_FAULT (DI 3)";
    private const string FAlanGuvenli = "SAFE mod";
    private const string FAlanHashKart = "BUILD_HASH (kart)";
    private const string FAlanHashElf = "BUILD_HASH (ELF)";

    private GuiAyarlari ayarlar = GuiAyarlari.Varsayilan();
    private LogDinleyici? logDinleyici;
    private long logSurumu = -1;
    private LogAnlik? logAnlik;
    private IReadOnlyList<LogSatiri> logGorunen = [];
    private IReadOnlyList<LogSatiri> karaKutu = [];

    // ---- Mod ve guvenlik
    private readonly Button estopKaldirDugmesi = new() { Text = "E-STOP'u kaldır (ESTOP_RELEASE)", AutoSize = true };
    private readonly Label estopBilgisi = new() { AutoSize = true, Margin = new Padding(8, 4, 8, 4) };
    private readonly Label guvenliModUyarisi = new()
    {
        AutoSize = true,
        Visible = false,
        ForeColor = Color.FromArgb(0xC6, 0x28, 0x28),
        Margin = new Padding(8, 8, 8, 4),
        MaximumSize = new Size(520, 0),
    };
    private readonly Label[] modEtiketleri = new Label[Icd.DepoSayisi];
    private readonly ComboBox[] modKutulari = new ComboBox[Icd.DepoSayisi];
    private readonly Button[] modDugmeleri = new Button[Icd.DepoSayisi];
    private readonly ComboBox robotKutusu = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 230 };
    private readonly List<(CheckBox Kutu, Yetenek Bit)> capsKutulari = [];
    private readonly Button capsUygulaDugmesi = new() { Text = "Maskeyi uygula (CAPS_OVERRIDE)", AutoSize = true };
    private readonly Button capsKaldirDugmesi = new() { Text = "Kısıtlamayı kaldır", AutoSize = true };
    private readonly Label capsDurumu = new() { AutoSize = true, Margin = new Padding(8, 4, 8, 4), MaximumSize = new Size(560, 0) };
    private readonly Label sonKomutEtiketi = new() { AutoSize = true, Margin = new Padding(8, 4, 8, 4) };
    private byte[] robotKimlikleri = [];

    // ---- Fault ve kara kutu
    private readonly ListView faultListesi = new()
    {
        View = View.Details,
        FullRowSelect = true,
        GridLines = true,
        Dock = DockStyle.Fill,
        HeaderStyle = ColumnHeaderStyle.Nonclickable,
    };
    private readonly Dictionary<string, ListViewItem> faultSatirlari = [];
    private readonly TextBox elfKutusu = new() { Width = 420 };
    private readonly TextBox addr2lineKutusu = new() { Width = 420 };
    private readonly Button elfGozatDugmesi = new() { Text = "Gözat…", AutoSize = true };
    private readonly Button addr2lineGozatDugmesi = new() { Text = "Gözat…", AutoSize = true };
    private readonly Button cozDugmesi = new() { Text = "Satırları çöz (addr2line)", AutoSize = true };
    private readonly Label elfDurumu = new() { AutoSize = true, Margin = new Padding(8, 4, 8, 4), MaximumSize = new Size(640, 0) };
    private readonly Label korunanEtiketi = new() { AutoSize = true, Margin = new Padding(8, 4, 8, 4) };
    private readonly Button dokumDugmesi = new() { Text = "Kara kutuyu dök (BLACKBOX_DUMP)", AutoSize = true };
    private readonly Label dokumDurumu = new() { AutoSize = true, Margin = new Padding(8, 4, 8, 4) };
    private readonly CiftTamponluTablo karaKutuTablosu = new();
    private readonly ComboBox enjKutusu = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 330 };
    private readonly Button enjDugmesi = new() { Text = "Enjekte et", AutoSize = true };
    private readonly Label enjNotu = new() { AutoSize = true, ForeColor = SystemColors.GrayText, Margin = new Padding(8, 4, 8, 4), MaximumSize = new Size(560, 0) };
    private FaultKaydi? sonFault;
    private (uint Pc, uint Lr, string Elf, DateTime ElfZamani, string Program)? cozulen;
    private KaynakYeri? pcYeri;
    private KaynakYeri? lrYeri;
    private uint? elfHash;
    private (string Yol, DateTime Zaman, long Boy)? elfHashAnahtari;
    private bool cozuluyor;

    // ---- Log
    private readonly CheckBox sqliteKutusu = new() { Text = "SQLite'a kaydet:", AutoSize = true, Margin = new Padding(8, 6, 2, 4) };
    private readonly TextBox sqliteYoluKutusu = new() { Width = 380 };
    private readonly Button sqliteGozatDugmesi = new() { Text = "Gözat…", AutoSize = true };
    private readonly ComboBox seviyeFiltresi = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 140 };
    private readonly CheckBox posGizleKutusu = new() { Text = "POS kayıtlarını gizle", AutoSize = true, Checked = true, Margin = new Padding(8, 6, 4, 4) };
    private readonly CheckBox kaydirKutusu = new() { Text = "Sona kaydır", AutoSize = true, Checked = true, Margin = new Padding(8, 6, 4, 4) };
    private readonly Button logTemizleDugmesi = new() { Text = "Temizle", AutoSize = true };
    private readonly Label boslukEtiketi = new() { AutoSize = true, Margin = new Padding(8, 6, 8, 2) };
    private readonly Label logDurumu = new() { AutoSize = true, Margin = new Padding(8, 2, 8, 6) };
    private readonly CiftTamponluTablo logTablosu = new();

    // ================================================================ sekmeler

    private TabPage GuvenlikSekmesi()
    {
        estopDugmesi.Font = estopYazisi;
        estopDugmesi.FlatAppearance.BorderColor = Color.DarkRed;
        estopDugmesi.FlatAppearance.BorderSize = 3;
        sistemDurumuEtiketi.Font = buyukYazi;

        FlowLayoutPanel guvenlik = Dikey();
        guvenlik.Controls.AddRange(
        [
            estopDugmesi,
            Etiket("Sistem durumu (SYSTEM_STATE):"),
            sistemDurumuEtiketi,
            estopBilgisi,
            estopKaldirDugmesi,
            Not("E-STOP tek tıkla gider, onay sorulmaz; robotlar aynı anda\n" +
                "durur. Kartta PC13 (mavi buton) da E-STOP kurar.\n" +
                "Kaldırma yalnızca kimliği doğrulanmış güvenli posta kutusundan\n" +
                "gider (F7, AES-GCM). Coil 0'a 0 yazmak E-STOP'u kaldırmaz\n" +
                "(exception 03)."),
            guvenliModUyarisi,
        ]);

        TableLayoutPanel modTablosu = new() { AutoSize = true, ColumnCount = 4, Margin = new Padding(8) };
        for (int d = 0; d < Icd.DepoSayisi; d++)
        {
            int depo = d;
            modEtiketleri[d] = new Label { AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(8, 6, 8, 4) };
            modKutulari[d] = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 110 };
            modKutulari[d].Items.AddRange(["NORMAL", "YANGIN", "SIZINTI", "BAKIM"]);
            modKutulari[d].SelectedIndex = 0;
            modDugmeleri[d] = new Button { Text = "Uygula (MODE_SET)", AutoSize = true };
            modDugmeleri[d].Click += async (_, _) => await ModUygulaAsync(depo);
            modTablosu.Controls.Add(Etiket($"Depo {Adlar.Depo((byte)d)}:"), 0, d);
            modTablosu.Controls.Add(modEtiketleri[d], 1, d);
            modTablosu.Controls.Add(modKutulari[d], 2, d);
            modTablosu.Controls.Add(modDugmeleri[d], 3, d);
        }
        FlowLayoutPanel modlar = Dikey();
        modlar.Controls.AddRange(
        [
            modTablosu,
            Not("NORMAL: tam yetenek.\n" +
                "YANGIN: robotlar ürünü güvenli yere bırakıp çıkışa (GİRİŞ) gider;\n" +
                "    yalnızca MOVE / SCAN / DETECT kalır (taşıma yetenekleri kalkar).\n" +
                "SIZINTI: yalnızca HAZMAT robotlar çalışır, diğerleri güvenli noktada durur.\n" +
                "BAKIM: depoya iş atanmaz, depodaki robotlar durur.\n" +
                "Mod değişikliği Safety görevinden SysEvents ve MODE_SET çerçevesiyle\n" +
                "robotlara ve Dispatcher'a gider; robot etkin yeteneğini 50 ms'de yeniler."),
        ]);

        FlowLayoutPanel kutular = new() { AutoSize = true, MaximumSize = new Size(600, 0), Margin = new Padding(8, 4, 8, 4) };
        foreach (Yetenek y in Enum.GetValues<Yetenek>().Where(y => y != Yetenek.Yok))
        {
            CheckBox k = new() { Text = y.ToString().ToUpperInvariant(), AutoSize = true, Checked = true };
            capsKutulari.Add((k, y));
            kutular.Controls.Add(k);
        }
        FlowLayoutPanel robotSatiri = new() { AutoSize = true, WrapContents = false };
        robotSatiri.Controls.AddRange([Etiket("Robot:"), robotKutusu]);
        FlowLayoutPanel capsDugmeleri = new() { AutoSize = true, WrapContents = false };
        capsDugmeleri.Controls.AddRange([capsUygulaDugmesi, capsKaldirDugmesi]);
        FlowLayoutPanel caps = Dikey();
        caps.Controls.AddRange(
        [
            robotSatiri,
            kutular,
            capsDugmeleri,
            capsDurumu,
            Not("Etkin yetenek = fabrika yetenekleri ∧ kısıtlama maskesi ∧ depo modu.\n" +
                "Tutarsız maske (örnek: MOVE olmadan CARRY, CARRY olmadan HEAVY)\n" +
                "kartta caps_valid ile reddedilir: NACK, CAPS_RED sayacı ve log."),
        ]);

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 3, Padding = new Padding(8) };
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 42));
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 58));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(Grup("Acil durdurma", guvenlik), 0, 0);
        duzen.SetRowSpan(duzen.GetControlFromPosition(0, 0)!, 2);
        duzen.Controls.Add(Grup("Depo modları (DEPOT_MODE 5-7)", modlar), 1, 0);
        duzen.Controls.Add(Grup("Yetenek kısıtlaması (CAPS_OVERRIDE)", caps), 1, 1);
        FlowLayoutPanel komut = Dikey();
        komut.Controls.Add(sonKomutEtiketi);
        duzen.Controls.Add(Grup("Son sistem komutu (posta kutusu, güvenlik bloğu 440-471)", komut), 0, 2);
        duzen.SetColumnSpan(duzen.GetControlFromPosition(0, 2)!, 2);

        estopKaldirDugmesi.Click += EstopKaldirDugmesi_Click;
        capsUygulaDugmesi.Click += async (_, _) => await CapsUygulaAsync(CapsMaskesi());
        capsKaldirDugmesi.Click += async (_, _) => await CapsUygulaAsync(0xFFFF);
        robotKutusu.SelectedIndexChanged += (_, _) => CapsKutulariniDoldur();
        ipucu.SetToolTip(estopKaldirDugmesi,
            "ESTOP 0 komutu (ESTOP_RELEASE), güvenli posta kutusundan (F7):\n" +
            "AES-128-GCM ile mühürlenir, kart sayaçla replay'i reddeder.");

        TabPage sayfa = new("Mod ve güvenlik");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    private TabPage FaultSekmesi()
    {
        faultListesi.Columns.Add("Alan", 250);
        faultListesi.Columns.Add("Değer", 900);
        foreach (string alan in new[]
        {
            FAlanTip, FAlanGorev, FAlanYer, FAlanPc, FAlanLr, FAlanCfsr, FAlanHfsr, FAlanMmfar, FAlanBfar,
            FAlanXpsr, FAlanExc, FAlanTick, FAlanSatir, FAlanWdg, FAlanArdisik, FAlanReset, FAlanAcilis,
            FAlanGuvenli, FAlanHashKart, FAlanHashElf,
        })
        {
            ListViewItem s = new([alan, "-"]);
            faultListesi.Items.Add(s);
            faultSatirlari[alan] = s;
        }

        TableLayoutPanel elf = new() { AutoSize = true, ColumnCount = 3, Margin = new Padding(4) };
        elf.Controls.Add(Etiket("ELF (IAR .out):"), 0, 0);
        elf.Controls.Add(elfKutusu, 1, 0);
        elf.Controls.Add(elfGozatDugmesi, 2, 0);
        elf.Controls.Add(Etiket("addr2line:"), 0, 1);
        elf.Controls.Add(addr2lineKutusu, 1, 1);
        elf.Controls.Add(addr2lineGozatDugmesi, 2, 1);
        elf.Controls.Add(cozDugmesi, 1, 2);
        FlowLayoutPanel elfPaneli = Dikey();
        elfPaneli.Dock = DockStyle.None;
        elfPaneli.Controls.AddRange([elf, elfDurumu]);

        TableLayoutPanel sol = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 2 };
        sol.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        sol.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        sol.Controls.Add(faultListesi, 0, 0);
        sol.Controls.Add(Grup("Kaynak satırı için ELF (kartta çalışan derleme)", elfPaneli), 0, 1);

        KaraKutuTablosunuKur();
        FlowLayoutPanel kkUst = new() { AutoSize = true, WrapContents = true, Dock = DockStyle.Fill };
        kkUst.Controls.AddRange([korunanEtiketi, dokumDugmesi, dokumDurumu]);
        TableLayoutPanel kk = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 2 };
        kk.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        kk.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        kk.Controls.Add(kkUst, 0, 0);
        kk.Controls.Add(karaKutuTablosu, 0, 1);

        for (int i = 1; i < TaniAdlari.Enjeksiyonlar.Length; i++)
        {
            enjKutusu.Items.Add($"{i}: {TaniAdlari.Enjeksiyonlar[i].Ad}");
        }
        enjKutusu.SelectedIndex = 0;
        FlowLayoutPanel enjSatiri = new() { AutoSize = true, WrapContents = false };
        enjSatiri.Controls.AddRange([enjKutusu, enjDugmesi]);
        FlowLayoutPanel enj = Dikey();
        enj.Controls.AddRange([enjSatiri, enjNotu]);

        TableLayoutPanel sag = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 2 };
        sag.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        sag.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        GroupBox kkGrubu = Grup("Kara kutu (önceki çalışmanın son 256 kaydı)", kk);
        kkGrubu.AutoSize = false;
        sag.Controls.Add(kkGrubu, 0, 0);
        sag.Controls.Add(Grup("Fault enjeksiyonu (FAULT_INJECT, yalnızca debug derlemesi)", enj), 0, 1);

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 2, Padding = new Padding(8) };
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 52));
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 48));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(sol, 0, 0);
        duzen.Controls.Add(sag, 1, 0);

        elfGozatDugmesi.Click += (_, _) => DosyaSec(elfKutusu, "ELF (*.out;*.elf)|*.out;*.elf|Tüm dosyalar|*.*");
        addr2lineGozatDugmesi.Click += (_, _) => DosyaSec(addr2lineKutusu, "addr2line|arm-none-eabi-addr2line*|Tüm dosyalar|*.*");
        elfKutusu.Leave += (_, _) => AyarlariKaydet();
        addr2lineKutusu.Leave += (_, _) => AyarlariKaydet();
        cozDugmesi.Click += (_, _) =>
        {
            cozulen = null;
            AyarlariKaydet();
            SatirlariCoz();
        };
        dokumDugmesi.Click += DokumDugmesi_Click;
        enjDugmesi.Click += EnjDugmesi_Click;
        ipucu.SetToolTip(dokumDugmesi,
            "SYS_COMMAND = 1. Kart korunan halkayı UDP 5003'ten REPLAY bayrağıyla\n" +
            "gönderir (40 kayıtta bir çerçeve), sonra halkayı bırakır.");

        TabPage sayfa = new("Fault ve kara kutu");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    private TabPage LogSekmesi()
    {
        seviyeFiltresi.Items.AddRange(["Hepsi", "ERROR", "WARN ve üstü", "INFO ve üstü"]);
        seviyeFiltresi.SelectedIndex = 0;

        FlowLayoutPanel ust = new() { Dock = DockStyle.Fill, AutoSize = true, WrapContents = true };
        ust.Controls.AddRange(
        [
            sqliteKutusu, sqliteYoluKutusu, sqliteGozatDugmesi,
            Etiket("Seviye:"), seviyeFiltresi, posGizleKutusu, kaydirKutusu, logTemizleDugmesi,
        ]);

        LogTablosunuKur();
        boslukEtiketi.Font = new Font(Font, FontStyle.Bold);

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 4, Padding = new Padding(4) };
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(ust, 0, 0);
        duzen.Controls.Add(boslukEtiketi, 0, 1);
        duzen.Controls.Add(logDurumu, 0, 2);
        duzen.Controls.Add(logTablosu, 0, 3);

        sqliteKutusu.CheckedChanged += (_, _) => VeritabaniniUygula();
        sqliteYoluKutusu.Leave += (_, _) => VeritabaniniUygula();
        sqliteGozatDugmesi.Click += SqliteGozatDugmesi_Click;
        seviyeFiltresi.SelectedIndexChanged += (_, _) => LoguYenidenSuz();
        posGizleKutusu.CheckedChanged += (_, _) => LoguYenidenSuz();
        logTemizleDugmesi.Click += (_, _) =>
        {
            logDinleyici?.Temizle();
            logSurumu = -1;
        };
        ipucu.SetToolTip(boslukEtiketi,
            "Canlı kayıtların SEQ'i ardışıktır. Boşluk: kayıp kayıt (kartta LogQueue\n" +
            "doldu → LOG_DROPS arttı, ya da UDP paketi kayboldu). Boşluğun arkasındaki\n" +
            "satır turuncu boyanır; SQLite'ta onceki_kayip > 0.");

        TabPage sayfa = new("Log");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    private static void TabloHazirla(DataGridView t, (string Baslik, int Agirlik, int EnDar)[] sutunlar)
    {
        t.Dock = DockStyle.Fill;
        t.ReadOnly = true;
        t.VirtualMode = true;
        t.AllowUserToAddRows = false;
        t.AllowUserToDeleteRows = false;
        t.AllowUserToResizeRows = false;
        t.RowHeadersVisible = false;
        t.SelectionMode = DataGridViewSelectionMode.FullRowSelect;
        t.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
        t.BackgroundColor = SystemColors.Window;
        foreach ((string baslik, int agirlik, int enDar) in sutunlar)
        {
            t.Columns.Add(new DataGridViewTextBoxColumn
            {
                HeaderText = baslik,
                FillWeight = agirlik,
                MinimumWidth = enDar,
                SortMode = DataGridViewColumnSortMode.NotSortable,
            });
        }
    }

    private void KaraKutuTablosunuKur()
    {
        TabloHazirla(karaKutuTablosu,
            [("Zaman (s)", 60, 60), ("SEQ", 45, 45), ("Kaynak", 75, 70), ("Seviye", 55, 50), ("Olay", 110, 90), ("Açıklama", 330, 150)]);
        karaKutuTablosu.CellValueNeeded += (_, e) => e.Value = LogHucresi(karaKutu, e.RowIndex, e.ColumnIndex + 1);
        karaKutuTablosu.CellFormatting += (_, e) => LogSatirRengi(karaKutu, e);
    }

    private void LogTablosunuKur()
    {
        TabloHazirla(logTablosu,
            [("Alınma", 85, 80), ("Zaman (s)", 70, 65), ("SEQ", 50, 45), ("Kaynak", 80, 70), ("Seviye", 55, 50),
             ("Olay", 120, 90), ("Açıklama", 520, 150)]);
        logTablosu.CellValueNeeded += (_, e) => e.Value = LogHucresi(logGorunen, e.RowIndex, e.ColumnIndex);
        logTablosu.CellFormatting += (_, e) => LogSatirRengi(logGorunen, e);
        logTablosu.CellToolTipTextNeeded += (_, e) =>
        {
            if ((e.RowIndex >= 0) && (e.RowIndex < logGorunen.Count) && (logGorunen[e.RowIndex].OncekiKayip > 0))
            {
                e.ToolTipText = $"Bu kayıttan önce {logGorunen[e.RowIndex].OncekiKayip} kayıt kayıp (SEQ boşluğu)";
            }
        };
    }

    /// <summary>Sutun 0 alinma saati, 1.. kayit alanlari.</summary>
    private static string? LogHucresi(IReadOnlyList<LogSatiri> liste, int satir, int sutun)
    {
        if ((satir < 0) || (satir >= liste.Count))
        {
            return null;
        }
        LogSatiri s = liste[satir];
        LogKaydi k = s.Kayit;
        return sutun switch
        {
            0 => s.Alinma.ToLocalTime().ToString("HH:mm:ss.fff", Kultur),
            1 => (k.TsUs / 1e6).ToString("F3", Kultur),
            2 => k.Seq.ToString(Kultur),
            3 => LogBicim.Kaynak(k.Kaynak),
            4 => LogBicim.Seviye(k.Seviye),
            5 => LogBicim.Olay(k.Olay),
            6 => s.Aciklama,
            _ => null,
        };
    }

    private static void LogSatirRengi(IReadOnlyList<LogSatiri> liste, DataGridViewCellFormattingEventArgs e)
    {
        if ((e.RowIndex < 0) || (e.RowIndex >= liste.Count) || (e.CellStyle is null))
        {
            return;
        }
        LogSatiri s = liste[e.RowIndex];
        if (s.OncekiKayip > 0)
        {
            e.CellStyle.BackColor = BoslukRengi;
        }
        else if (s.Replay)
        {
            e.CellStyle.BackColor = KaraKutuRengi;
        }
        if (s.Kayit.Seviye == LogSeviyesi.Error)
        {
            e.CellStyle.ForeColor = KirmiziRenk;
        }
        else if (s.Kayit.Seviye == LogSeviyesi.Warn)
        {
            e.CellStyle.ForeColor = TuruncuRenk;
        }
    }

    // ================================================================ baslatma

    private void F5Baslat()
    {
        ayarlar = GuiAyarlari.Yukle();
        elfKutusu.Text = ayarlar.ElfYolu;
        addr2lineKutusu.Text = ayarlar.Addr2lineYolu;
        sqliteYoluKutusu.Text = ayarlar.SqliteYolu;

        logDinleyici = new LogDinleyici();
        logDinleyici.Baslat();
        sqliteKutusu.Checked = ayarlar.SqliteAcik;     // CheckedChanged veritabanini acar
        VeritabaniniUygula();
    }

    private void AyarlariKaydet()
    {
        ayarlar = new GuiAyarlari(elfKutusu.Text.Trim(), addr2lineKutusu.Text.Trim(),
                                  sqliteYoluKutusu.Text.Trim(), sqliteKutusu.Checked);
        ayarlar.Kaydet();
    }

    private void VeritabaniniUygula()
    {
        if (logDinleyici is null)
        {
            return;
        }
        string yol = sqliteYoluKutusu.Text.Trim();
        string? acik = logDinleyici.Anlik().VeritabaniYolu;
        string? istenen = sqliteKutusu.Checked && (yol.Length > 0) ? Path.GetFullPath(yol) : null;
        if (!string.Equals(acik, istenen, StringComparison.OrdinalIgnoreCase))
        {
            logDinleyici.VeritabaniAc(istenen);
        }
        AyarlariKaydet();
    }

    private void SqliteGozatDugmesi_Click(object? sender, EventArgs e)
    {
        using SaveFileDialog d = new()
        {
            Filter = "SQLite (*.db)|*.db|Tüm dosyalar|*.*",
            OverwritePrompt = false,
            FileName = Path.GetFileName(sqliteYoluKutusu.Text),
            InitialDirectory = Path.GetDirectoryName(sqliteYoluKutusu.Text) ?? string.Empty,
        };
        if (d.ShowDialog(this) == DialogResult.OK)
        {
            sqliteYoluKutusu.Text = d.FileName;
            VeritabaniniUygula();
        }
    }

    private void DosyaSec(TextBox kutu, string filtre)
    {
        using OpenFileDialog d = new() { Filter = filtre, FileName = kutu.Text };
        if (File.Exists(kutu.Text))
        {
            d.InitialDirectory = Path.GetDirectoryName(kutu.Text);
        }
        if (d.ShowDialog(this) == DialogResult.OK)
        {
            kutu.Text = d.FileName;
            cozulen = null;
            AyarlariKaydet();
            SatirlariCoz();
        }
    }

    // ================================================================ komutlar

    private async Task<string?> SistemKomutuGonder(SistemKomutu k, string ad)
    {
        if (worker is null)
        {
            Bildir($"{ad} gönderilemedi: karta bağlı değil");
            return "karta bağlı değil";
        }
        string? hata = await worker.Calistir(k);
        Bildir(hata is null ? $"{ad}: kart kabul etti." : $"{ad}: {hata}");
        return hata;
    }

    private async void EstopKaldirDugmesi_Click(object? sender, EventArgs e)
    {
        string? hata = await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.EstopKaldir), "ESTOP_RELEASE");
        if (hata is not null)
        {
            MessageBox.Show(this, $"E-STOP kaldırılamadı: {hata}", Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private async Task ModUygulaAsync(int depo)
    {
        int mod = Math.Max(0, modKutulari[depo].SelectedIndex);
        string? hata = await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.Mod, (ushort)depo, (ushort)mod),
                                                $"MODE_SET depo {Adlar.Depo((byte)depo)} = {Adlar.Mod((DepoModu)mod)}");
        if (hata is not null)
        {
            MessageBox.Show(this, $"Mod değiştirilemedi: {hata}", Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private ushort CapsMaskesi() =>
        (ushort)capsKutulari.Where(c => c.Kutu.Checked).Aggregate(0, (m, c) => m | (int)c.Bit);

    private async Task CapsUygulaAsync(ushort maske)
    {
        int i = robotKutusu.SelectedIndex;
        if ((i < 0) || (i >= robotKimlikleri.Length))
        {
            Bildir("Önce bir robot seçin.");
            return;
        }
        byte id = robotKimlikleri[i];
        int k = id - Icd.DugumRobotIlk;
        string? hata = await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.Caps, (ushort)k, maske),
                                                $"CAPS_OVERRIDE 0x{id:X2} = 0x{maske:X4}");
        if (hata is not null)
        {
            MessageBox.Show(this,
                $"Maske uygulanamadı: {hata}\n\nMaske: {Adlar.Yetenekler((Yetenek)maske)} (0x{maske:X4})",
                Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
        else
        {
            CapsKutulariniDoldur();
        }
    }

    private async void DokumDugmesi_Click(object? sender, EventArgs e) =>
        await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.KaraKutu), "BLACKBOX_DUMP");

    private async void EnjDugmesi_Click(object? sender, EventArgs e)
    {
        EnjeksiyonTuru t = (EnjeksiyonTuru)(enjKutusu.SelectedIndex + 1);
        (string ad, string beklenen) = TaniAdlari.Enjeksiyonlar[(int)t];
        if (MessageBox.Show(this,
                $"FAULT_INJECT {(int)t}: {ad}\nBeklenen: {beklenen}\n\n" +
                "Kart büyük olasılıkla resetlenecek. Devam edilsin mi?",
                Text, MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes)
        {
            return;
        }
        string? hata = await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.Enjeksiyon, (ushort)t), $"FAULT_INJECT {ad}");
        if (hata is null)
        {
            return;
        }
        if (hata.StartsWith(ModbusWorker.GonderilemediOneki, StringComparison.Ordinal))
        {
            // Yazma karta ulasmis olabilir: takilma turleri (ozellikle 8, mesgul
            // dongu) Modbus gorevini de durdurur, cevap gelmeden kart resetlenir.
            MessageBox.Show(this,
                $"Kart cevap vermedi ve bağlantı koptu ({hata}).\n\n" +
                "Komut büyük olasılıkla uygulandı: takılma türleri Modbus'ı da durdurur, ardından kart " +
                "resetlenir. Tekrar basmayın; GUI yeniden bağlanınca kayıt bu sekmede görünür. İkinci bir " +
                "enjeksiyon yeni açılışta ikinci fault sayılır (üçüncüde SAFE).",
                Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        MessageBox.Show(this, $"Enjeksiyon gönderilemedi: {hata}\n(Release derlemesinde FAULT_INJECT kapalıdır: exception 03.)",
                        Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
    }

    // ================================================================ goruntu

    private void F5Goster(Anlik? a)
    {
        GuvenlikOzeti? g = TaniCozucu.Guvenlik(a?.GuvenlikBlogu);
        SistemBilgisi? s = a?.Sistem;
        bool bagli = a?.Durum == BaglantiDurumu.Bagli;

        // ---- Mod ve guvenlik
        Metin(estopBilgisi, g is null ? "E-STOP kaynağı: -"
            : $"E-STOP kaynağı: {TaniAdlari.Estop(g.EstopKaynak)}, bu açılışta {g.EstopSayisi} kez kuruldu");
        estopKaldirDugmesi.Enabled = bagli && (s?.Durum == SistemDurumu.Estop);
        guvenliModUyarisi.Visible = g?.GuvenliMod == true;
        if (g?.GuvenliMod == true)
        {
            guvenliModUyarisi.Text =
                $"SAFE MOD: kart art arda {g.Ardisik} fault / IWDG resetinden sonra açıldı. Robot ve " +
                "Dispatcher görevleri başlatılmadı. Nedeni \"Fault ve kara kutu\" sekmesinde; " +
                "düzeltip kartı resetleyin (60 s sorunsuz çalışma sayacı sıfırlar).";
        }
        for (int d = 0; d < Icd.DepoSayisi; d++)
        {
            Metin(modEtiketleri[d], s is null ? "-" : Adlar.Mod(s.DepoModlari[d]));
            modEtiketleri[d].ForeColor = (s is null) || (s.DepoModlari[d] == DepoModu.Normal) ? SystemColors.ControlText : KirmiziRenk;
            modDugmeleri[d].Enabled = bagli;
        }
        RobotKutusunuGuncelle(a?.Robotlar ?? []);
        capsUygulaDugmesi.Enabled = bagli;
        capsKaldirDugmesi.Enabled = bagli;
        Metin(capsDurumu, CapsDurumMetni(a, g));
        Metin(sonKomutEtiketi, g is null ? "-"
            : $"{TaniAdlari.Komut(g.SonKomut)} → {TaniAdlari.Sonuc(g.SonSonuc)}   |   işlenen komut {g.KomutSayaci}, " +
              $"reddedilen CAPS_OVERRIDE {g.CapsRed}");

        // ---- Fault ve kara kutu
        FaultuGoster(a, g);
        Metin(korunanEtiketi, g is null ? "Korunan kayıt: -"
            : g.KorunanKayit > 0 ? $"Korunan kayıt: {g.KorunanKayit} (döküm bekliyor)" : "Korunan kayıt yok");
        dokumDugmesi.Enabled = bagli;
        enjDugmesi.Enabled = bagli && (g?.EnjeksiyonAcik == true);
        int secili = enjKutusu.SelectedIndex + 1;
        Metin(enjNotu, (g?.EnjeksiyonAcik == true)
            ? $"Beklenen: {TaniAdlari.Enjeksiyonlar[secili].Beklenen}. Resetten sonra kayıt bu sekmede, " +
              "olaylar kara kutuda görünür (IWDG için HNG_IWDG_ENABLE=1 derlemesi gerekir)."
            : (g?.GuvenliMod == true)
                ? "SAFE modda kapalı: Dispatcher ve robotlar çalışmadığı için enjeksiyon uygulanamaz. " +
                  "Kartın RESET düğmesine basın (sayaç sıfırlanır)."
                : "Bu derlemede kapalı (Release ya da HNG_FAULT_INJECT=0): kart komutu reddeder.");
    }

    private string CapsDurumMetni(Anlik? a, GuvenlikOzeti? g)
    {
        int i = robotKutusu.SelectedIndex;
        if ((a is null) || (i < 0) || (i >= robotKimlikleri.Length))
        {
            return "-";
        }
        byte id = robotKimlikleri[i];
        RobotKaydi? r = a.Robotlar.FirstOrDefault(x => x.Id == id);
        Yetenek kisit = g?.CapsOverride[id - Icd.DugumRobotIlk] ?? (Yetenek)0xFFFF;
        return r is null ? "-"
            : $"Fabrika: {Adlar.Yetenekler(r.Yetenekler)}\n" +
              $"Kısıtlama: {((ushort)kisit == 0xFFFF ? "yok (0xFFFF)" : $"{Adlar.Yetenekler(kisit)} (0x{(ushort)kisit:X4})")}\n" +
              $"Etkin: {Adlar.Yetenekler(r.EtkinYetenekler)}  (depo {Adlar.Depo(r.Depo)}: {(son?.Sistem is { } s ? Adlar.Mod(s.DepoModlari[Math.Min((int)r.Depo, Icd.DepoSayisi - 1)]) : "-")})";
    }

    private void RobotKutusunuGuncelle(IReadOnlyList<RobotKaydi> robotlar)
    {
        byte[] yeni = [.. robotlar.Select(r => r.Id)];
        if (yeni.SequenceEqual(robotKimlikleri))
        {
            return;
        }
        byte? secili = (robotKutusu.SelectedIndex >= 0) && (robotKutusu.SelectedIndex < robotKimlikleri.Length)
            ? robotKimlikleri[robotKutusu.SelectedIndex] : null;
        robotKimlikleri = yeni;
        robotKutusu.BeginUpdate();
        robotKutusu.Items.Clear();
        foreach (RobotKaydi r in robotlar)
        {
            robotKutusu.Items.Add($"0x{r.Id:X2}  {Adlar.Tip(r.Tip)}  (depo {Adlar.Depo(r.Depo)})");
        }
        int i = secili is null ? 0 : Array.IndexOf(robotKimlikleri, secili.Value);
        robotKutusu.SelectedIndex = robotKutusu.Items.Count == 0 ? -1 : Math.Max(0, i);
        robotKutusu.EndUpdate();
    }

    /// <summary>Secili robotun karttaki kisitlama maskesini kutulara yazar (yalnizca secim degisince / uygulayinca).</summary>
    private void CapsKutulariniDoldur()
    {
        int i = robotKutusu.SelectedIndex;
        GuvenlikOzeti? g = TaniCozucu.Guvenlik(son?.GuvenlikBlogu);
        if ((i < 0) || (i >= robotKimlikleri.Length) || (g is null))
        {
            return;
        }
        Yetenek kisit = g.CapsOverride[robotKimlikleri[i] - Icd.DugumRobotIlk];
        foreach ((CheckBox kutu, Yetenek bit) in capsKutulari)
        {
            kutu.Checked = (kisit & bit) != 0;
        }
    }

    private void FaultuGoster(Anlik? a, GuvenlikOzeti? g)
    {
        FaultKaydi? f = TaniCozucu.Fault(a?.ArizaKaydi);
        SistemBilgisi? s = a?.Sistem;
        sonFault = f;
        string H(uint v) => string.Format(Kultur, "0x{0:X8}", v);

        FYaz(FAlanTip, f is null ? (a?.ArizaKaydi is null ? "-" : "kayıt yok (son açılış temiz)")
            : $"{TaniAdlari.Fault(f.Tip)}: {TaniAdlari.FaultAciklama(f.Tip)}");
        FYaz(FAlanGorev, f?.Gorev ?? "-");
        FYaz(FAlanYer, f is null ? "-" : pcYeri is not null ? pcYeri.Kisa
            : f.Pc == 0 ? "(PC yok: bu tipte adres kaydedilmez)" : "ELF seçip \"Satırları çöz\"e basın");
        FYaz(FAlanPc, f is null ? "-" : H(f.Pc));
        FYaz(FAlanLr, f is null ? "-" : H(f.Lr) + (lrYeri is not null ? $"  → {lrYeri.Kisa}" : string.Empty));
        FYaz(FAlanCfsr, f is null ? "-" : $"{H(f.Cfsr)}  {CfsrMetni(f.Cfsr)}");
        FYaz(FAlanHfsr, f is null ? "-" : $"{H(f.Hfsr)}  {TaniCozucu.Hfsr(f.Hfsr)}");
        FYaz(FAlanMmfar, f is null ? "-" : H(f.Mmfar) + (TaniCozucu.MmfarGecerli(f.Cfsr) ? " (geçerli)" : " (geçersiz)"));
        FYaz(FAlanBfar, f is null ? "-" : H(f.Bfar) + (TaniCozucu.BfarGecerli(f.Cfsr) ? " (geçerli)" : " (geçersiz)"));
        FYaz(FAlanXpsr, f is null ? "-" : H(f.Xpsr) + ((f.Xpsr & 0x1FF) != 0 ? $" (istisna {f.Xpsr & 0x1FF})" : " (görev)"));
        FYaz(FAlanExc, f is null ? "-" : TaniCozucu.ExcReturn(f.ExcReturn));
        FYaz(FAlanTick, f is null ? "-" : string.Format(Kultur, "{0:N3} s", f.TickMs / 1000.0));
        FYaz(FAlanSatir, (f?.Tip == FaultTipi.Assert) ? f.Satir.ToString(Kultur) : "-");
        FYaz(FAlanWdg, f is null ? "-" : $"{H(f.WdgMaske)}  {TaniAdlari.WdgMaskesi(f.WdgMaske)}");
        FYaz(FAlanArdisik, g is null ? "-" : g.Ardisik.ToString(Kultur) + " (3 olunca SAFE mod)");
        FYaz(FAlanReset, s is null ? "-" : Adlar.Reset(s.SonReset));
        FYaz(FAlanAcilis, Bit(a?.DiscreteGirisler, Icd.DiLastBootWasFault));
        FYaz(FAlanGuvenli, g is null ? "-" : g.GuvenliMod ? "EVET" : "hayır");
        FYaz(FAlanHashKart, s is null ? "-" : $"{s.SurumOzeti:X8}");
        FYaz(FAlanHashElf, HashMetni(s));

        if (f is not null)
        {
            SatirlariCoz();
        }
    }

    private static string CfsrMetni(uint cfsr)
    {
        IReadOnlyList<(string Ad, string Aciklama)> b = TaniCozucu.CfsrAyrinti(cfsr);
        return b.Count == 0 ? "-" : string.Join("; ", b.Select(x => $"{x.Ad} ({x.Aciklama})"));
    }

    private string HashMetni(SistemBilgisi? s)
    {
        string elf = elfKutusu.Text.Trim();
        if ((elf.Length == 0) || !File.Exists(elf))
        {
            return "ELF seçilmedi";
        }
        // Yol ayni kalsa da ELF yeniden derlenmis olabilir: zaman ve boy da anahtarda.
        FileInfo fi = new(elf);
        (string, DateTime, long) anahtar = (elf, fi.LastWriteTimeUtc, fi.Length);
        if (elfHashAnahtari != anahtar)
        {
            elfHashAnahtari = anahtar;
            try
            {
                elfHash = ElfOkuyucu.SembolDegeri(elf, "hng_build_hash");
            }
            catch (IOException)
            {
                elfHash = null;
            }
        }
        if (elfHash is null)
        {
            return "ELF'te hng_build_hash yok";
        }
        string metin = $"{elfHash:X8}";
        if (s is not null)
        {
            metin += elfHash == s.SurumOzeti ? "  (kartla aynı)" : "  KARTTAKİNDEN FARKLI: satırlar yanlış olabilir";
        }
        return metin;
    }

    /// <summary>addr2line'i arka planda calistirir; ayni (PC, LR, ELF) icin bir kez.</summary>
    private void SatirlariCoz()
    {
        FaultKaydi? f = sonFault;
        string elf = elfKutusu.Text.Trim();
        string program = addr2lineKutusu.Text.Trim();
        if ((f is null) || cozuluyor)
        {
            return;
        }
        (uint pc, uint lr) = Addr2Line.SorguAdresleri(f);
        DateTime elfZamani = File.Exists(elf) ? File.GetLastWriteTimeUtc(elf) : DateTime.MinValue;
        if ((cozulen is { } c) && (c.Pc == pc) && (c.Lr == lr) && (c.Elf == elf) && (c.ElfZamani == elfZamani) &&
            (c.Program == program))
        {
            return;
        }
        cozulen = (pc, lr, elf, elfZamani, program);
        pcYeri = null;
        lrYeri = null;
        if ((pc == 0) && (lr == 0))
        {
            elfDurumu.Text = "Bu fault tipinde adres yok (STACK_OVF / IWDG): görev adına ve WDG maskesine bakın.";
            return;
        }
        if (!File.Exists(elf) || !File.Exists(program))
        {
            elfDurumu.Text = !File.Exists(elf) ? "ELF dosyası bulunamadı." : "addr2line bulunamadı (STM32CubeCLT kurulu mu?).";
            return;
        }

        cozuluyor = true;
        elfDurumu.Text = "addr2line çalışıyor…";
        List<uint> adresler = [];
        if (pc != 0)
        {
            adresler.Add(pc);
        }
        if (lr != 0)
        {
            adresler.Add(lr);
        }
        _ = Task.Run(() => Addr2Line.Coz(program, elf, adresler)).ContinueWith(t =>
        {
            cozuluyor = false;
            if (t.IsFaulted)
            {
                Exception e = t.Exception!.GetBaseException();
                elfDurumu.Text = $"addr2line hatası: {e.Message}";
                return;
            }
            IReadOnlyList<KaynakYeri> y = t.Result;
            pcYeri = pc != 0 ? y[0] : null;
            lrYeri = lr != 0 ? y[^1] : null;
            elfDurumu.Text = (pcYeri ?? lrYeri) is { } k && k.Dosya.Length > 0
                ? $"{GoreliYol(k.Dosya)}:{(k.Satir > 0 ? k.Satir.ToString(Kultur) : "?")}"
                : "addr2line adresi tanımadı: ELF kartta çalışan derleme mi?";
            FaultuGoster(son, TaniCozucu.Guvenlik(son?.GuvenlikBlogu));
        }, TaskScheduler.FromCurrentSynchronizationContext());
    }

    /// <summary>"C:\...\firmware\App\diag/enjeksiyon.c" -> "firmware/App/diag/enjeksiyon.c".</summary>
    private static string GoreliYol(string yol)
    {
        string y = yol.Replace('\\', '/');
        int i = y.IndexOf("/firmware/", StringComparison.OrdinalIgnoreCase);
        return i >= 0 ? y[(i + 1)..] : y;
    }

    /// <summary>Metni yalnizca degistiyse yazar: AutoSize etiketler her turda (1 Hz)
    /// gereksiz yere yeniden yerlesip titremesin.</summary>
    private static void Metin(Control c, string metin)
    {
        if (c.Text != metin)
        {
            c.Text = metin;
        }
    }

    private void FYaz(string alan, string deger)
    {
        ListViewItem.ListViewSubItem hucre = faultSatirlari[alan].SubItems[1];
        if (hucre.Text != deger)
        {
            hucre.Text = deger;
        }
    }

    // ---- Log (10 Hz, harita zamanlayicisindan)

    private void LoguGoster()
    {
        if (logDinleyici is null)
        {
            return;
        }
        LogAnlik? l = logDinleyici.DegistiyseAnlik(logSurumu);
        if (l is not null)
        {
            logSurumu = l.Surum;
            logAnlik = l;
            LoguYenidenSuz();
            karaKutu = l.KaraKutu;
            if (karaKutuTablosu.RowCount != karaKutu.Count)
            {
                karaKutuTablosu.RowCount = karaKutu.Count;
            }
            karaKutuTablosu.Invalidate();
        }
        LogDurumunuYaz();
    }

    private void LoguYenidenSuz()
    {
        LogAnlik? l = logAnlik;
        if (l is null)
        {
            return;
        }
        int seviye = seviyeFiltresi.SelectedIndex switch
        {
            1 => (int)LogSeviyesi.Error,
            2 => (int)LogSeviyesi.Warn,
            3 => (int)LogSeviyesi.Info,
            _ => int.MaxValue,
        };
        bool posGizle = posGizleKutusu.Checked;
        logGorunen = [.. l.Canli.Where(s => ((int)s.Kayit.Seviye <= seviye) && !(posGizle && (s.Kayit.Olay == OlayKodu.Pos)))];
        logTablosu.RowCount = logGorunen.Count;
        logTablosu.Invalidate();
        if (kaydirKutusu.Checked && (logGorunen.Count > 0))
        {
            logTablosu.FirstDisplayedScrollingRowIndex = logGorunen.Count - 1;
        }
    }

    private void LogDurumunuYaz()
    {
        LogAnlik? l = logAnlik ?? logDinleyici?.Anlik();
        if (l is null)
        {
            return;
        }
        GuvenlikOzeti? g = TaniCozucu.Guvenlik(son?.GuvenlikBlogu);
        string bosluk;
        Color renk;
        if (l.KayipKayit == 0)
        {
            bosluk = l.KayitSayisi == 0 ? "SEQ: henüz kayıt yok" : "SEQ boşluğu yok: kayıp kayıt 0";
            renk = YesilRenk;
        }
        else
        {
            bosluk = string.Format(Kultur, "SEQ BOŞLUĞU: {0:N0} kayıt kayıp ({1} boşluk), son: {2}",
                                   l.KayipKayit, l.BoslukSayisi, l.SonBosluk);
            renk = KirmiziRenk;
        }
        if (g is not null)
        {
            bosluk += string.Format(Kultur, "   |   kart LOG_DROPS {0:N0}", g.LogDrops);
        }
        if (boslukEtiketi.Text != bosluk)
        {
            boslukEtiketi.Text = bosluk;
            boslukEtiketi.ForeColor = renk;
        }

        string yas = double.IsPositiveInfinity(l.SonCerceveYasiMs) ? "hiç gelmedi"
            : string.Format(Kultur, "{0:N0} ms önce", l.SonCerceveYasiMs);
        string vt = l.VeritabaniHatasi is not null ? $"SQLite HATASI: {l.VeritabaniHatasi}"
            : l.VeritabaniYolu is not null ? string.Format(Kultur, "SQLite: {0:N0} kayıt yazıldı ({1})", l.VeritabaniKayit, l.VeritabaniYolu)
            : "SQLite kapalı";
        string metin = string.Format(Kultur,
            "UDP {0}: {1:N0} çerçeve, {2:N0} canlı kayıt (son çerçeve {3}), CRC hatası {4:N0}/{5:N0}, " +
            "kart yeniden başlama {6}   |   {7}",
            Icd.UdpLogPortu, l.CerceveSayisi, l.KayitSayisi, yas, l.CrcHatasi, l.KayitCrcHatasi, l.OturumYenilenmesi, vt);
        if (l.Hata is not null)
        {
            metin = l.Hata + " (başka bir GUI açık olabilir)   |   " + metin;
        }
        string? uyari = LogGelmiyorUyarisi(l, g);
        if (uyari is not null)
        {
            metin = uyari + "\n" + metin;
        }
        if (logDurumu.Text != metin)
        {
            logDurumu.Text = metin;
            logDurumu.ForeColor = uyari is null ? SystemColors.ControlText : KirmiziRenk;
        }

        string dokum = l.DokumSuruyor ? $"Döküm sürüyor: {l.KaraKutu.Count} kayıt"
            : l.DokumTamam ? $"Döküm tamam: {l.KaraKutu.Count} kayıt alındı"
            : "Döküm alınmadı";
        if (dokumDurumu.Text != dokum)
        {
            dokumDurumu.Text = dokum;
        }
    }

    /// <summary>
    /// Hic log cercevesi gelmediyse nedenini soyler (kart sessizken cerceve
    /// gondermez; bu yuzden yalnizca 'hic gelmedi' durumuna bakilir): kartin kendi sayaci
    /// (LOG_CERCEVE, 454) artiyor ama PC'ye ulasmiyorsa neredeyse her zaman
    /// Windows guvenlik duvaridir (ag profili Ortak, ya da uygulamaya ilk
    /// acilista "Iptal" denip olusan engelleme kurali).
    /// </summary>
    private string? LogGelmiyorUyarisi(LogAnlik l, GuvenlikOzeti? g)
    {
        if ((son?.Durum != BaglantiDurumu.Bagli) || (l.CerceveSayisi > 0))
        {
            return null;
        }
        if (son.Coiller is { } c && !c[Icd.CoilLogStreamEnable])
        {
            return "Log gelmiyor: LOG_STREAM_ENABLE (coil 2) kapalı.";
        }
        if (g is null || g.LogCerceve == 0)
        {
            return null;
        }
        return string.Format(Kultur,
            "Log gelmiyor: kart {0:N0} çerçeve gönderdi ama UDP {1}'e hiçbiri ulaşmadı. Büyük olasılıkla Windows " +
            "güvenlik duvarı: ağ profili Ortak olabilir (yönetici PowerShell: Set-NetConnectionProfile -InterfaceAlias " +
            "\"Ethernet 2\" -NetworkCategory Private) ya da Hangar.Gui için bir engelleme kuralı var (README, \"PC kurulumu\").",
            g.LogCerceve, Icd.UdpLogPortu);
    }

    private void F5Kapat()
    {
        AyarlariKaydet();
        logDinleyici?.Dispose();
        logDinleyici = null;
    }
}
