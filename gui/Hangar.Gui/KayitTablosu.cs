using System.ComponentModel;

namespace Hangar.Gui;

/// <summary>Bir tablo sutunu: baslik, agirlik (ayni zamanda en dar genislik, 96 DPI), deger ve hizasi.</summary>
internal sealed record Sutun<T>(string Baslik, int Agirlik, Func<T, string> Deger, bool Sayi = false);

/// <summary>
/// Kayit listesini sanal modda (VirtualMode) gosteren, cift tamponlu salt
/// okunur tablo.
/// Guncelle yalnizca satir sayisini ayarlar ve yeniden cizer; 2 Hz'de
/// titremez, secim ve kaydirma korunur. SatirRengi verilirse satirin arka
/// plan rengini belirler.
/// </summary>
internal sealed class KayitTablosu<T> : DataGridView
{
    private readonly Sutun<T>[] sutunlar;
    private IReadOnlyList<T> kayitlar = [];

    public KayitTablosu(params Sutun<T>[] sutunlar)
    {
        this.sutunlar = sutunlar;
        DoubleBuffered = true;
        Dock = DockStyle.Fill;
        ReadOnly = true;
        VirtualMode = true;
        AllowUserToAddRows = false;
        AllowUserToDeleteRows = false;
        AllowUserToResizeRows = false;
        RowHeadersVisible = false;
        SelectionMode = DataGridViewSelectionMode.FullRowSelect;
        AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
        BackgroundColor = SystemColors.Window;
        foreach (Sutun<T> s in sutunlar)
        {
            DataGridViewTextBoxColumn kolon = new()
            {
                HeaderText = s.Baslik,
                FillWeight = s.Agirlik,
                MinimumWidth = LogicalToDeviceUnits(Math.Max(30, s.Agirlik)),
                SortMode = DataGridViewColumnSortMode.NotSortable,
            };
            if (s.Sayi)
            {
                kolon.DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleRight;
            }
            Columns.Add(kolon);
        }
        CellValueNeeded += Hucre;
        CellFormatting += Renk;
    }

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public Func<T, Color?>? SatirRengi { get; init; }

    public void Guncelle(IReadOnlyList<T> yeni)
    {
        kayitlar = yeni;
        if (RowCount != kayitlar.Count)
        {
            RowCount = kayitlar.Count;
        }
        Invalidate();
    }

    private void Hucre(object? sender, DataGridViewCellValueEventArgs e)
    {
        if ((e.RowIndex >= 0) && (e.RowIndex < kayitlar.Count) && (e.ColumnIndex >= 0) && (e.ColumnIndex < sutunlar.Length))
        {
            e.Value = sutunlar[e.ColumnIndex].Deger(kayitlar[e.RowIndex]);
        }
    }

    private void Renk(object? sender, DataGridViewCellFormattingEventArgs e)
    {
        if ((SatirRengi is null) || (e.RowIndex < 0) || (e.RowIndex >= kayitlar.Count) || (e.CellStyle is null))
        {
            return;
        }
        if (SatirRengi(kayitlar[e.RowIndex]) is { } renk)
        {
            e.CellStyle.BackColor = renk;
        }
    }
}
