using Hangar.Core;

namespace Hangar.Gui;

/// <summary>
/// F8 sekmesi "Zamanlama (F8)": olcume dayali WCET tablosu (input 1700-1819).
/// Her gorev sinifi icin son sifirlamadan beri en uzun calisma suresi (C,
/// yalnizca gorevin kendi calistigi sure), en uzun yanit suresi (R, hazir
/// olmasindan isin bitisine), is sayisi, butce asimi (C > dokumandaki butce,
/// BUDGET_OVERRUN log olayi) ve deadline kacirma (R > D). Altta yol planlama
/// olcumu (BFS suresi, bir isteki BFS sayisi) ve planlayici sayaclari. Rapor
/// ve RTA tools/rta.py ve tools/wcs.py ile uretilir.
/// </summary>
internal sealed partial class AnaForm
{
    private readonly ListView zamanlamaListesi = ZamanlamaListesi();
    private readonly Label zamanlamaOzeti = new() { AutoSize = true, Margin = new Padding(8, 8, 8, 4), Text = "-" };
    private readonly Label planOzeti = new() { AutoSize = true, Margin = new Padding(4, 6, 4, 6), Text = "-" };

    private static readonly string[] ZamanlamaSutunlari =
        ["Öncelik", "C_max µs", "Bütçe µs", "R_max µs", "D µs", "İş", "Kaçırma", "Aşım", "Stack payı"];

    private static ListView ZamanlamaListesi()
    {
        ListView l = new()
        {
            View = View.Details,
            FullRowSelect = true,
            GridLines = true,
            Dock = DockStyle.Fill,
            HeaderStyle = ColumnHeaderStyle.Nonclickable,
        };
        l.Columns.Add("Görev", 120);
        foreach (string s in ZamanlamaSutunlari)
        {
            l.Columns.Add(s, s == "İş" ? 110 : 85, HorizontalAlignment.Right);
        }
        foreach (ZamanlamaSinifi z in ZamanlamaSiniflari.Tablo)
        {
            string[] h = new string[ZamanlamaSutunlari.Length + 1];
            Array.Fill(h, "-");
            h[0] = z.Ad;
            h[1] = z.Oncelik.ToString(Kultur);
            h[3] = z.ButceUs.ToString("N0", Kultur);
            h[5] = z.DUs.ToString("N0", Kultur);
            l.Items.Add(new ListViewItem(h) { UseItemStyleForSubItems = false });
        }
        return l;
    }

