using System.Buffers.Binary;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

namespace Hangar.Core;

/// <summary>
/// ELF32 (little-endian, ARM) sembol okuyucu: firmware'in sabit bir
/// degiskenini (hng_build_hash) dosyadan okur. Boylece GUI, secilen ELF'in
/// karttaki firmware ile ayni derleme oldugunu BUILD_HASH'le denetler;
/// farkliysa addr2line'in verdigi satirlar yanlis olur.
/// </summary>
public static class ElfOkuyucu
{
    private const uint ShtSymtab = 2;
    private const uint ShtNobits = 8;

    /// <summary>Semboldeki 32 bit deger; sembol yoksa ya da dosya ELF32 LE degilse null.</summary>
    public static uint? SembolDegeri(string yol, string ad)
    {
        byte[] b = File.ReadAllBytes(yol);
        return SembolDegeri(b, ad);
    }

    public static uint? SembolDegeri(ReadOnlySpan<byte> b, string ad)
    {
        if ((b.Length < 52) || (b[0] != 0x7F) || (b[1] != (byte)'E') || (b[2] != (byte)'L') || (b[3] != (byte)'F')
            || (b[4] != 1) || (b[5] != 1))
        {
            return null;        // ELF32 little-endian degil
        }
        uint shoff = U32(b, 0x20);
        int shentsize = U16(b, 0x2E);
        int shnum = U16(b, 0x30);
        if ((shentsize < 40) || (shoff == 0) || ((long)shoff + ((long)shnum * shentsize) > b.Length))
        {
            return null;
        }

        int Bolum(int i) => (int)shoff + (i * shentsize);
        byte[] aranan = Encoding.ASCII.GetBytes(ad);
        for (int i = 0; i < shnum; i++)
        {
            int s = Bolum(i);
            if (U32(b, s + 4) != ShtSymtab)
            {
                continue;
            }
            uint symOfs = U32(b, s + 16);
            uint symBoy = U32(b, s + 20);
            uint link = U32(b, s + 24);
            uint entsize = Math.Max(16u, U32(b, s + 36));
            if ((link >= shnum) || ((long)symOfs + symBoy > b.Length))
            {
                return null;
            }
            uint strOfs = U32(b, Bolum((int)link) + 16);

            for (uint o = symOfs; o + 16 <= symOfs + symBoy; o += entsize)
            {
                uint isim = U32(b, (int)o);
                if (!Ayni(b, (int)(strOfs + isim), aranan))
                {
                    continue;
                }
                uint deger = U32(b, (int)o + 4);
                int shndx = U16(b, (int)o + 14);
                if ((shndx == 0) || (shndx >= shnum))
                {
                    return null;
                }
                int h = Bolum(shndx);
                if (U32(b, h + 4) == ShtNobits)
                {
                    return null;        // .bss: dosyada degeri yok
                }
                long dosyaOfs = (long)U32(b, h + 16) + (deger - U32(b, h + 12));
                return (dosyaOfs >= 0) && (dosyaOfs + 4 <= b.Length) ? U32(b, (int)dosyaOfs) : null;
            }
        }
        return null;
    }

    private static bool Ayni(ReadOnlySpan<byte> b, int ofs, byte[] ad) =>
        (ofs >= 0) && (ofs + ad.Length < b.Length) && b.Slice(ofs, ad.Length).SequenceEqual(ad) && (b[ofs + ad.Length] == 0);

    private static uint U32(ReadOnlySpan<byte> b, int i) => BinaryPrimitives.ReadUInt32LittleEndian(b[i..]);

    private static int U16(ReadOnlySpan<byte> b, int i) => BinaryPrimitives.ReadUInt16LittleEndian(b[i..]);
}

