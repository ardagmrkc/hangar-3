using System.Globalization;
using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// F6 sekmesi "Ariza devri": robot arizasi enjeksiyonu (sistem komutu 6,
/// ROBOT_ARIZA), ariza devri blogu (1600-1631) sayaclari ve robot basina
/// Dispatcher'in gorusu. Dokuman HNG-F-06: devir 500 ms veya daha kisa, her is
/// tam bir kez biter. F6 onarim: COMM / TAKILI kendini toparlar, MOTOR /
/// BATARYA'yi (ve kalici arizayi) hatti dinleyen servis robotu onarir.
/// </summary>
internal sealed partial class AnaForm
{
    private const int DevirAzamiMs = 500;

    private readonly ComboBox arizaRobotKutusu = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 230 };
    private readonly ComboBox arizaTuruKutusu = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 330 };
    private readonly Button arizaUygulaDugmesi = new() { Text = "Arızayı uygula (ROBOT_ARIZA)", AutoSize = true };
    private readonly Button onarDugmesi = new() { Text = "Onar", AutoSize = true };
    private readonly CheckBox kaliciKutusu = new()
    {
        Text = "Kalıcı (kendini toparlayamaz, servis robotu gerekir)",
        AutoSize = true,
    };
    private readonly Label arizaNotu = new()
    {
        AutoSize = true,
        ForeColor = SystemColors.GrayText,
        Margin = new Padding(8, 4, 8, 4),
        MaximumSize = new Size(560, 0),
    };
    private readonly ListView devirSayaclari = new()
    {
        View = View.Details,
        FullRowSelect = true,
        GridLines = true,
        Dock = DockStyle.Fill,
        HeaderStyle = ColumnHeaderStyle.Nonclickable,
    };
    private readonly ListView arizaRobotListesi = new()
    {
        View = View.Details,
        FullRowSelect = true,
        GridLines = true,
        Dock = DockStyle.Fill,
        HeaderStyle = ColumnHeaderStyle.Nonclickable,
    };
    private readonly Dictionary<string, ListViewItem> devirSatirlari = [];
    private byte[] arizaRobotKimlikleri = [];
    private ushort dispatcherArizaliMaske;

    private static readonly (string Ad, string Aciklama)[] DevirAlanlari =
    [
        ("Tespit edilen arıza", "heartbeat, robot raporu ya da kira (1600)"),
        ("Kirası dolan iş", "TAKILI robot: 1000 ms PROGRESS yok (1601)"),
        ("Devir (yeni robota atanan)", "FAILOVER logu (1602)"),
        ("Kurtarma (RESCUE)", "ürün arızalı robotun üstündeydi (1603)"),
        ("Devirde tamam sayılan", "ürün zaten hedefteydi: tam bir kez (1604)"),
        ("Devirde başarısız", "aynı iş 3. kez: FAILED, sonuç DEVİR (1605)"),
        ("Geri dönen robot", "onarılıp yeniden aday (1606)"),
        ("Son devir süresi", "tespitten yeni atamaya (1607)"),
        ("En uzun devir süresi", "doküman: ≤ 500 ms, uygun boş robot varsa (1608)"),
        ("Eski dönemli yazma (STALE)", "zombi robotun reddedilen yazması (1610)"),
        ("Kendini toparlayan robot", "İLETİŞİM 5 s, TAKILI 3 s sonra (1612)"),
        ("Servis üstlenme", "servis robotu talebi üstlendi (1613)"),
        ("Servis onarımı", "servis robotu onardı (1614)"),
        ("En uzun servis süresi", "talepten onarıma (1615)"),
    ];

    // ================================================================ sekme

    private TabPage DevirSekmesi()
    {
        for (int i = 1; i < TaniAdlari.Arizalar.Length; i++)
        {
            arizaTuruKutusu.Items.Add($"{i}: {TaniAdlari.Arizalar[i].Ad}: {TaniAdlari.Arizalar[i].Aciklama}");
        }
        arizaTuruKutusu.SelectedIndex = (int)ArizaKodu.Comm - 1;

        FlowLayoutPanel robotSatiri = new() { AutoSize = true, WrapContents = false };
        robotSatiri.Controls.AddRange([Etiket("Robot:"), arizaRobotKutusu]);
        FlowLayoutPanel turSatiri = new() { AutoSize = true, WrapContents = false };
        turSatiri.Controls.AddRange([Etiket("Arıza:"), arizaTuruKutusu]);
        FlowLayoutPanel dugmeler = new() { AutoSize = true, WrapContents = false };
        dugmeler.Controls.AddRange([arizaUygulaDugmesi, onarDugmesi, kaliciKutusu]);
        FlowLayoutPanel enjeksiyon = Dikey();
        enjeksiyon.Controls.AddRange(
        [
            robotSatiri,
            turSatiri,
            dugmeler,
            arizaNotu,
            Not("Dispatcher her 50 ms'lik turda denetler: heartbeat 300 ms gelmezse (İLETİŞİM),\n" +
                "robot FAULT bildirirse (MOTOR, BATARYA) ya da işin kirası dolarsa (TAKILI).\n" +
                "Arızalı robotun işi sahipsiz kalır, dönemi artar ve ilk uygun robota atanır.\n" +
                "Ürün arızalı robotun üstündeyse iş RESCUE olur: başka robot ürünü oradan alıp\n" +
                "işin hedefine götürür. Onarılan robot eski dönemle yazınca reddedilir (STALE),\n" +
                "ürünü bulunduğu hücreye bırakır ve yeniden aday olur.\n" +
                "Onarım: İLETİŞİM ve TAKILI kendini toparlar. MOTOR ve BATARYA'yı (ve kalıcı\n" +
                "arızayı) ortak hattı dinleyen 3 servis robotundan en yakını gelip onarır."),
        ]);

        devirSayaclari.Columns.Add("Sayaç", 210);
        devirSayaclari.Columns.Add("Değer", 90, HorizontalAlignment.Right);
        devirSayaclari.Columns.Add("Açıklama", 300);
        foreach ((string ad, string aciklama) in DevirAlanlari)
        {
            ListViewItem satir = new([ad, "-", aciklama]) { UseItemStyleForSubItems = false };
            devirSayaclari.Items.Add(satir);
            devirSatirlari[ad] = satir;
        }

        foreach ((string baslik, int genislik) in new[]
                 {
                     ("Robot", 60), ("Tip", 90), ("Durum", 90), ("Dispatcher", 95), ("Tespit", 130),
                     ("Arıza", 90), ("İş", 50), ("Dönem", 60), ("HB yaşı (ms)", 95), ("Ürün", 55),
                 })
        {
            arizaRobotListesi.Columns.Add(baslik, genislik,
                                          genislik <= 60 || baslik.StartsWith("HB", StringComparison.Ordinal)
                                              ? HorizontalAlignment.Right : HorizontalAlignment.Left);
        }

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 2, Padding = new Padding(8) };
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 45));
        duzen.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 55));
        duzen.RowStyles.Add(new RowStyle(SizeType.Absolute, LogicalToDeviceUnits(330)));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(Grup("Robot arızası (sistem komutu 6, yalnızca debug derlemesi / simülatör)", enjeksiyon), 0, 0);
        duzen.Controls.Add(Grup("Arıza devri (input 1600-1631)", devirSayaclari), 1, 0);
        duzen.Controls.Add(Grup("Robotlar: kendi durumu ve Dispatcher'ın görüşü", arizaRobotListesi), 0, 1);
        duzen.SetColumnSpan(duzen.GetControlFromPosition(0, 1)!, 2);

        arizaUygulaDugmesi.Click += async (_, _) =>
            await RobotArizaAsync((ArizaKodu)(arizaTuruKutusu.SelectedIndex + 1), kaliciKutusu.Checked);
        onarDugmesi.Click += async (_, _) => await RobotArizaAsync(ArizaKodu.Yok, false);
        arizaTuruKutusu.SelectedIndexChanged += (_, _) => F6Goster(son);

        TabPage sayfa = new("Arıza devri");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    // ================================================================ komut

    private async Task RobotArizaAsync(ArizaKodu kod, bool kalici)
    {
        int i = arizaRobotKutusu.SelectedIndex;
        if ((i < 0) || (i >= arizaRobotKimlikleri.Length))
        {
            return;
        }
        byte id = arizaRobotKimlikleri[i];
        int k = id - Icd.DugumRobotIlk;
        string ad = kod == ArizaKodu.Yok ? $"ROBOT_ARIZA 0x{id:X2} onar"
            : $"ROBOT_ARIZA 0x{id:X2} {TaniAdlari.Ariza(kod)}{(kalici ? " (kalıcı)" : "")}";
        ushort arg2 = (ushort)((int)kod | ((kalici && (kod != ArizaKodu.Yok)) ? Icd.ArizaKalici : 0));
        string? hata = await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.RobotAriza, (ushort)k, arg2), ad);
        if ((hata is not null) && !hata.StartsWith(ModbusWorker.GonderilemediOneki, StringComparison.Ordinal))
        {
            MessageBox.Show(this,
                $"{ad} uygulanamadı: {hata}\n(Release derlemesinde robot arızası kapalıdır: exception 03.)",
                Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    // ================================================================ goruntu

    private void F6Goster(Anlik? a)
    {
        DevirOzeti? d = TaniCozucu.Devir(a?.DevirBlogu);
        bool bagli = a?.Durum == BaglantiDurumu.Bagli;
        dispatcherArizaliMaske = d?.ArizaliMaske ?? 0;

        ArizaRobotKutusunuGuncelle(a?.Robotlar ?? []);
        bool acik = bagli && (d?.ArizaIzinli == true) && (arizaRobotKutusu.SelectedIndex >= 0);
        arizaUygulaDugmesi.Enabled = acik;
        onarDugmesi.Enabled = acik;
        kaliciKutusu.Enabled = acik;
        int secili = arizaTuruKutusu.SelectedIndex + 1;
        Metin(arizaNotu, d is null ? "Arıza devri bloğu okunamadı."
            : d.ArizaIzinli
                ? $"Seçili arıza: {TaniAdlari.Arizalar[secili].Aciklama}. Robot komutu bir sonraki 50 ms " +
                  "adımında uygular; \"Onar\" arızayı kaldırır."
                : "Bu derlemede kapalı (Release ya da HNG_FAULT_INJECT=0): kart komutu reddeder (input 1611 = 0).");

        DevirSayaclariniYaz(d);
        RobotListesiniYaz(a?.Robotlar ?? [], d);
    }

    private void DevirSayaclariniYaz(DevirOzeti? d)
    {
        string Ms(ushort v) => d is null ? "-" : string.Format(Kultur, "{0:N0} ms", v);
        string Sayi(ushort v) => d is null ? "-" : v.ToString(Kultur);
        string Saniye(ushort ds) => d is null ? "-" : ds == 0 ? "-" : string.Format(Kultur, "{0:N1} s", ds / 10.0);
        ushort[] degerler = d is null ? new ushort[DevirAlanlari.Length]
            : [d.RobotAriza, d.KiraDoldu, d.Devir, d.Kurtarma, d.DevirTamam, d.DevirBasarisiz, d.RobotDonen,
               d.SonDevirMs, d.EnUzunDevirMs, d.Stale, d.KendiToparlama, d.ServisUstlenme, d.ServisOnarim,
               d.EnUzunServisDs];
        for (int i = 0; i < DevirAlanlari.Length; i++)
        {
            ListViewItem satir = devirSatirlari[DevirAlanlari[i].Ad];
            bool sure = (i == 7) || (i == 8);
            string metin = sure ? Ms(degerler[i]) : i == 13 ? Saniye(degerler[i]) : Sayi(degerler[i]);
            if (satir.SubItems[1].Text != metin)
            {
                satir.SubItems[1].Text = metin;
            }
            Color renk = SystemColors.WindowText;
            if ((d is not null) && sure && (d.Devir > 0))
            {
                // 500 ms ustu: uygun bos robot yoktu (is bekledi) olabilir; kart bilmez.
                renk = degerler[i] <= DevirAzamiMs ? YesilRenk : TuruncuRenk;
            }
            else if ((d is not null) && (i == 5) && (degerler[i] > 0))
            {
                renk = KirmiziRenk;
            }
            satir.SubItems[1].ForeColor = renk;
        }
    }

    private void RobotListesiniYaz(IReadOnlyList<RobotKaydi> robotlar, DevirOzeti? d)
    {
        arizaRobotListesi.BeginUpdate();
        while (arizaRobotListesi.Items.Count > robotlar.Count)
        {
            arizaRobotListesi.Items.RemoveAt(arizaRobotListesi.Items.Count - 1);
        }
        for (int i = 0; i < robotlar.Count; i++)
        {
            RobotKaydi r = robotlar[i];
            int k = r.Id - Icd.DugumRobotIlk;
            bool arizali = d?.Arizali(k) == true;
            (ArizaTespiti tespit, ArizaKodu kod) = (d is not null) && (k >= 0) && (k < Icd.AzamiRobot)
                ? d.Robotlar[k] : (ArizaTespiti.Yok, ArizaKodu.Yok);
            string[] hucreler =
            [
                $"0x{r.Id:X2}",
                Adlar.Tip(r.Tip),
                Adlar.Durum(r.Durum),
                d is null ? "-" : arizali ? "ARIZALI" : "aday",
                arizali ? TaniAdlari.Tespit(tespit) : "-",
                arizali ? TaniAdlari.Ariza(kod) : r.ArizaKodu == 0 ? "-" : TaniAdlari.Ariza((ArizaKodu)r.ArizaKodu),
                r.IsKimligi == 0 ? "-" : r.IsKimligi.ToString(CultureInfo.InvariantCulture),
                r.IsDonemi.ToString(CultureInfo.InvariantCulture),
                r.HbYasiMs.ToString("N0", Kultur),
                r.Urun == 0 ? "-" : r.Urun.ToString(CultureInfo.InvariantCulture),
            ];
            ListViewItem satir;
            if (i < arizaRobotListesi.Items.Count)
            {
                satir = arizaRobotListesi.Items[i];
                for (int s = 0; s < hucreler.Length; s++)
                {
                    if (satir.SubItems[s].Text != hucreler[s])
                    {
                        satir.SubItems[s].Text = hucreler[s];
                    }
                }
            }
            else
            {
                satir = new ListViewItem(hucreler);
                arizaRobotListesi.Items.Add(satir);
            }
            Color zemin = arizali || (r.Durum == RobotDurumu.Fault) ? ArizaSatirRengi : SystemColors.Window;
            if (satir.BackColor != zemin)
            {
                satir.BackColor = zemin;
            }
        }
        arizaRobotListesi.EndUpdate();
    }

    private void ArizaRobotKutusunuGuncelle(IReadOnlyList<RobotKaydi> robotlar)
    {
        byte[] yeni = [.. robotlar.Select(r => r.Id)];
        if (yeni.SequenceEqual(arizaRobotKimlikleri))
        {
            return;
        }
        byte? secili = (arizaRobotKutusu.SelectedIndex >= 0) && (arizaRobotKutusu.SelectedIndex < arizaRobotKimlikleri.Length)
            ? arizaRobotKimlikleri[arizaRobotKutusu.SelectedIndex] : null;
        arizaRobotKimlikleri = yeni;
        arizaRobotKutusu.BeginUpdate();
        arizaRobotKutusu.Items.Clear();
        foreach (RobotKaydi r in robotlar)
        {
            arizaRobotKutusu.Items.Add($"0x{r.Id:X2}  {Adlar.Tip(r.Tip)}  (depo {Adlar.Depo(r.Depo)})");
        }
        int i = secili is null ? 0 : Array.IndexOf(arizaRobotKimlikleri, secili.Value);
        arizaRobotKutusu.SelectedIndex = arizaRobotKutusu.Items.Count == 0 ? -1 : Math.Max(0, i);
        arizaRobotKutusu.EndUpdate();
    }
}
