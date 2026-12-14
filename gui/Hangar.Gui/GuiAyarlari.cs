using System.Text.Json;

namespace Hangar.Gui;

/// <summary>
/// Kalici GUI ayarlari (F5): ELF ve addr2line yollari, SQLite log dosyasi.
/// %LOCALAPPDATA%\HANGAR-3\gui.json'da tutulur; okunamazsa varsayilanlar.
/// </summary>
internal sealed record GuiAyarlari(string ElfYolu, string Addr2lineYolu, string SqliteYolu, bool SqliteAcik)
{
    private static readonly JsonSerializerOptions Secenekler = new() { WriteIndented = true };

    public static string Klasor =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "HANGAR-3");

    private static string Dosya => Path.Combine(Klasor, "gui.json");

    public static GuiAyarlari Varsayilan() => new(
        ElfYolu: VarsayilanElf() ?? string.Empty,
        Addr2lineYolu: Hangar.Core.Addr2Line.Bul() ?? string.Empty,
        SqliteYolu: Path.Combine(Klasor, "hangar_log.db"),
        SqliteAcik: true);

    public static GuiAyarlari Yukle()
    {
        GuiAyarlari v = Varsayilan();
        try
        {
            if (File.Exists(Dosya))
            {
                GuiAyarlari? a = JsonSerializer.Deserialize<GuiAyarlari>(File.ReadAllText(Dosya), Secenekler);
                if (a is not null)
                {
                    // Bos alanlar varsayilanla doldurulur (araclar sonradan kurulmus olabilir).
                    return a with
                    {
                        ElfYolu = string.IsNullOrEmpty(a.ElfYolu) ? v.ElfYolu : a.ElfYolu,
                        Addr2lineYolu = string.IsNullOrEmpty(a.Addr2lineYolu) ? v.Addr2lineYolu : a.Addr2lineYolu,
                        SqliteYolu = string.IsNullOrEmpty(a.SqliteYolu) ? v.SqliteYolu : a.SqliteYolu,
                    };
                }
            }
        }
        catch (IOException)
        {
        }
        catch (JsonException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
        return v;
    }

    public void Kaydet()
    {
        try
        {
            Directory.CreateDirectory(Klasor);
            File.WriteAllText(Dosya, JsonSerializer.Serialize(this, Secenekler));
        }
        catch (IOException)
        {
        }
        catch (UnauthorizedAccessException)
        {
        }
    }

    /// <summary>GUI depodan calisiyorsa IAR'in Debug ciktisi (firmware/EWARM/Debug/Exe/nefes_led.out).</summary>
    private static string? VarsayilanElf()
    {
        DirectoryInfo? d = new(AppContext.BaseDirectory);
        while (d is not null)
        {
            string aday = Path.Combine(d.FullName, "firmware", "EWARM", "Debug", "Exe", "nefes_led.out");
            if (File.Exists(aday))
            {
                return aday;
            }
            d = d.Parent;
        }
        return null;
    }
}