/// <summary>addr2line sonucu: fonksiyon ve "dosya:satir".</summary>
public sealed record KaynakYeri(uint Adres, string Fonksiyon, string Dosya, int Satir)
{
    /// <summary>"enjeksiyon.c:138 (enjeksiyon_denetle)"; satir yoksa "?".</summary>
    public string Kisa => (Satir > 0 ? $"{Path.GetFileName(Dosya)}:{Satir}" : "?") +
                          (Fonksiyon.Length > 0 ? $" ({Fonksiyon})" : string.Empty);
}

/// <summary>
/// arm-none-eabi-addr2line (GNU) ile adres -> dosya:satir. IAR ELF'i DWARF 4
/// satir bilgisi tasir; addr2line onu okur. IAR yerel etiketleri
/// ("??enjeksiyon_denetle_4") fonksiyon adina cevrilir.
/// </summary>
public static partial class Addr2Line
{
    public const string ProgramAdi = "arm-none-eabi-addr2line";

    [GeneratedRegex(@"^\?\?(.+?)_\d+$")]
    private static partial Regex IarEtiketi();

    [GeneratedRegex(@"^(.*):(\d+|\?)(?: \(discriminator \d+\))?$")]
    private static partial Regex DosyaSatir();

    /// <summary>Bilinen yerlerde addr2line'i arar (STM32CubeCLT, PATH); bulamazsa null.</summary>
    public static string? Bul()
    {
        string exe = OperatingSystem.IsWindows() ? ProgramAdi + ".exe" : ProgramAdi;
        List<string> adaylar = [];
        string? ortam = Environment.GetEnvironmentVariable("HANGAR_ADDR2LINE");
        if (!string.IsNullOrEmpty(ortam))
        {
            adaylar.Add(ortam);
        }
        if (OperatingSystem.IsWindows() && Directory.Exists(@"C:\ST"))
        {
            adaylar.AddRange(Directory.GetDirectories(@"C:\ST", "STM32CubeCLT*")
                .OrderDescending(StringComparer.OrdinalIgnoreCase)
                .Select(d => Path.Combine(d, "GNU-tools-for-STM32", "bin", exe)));
        }
        foreach (string d in (Environment.GetEnvironmentVariable("PATH") ?? string.Empty).Split(Path.PathSeparator))
        {
            if (d.Length > 0)
            {
                adaylar.Add(Path.Combine(d, exe));
            }
        }
        return adaylar.FirstOrDefault(File.Exists);
    }

    /// <summary>
    /// Adresleri cozer. Hata (program yok, ELF okunamadi) Win32Exception /
    /// InvalidOperationException olarak firlatilir.
    /// </summary>
    public static IReadOnlyList<KaynakYeri> Coz(string program, string elf, IReadOnlyList<uint> adresler,
                                                int zamanAsimiMs = 5000)
    {
        ArgumentNullException.ThrowIfNull(adresler);
        IReadOnlyList<KaynakYeri> ilk = BirKezCoz(program, elf, adresler, zamanAsimiMs);

        // IAR ELF'inde bazi komut adreslerinin satiri yok: addr2line orada bir
        // yerel etiket ("??enjeksiyon_denetle_5") ve "dosya:?" verir (kartta
        // sifira bolmede UDIV'in kendisi). Ayni komutun bir onceki baytina
        // sorulunca satir gelir; sonuc yine asil adresle dondurulur.
        List<int> eksik = [.. Enumerable.Range(0, ilk.Count).Where(i => (ilk[i].Satir == 0) && (ilk[i].Adres > 1))];
        if (eksik.Count == 0)
        {
            return ilk;
        }
        IReadOnlyList<KaynakYeri> ikinci = BirKezCoz(program, elf, [.. eksik.Select(i => ilk[i].Adres - 1)], zamanAsimiMs);
        List<KaynakYeri> sonuc = [.. ilk];
        for (int k = 0; k < eksik.Count; k++)
        {
            KaynakYeri y = ikinci[k];
            if (y.Satir > 0)
            {
                KaynakYeri eski = ilk[eksik[k]];
                sonuc[eksik[k]] = new KaynakYeri(eski.Adres, y.Fonksiyon.Length > 0 ? y.Fonksiyon : eski.Fonksiyon,
                                                 y.Dosya, y.Satir);
            }
        }
        return sonuc;
    }