    private TabPage ZamanlamaSekmesi()
    {
        Button sifirla = new() { Text = "Tabloyu sıfırla", AutoSize = true, Margin = new Padding(8, 4, 4, 4) };
        sifirla.Click += async (_, _) =>
            await SistemKomutuGonder(new SistemKomutu(SistemKomutTuru.ZamanlamaSifirla), "Zamanlama tablosu sıfırlama");

        FlowLayoutPanel ust = new() { AutoSize = true, Dock = DockStyle.Fill, WrapContents = false };
        ust.Controls.Add(sifirla);
        ust.Controls.Add(zamanlamaOzeti);

        TableLayoutPanel duzen = new() { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 4, Padding = new Padding(8) };
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.Absolute, LogicalToDeviceUnits(320)));
        duzen.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        duzen.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        duzen.Controls.Add(ust, 0, 0);
        duzen.Controls.Add(Grup("Ölçülen WCET, son sıfırlamadan beri (input 1700-1819)", zamanlamaListesi), 0, 1);
        duzen.Controls.Add(Grup("Yol planlama (input 1808-1819)", planOzeti), 0, 2);
        duzen.Controls.Add(Not(
            "C: görevin kendi çalıştığı süre (DWT CYCCNT, görev değişiminde durur); R: hazır olmasından işin\n" +
            "bitişine (araya giren üst öncelikli görevler ve kesmeler dahil). Bütçe ve D dokümandandır; robot\n" +
            "ve NetTx 2 ms'de bir uyandığı için D = 2 ms. C bütçeyi aşarsa BUDGET_OVERRUN log olayı yazılır\n" +
            "(görev öldürülmez); R > D deadline kaçırmadır. Robot satırı 16 robotun en kötüsüdür.\n" +
            "EMAC, IP-task ve Tmr Svc kütüphane görevleridir: iş, hazır olmasından bloke olmasına kadardır.\n" +
            "Soğuk cache: IAR 'WCET' yapılandırması her iş başında I/D önbelleğini boşaltır (en kötü durum).\n" +
            "RTA ve rapor: python tools/rta.py --kart 192.168.10.2; WCS koşusu: python tools/wcs.py."), 0, 3);

        TabPage sayfa = new("Zamanlama (F8)");
        sayfa.Controls.Add(duzen);
        return sayfa;
    }

    // ================================================================ goruntu

    private void F8Goster(Anlik? a)
    {
        ZamanlamaOzeti? z = TaniCozucu.Zamanlama(a?.ZamanlamaTablosu);
        string ozet = z is null ? "-" : string.Format(Kultur,
            "Süre {0:N0} s · CPU en yüksek %{1:N1} · sıfırlama {2} · {3}",
            z.SureS, z.CpuMaxBinde / 10.0, z.Sifirlama, z.Soguk ? "SOĞUK önbellek (WCET derlemesi)" : "sıcak önbellek");
        if (zamanlamaOzeti.Text != ozet)
        {
            zamanlamaOzeti.Text = ozet;
        }
        string plan = z is null ? "-" : PlanMetni(z.Plan);
        if (planOzeti.Text != plan)
        {
            planOzeti.Text = plan;
        }

        for (int s = 0; s < ZamanlamaSiniflari.Tablo.Length; s++)
        {
            ListViewItem satir = zamanlamaListesi.Items[s];
            ZamanlamaSatiri? r = z?.Satirlar[s];
            bool var = (r is not null) && (r.IsSayisi > 0);
            string Sayi(uint v) => var ? v.ToString("N0", Kultur) : "-";

            ZamanlamaHucre(satir, 2, Sayi(r?.CMaxUs ?? 0), var && (r!.CMaxUs > r.Sinif.ButceUs) ? TuruncuRenk : null);
            ZamanlamaHucre(satir, 4, Sayi(r?.RMaxUs ?? 0), var && (r!.RMaxUs > r.Sinif.DUs) ? KirmiziRenk : null);
            ZamanlamaHucre(satir, 6, r is null ? "-" : r.IsSayisi.ToString("N0", Kultur));
            ZamanlamaHucre(satir, 7, Sayi(r?.Kacirma ?? 0), r?.Kacirma > 0 ? KirmiziRenk : null);
            ZamanlamaHucre(satir, 8, Sayi(r?.Asim ?? 0), r?.Asim > 0 ? TuruncuRenk : null);
            double? pay = r?.YiginPayi;
            ZamanlamaHucre(satir, 9, pay is null ? "-" : string.Format(Kultur, "%{0:N0}", 100 * pay.Value),
                pay < 0.25 ? KirmiziRenk : null);
        }
    }

    private static string PlanMetni(PlanOzeti p)
    {
        string bfs = string.Format(Kultur,
            "BFS: tek arama en kötü {0:N0} µs · bir işte en çok {1} arama · toplam {2:N0} arama",
            p.BfsMaxUs, p.IsBfsMax, p.BfsCagri);
        if (!p.PlanlayiciVar)
        {
            return bfs + "\nPlanlayıcı yok: arama robotun 2 ms'lik kontrol adımında yapılıyor.";
        }
        return bfs + string.Format(Kultur,
            "\nPlanlayıcı: {0} ms'de bir, çerçevede en çok {1} arama · planlanan {2:N0} · en uzun bekleme {3:N0} µs · " +
            "aynı anda en çok {4} istek · bayat {5} · yolsuz {6} · geç {7}",
            p.PeriyotMs, p.Parti, p.Sunulan, p.BeklemeMaxUs, p.BirikmeMax, p.Bayat, p.Yolsuz, p.Gec);
    }

    private static void ZamanlamaHucre(ListViewItem satir, int sutun, string metin, Color? renk = null)
    {
        ListViewItem.ListViewSubItem h = satir.SubItems[sutun];
        if (h.Text != metin)
        {
            h.Text = metin;
        }
        Color c = renk ?? SystemColors.WindowText;
        if (h.ForeColor != c)
        {
            h.ForeColor = c;
        }
    }
}