    private static IReadOnlyList<KaynakYeri> BirKezCoz(string program, string elf, IReadOnlyList<uint> adresler,
                                                       int zamanAsimiMs)
    {
        ProcessStartInfo bilgi = new(program)
        {
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            UseShellExecute = false,
            CreateNoWindow = true,
        };
        foreach (string a in new[] { "-e", elf, "-f", "-C" })
        {
            bilgi.ArgumentList.Add(a);
        }
        foreach (uint a in adresler)
        {
            bilgi.ArgumentList.Add(string.Format(CultureInfo.InvariantCulture, "0x{0:X8}", a));
        }

        using Process p = Process.Start(bilgi) ?? throw new Win32Exception($"{program} başlatılamadı");
        Task<string> cikti = p.StandardOutput.ReadToEndAsync();
        Task<string> hata = p.StandardError.ReadToEndAsync();
        if (!p.WaitForExit(zamanAsimiMs))
        {
            p.Kill();
            throw new InvalidOperationException("addr2line zaman aşımı");
        }
        if (p.ExitCode != 0)
        {
            throw new InvalidOperationException($"addr2line hata kodu {p.ExitCode}: {hata.Result.Trim()}");
        }
        return Ayristir(cikti.Result, adresler);
    }

    /// <summary>addr2line -f ciktisi: her adres icin iki satir (fonksiyon, dosya:satir).</summary>
    internal static IReadOnlyList<KaynakYeri> Ayristir(string cikti, IReadOnlyList<uint> adresler)
    {
        string[] satirlar = cikti.Replace("\r", string.Empty, StringComparison.Ordinal)
                                 .Split('\n', StringSplitOptions.RemoveEmptyEntries);
        List<KaynakYeri> sonuc = [];
        for (int i = 0; i < adresler.Count; i++)
        {
            string fonk = (2 * i) < satirlar.Length ? satirlar[2 * i].Trim() : "??";
            string yer = ((2 * i) + 1) < satirlar.Length ? satirlar[(2 * i) + 1].Trim() : "??:0";
            Match e = IarEtiketi().Match(fonk);
            if (e.Success)
            {
                fonk = e.Groups[1].Value;
            }
            if (fonk == "??")
            {
                fonk = string.Empty;
            }
            Match m = DosyaSatir().Match(yer);
            string dosya = m.Success ? m.Groups[1].Value : yer;
            int satir = m.Success && int.TryParse(m.Groups[2].Value, NumberStyles.None, CultureInfo.InvariantCulture, out int s) ? s : 0;
            sonuc.Add(new KaynakYeri(adresler[i], fonk, dosya == "??" ? string.Empty : dosya, satir));
        }
        return sonuc;
    }

    /// <summary>
    /// Fault kaydindaki adreslerin addr2line'a verilecek hali. PC: hatali
    /// komut (HARD/MEM/BUS/USAGE) ya da ASSERT/STACK_OVF'ta cagrinin donus
    /// adresi; donus adresi cagridan sonraki komutu gosterdigi icin 1 eksigi
    /// sorulur (cagri satiri). LR her zaman donus adresidir (Thumb biti silinir).
    /// </summary>
    public static (uint Pc, uint Lr) SorguAdresleri(FaultKaydi f)
    {
        ArgumentNullException.ThrowIfNull(f);
        bool donus = f.Tip is FaultTipi.Assert or FaultTipi.StackOvf;
        uint pc = f.Pc & ~1u;
        uint lr = f.Lr & ~1u;
        return (donus && (pc > 0) ? pc - 1 : pc, lr > 0 ? lr - 1 : lr);
    }
}
