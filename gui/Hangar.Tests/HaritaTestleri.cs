using System.Globalization;
using System.Text.RegularExpressions;

namespace Hangar.Tests;

/// <summary>
/// Hangar.Core/Harita.cs, firmware/App/fleet/harita.c ile ayni mi? Harita
/// metni, gecitler, GIRIS / TESLIM yerleri ve karakter -> hucre turu eslemesi
/// C kaynagindan okunup karsilastirilir. Urun cesitleri (envanter.c) de.
/// </summary>
[TestFixture]
public partial class HaritaTestleri
{
    private static string haritaC = string.Empty;
    private static string envanterC = string.Empty;

    [GeneratedRegex("\"([^\"]*)\"")]
    private static partial Regex DizgiDeseni();

    [GeneratedRegex(@"case\s+'(.)'\s*:\s*t\s*=\s*HRT_([A-Z]+)\s*;")]
    private static partial Regex KarakterDeseni();

    [GeneratedRegex(@"\{\s*(\d+)U\s*,\s*(\d+)U\s*\}")]
    private static partial Regex SkuDeseni();

    [OneTimeSetUp]
    public void KaynaklariOku()
    {
        string kok = DepoKoku.Bul();
        haritaC = File.ReadAllText(Path.Combine(kok, "firmware", "App", "fleet", "harita.c"));
        envanterC = File.ReadAllText(Path.Combine(kok, "firmware", "App", "dispatch", "envanter.c"));
    }

    private static string Arasi(string metin, string bas, string son)
    {
        int i = metin.IndexOf(bas, StringComparison.Ordinal);
        int j = metin.IndexOf(son, i + 1, StringComparison.Ordinal);
        Assert.That((i >= 0) && (j > i), Is.True, $"{bas} .. {son} bulunamadi");
        return metin[i..j];
    }

    private static int Tanim(string ad)
    {
        Match m = Regex.Match(haritaC, @"#define\s+" + ad + @"\s+(-?\d+)");
        Assert.That(m.Success, Is.True, $"{ad} harita.c'de yok");
        return int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture);
    }

    private static int[] Dizi(string ad)
    {
        Match m = Regex.Match(haritaC, ad + @"\s*\[[^\]]*\]\s*=\s*\{([^}]*)\}");
        Assert.That(m.Success, Is.True, $"{ad} harita.c'de yok");
        return [.. m.Groups[1].Value.Split(',').Select(p => int.Parse(p.Trim(), CultureInfo.InvariantCulture))];
    }

    [Test]
    public void Harita_metni_C_ile_ayni()
    {
        string blok = Arasi(haritaC, "HARITA_METNI_BASI", "HARITA_METNI_SONU");
        string[] satirlar = [.. DizgiDeseni().Matches(blok).Select(m => m.Groups[1].Value)];

        Assert.That(satirlar, Is.EqualTo(Harita.Metin));
        Assert.That(satirlar, Has.Length.EqualTo(Harita.Satir));
        Assert.That(satirlar.All(s => s.Length == Harita.Sutun), Is.True);
    }

    [Test]
    public void Gecitler_ve_kapilar_C_ile_ayni()
    {
        Assert.That(Dizi("gecit_ab"), Is.EqualTo(Harita.GecitAB));
        Assert.That(Dizi("gecit_bc"), Is.EqualTo(Harita.GecitBC));
        Assert.That(Dizi("giris_satiri"), Is.EqualTo(Harita.GirisSatirlari));
        Assert.That(Tanim("TESLIM_SUTUNU_0"), Is.EqualTo(Harita.TeslimSutunu0));
        Assert.That(Tanim("TESLIM_SUTUNU_1"), Is.EqualTo(Harita.TeslimSutunu1));
    }

    [Test]
    public void Karakter_turu_eslemesi_C_ile_ayni()
    {
        string blok = Arasi(haritaC, "karakter_turu", "return t;");
        MatchCollection eslesmeler = KarakterDeseni().Matches(blok);
        Assert.That(eslesmeler, Has.Count.EqualTo(7));
        foreach (Match m in eslesmeler)
        {
            char c = m.Groups[1].Value[0];
            HucreTuru beklenen = Enum.Parse<HucreTuru>(m.Groups[2].Value, ignoreCase: true);
            Assert.That(Harita.Karakter(c), Is.EqualTo(beklenen), $"'{c}'");
        }
        Assert.That(Harita.Karakter('.'), Is.EqualTo(HucreTuru.Koridor));
    }

    [Test]
    public void Dugum_numarasi_ve_merkez()
    {
        Assert.That(Harita.Dugum(-1, -1), Is.Zero);
        Assert.That(Harita.Dugum(0, 0), Is.EqualTo(33));
        Assert.That(Harita.Dugum(Harita.Sutun, Harita.Satir), Is.EqualTo(Harita.DugumSayisi - 1));
        Assert.That(Harita.Dugum(-2, 0), Is.EqualTo(Harita.Yok));
        for (int satir = -1; satir <= Harita.Satir; satir++)
        {
            for (int sutun = -1; sutun <= Harita.Sutun; sutun++)
            {
                ushort d = Harita.Dugum(sutun, satir);
                Assert.That((Harita.SutunNo(d), Harita.SatirNo(d)), Is.EqualTo((sutun, satir)));
            }
        }
        Assert.That(Harita.Merkez(Harita.Dugum(-1, Harita.GirisSatirlari[1])), Is.EqualTo((-1250, 13750)));
        Assert.That(Harita.Merkez(Harita.Dugum(24, -1)), Is.EqualTo((61250, -1250)));
    }

    [Test]
    public void Servis_parklari_harita_c_ile_ayni()
    {
        // harita_servis_parki: her deponun son park hucresi (host'ta 330, 335, 347)
        ushort[] beklenen = [330, 335, 347];
        for (int depo = 0; depo < Icd.DepoSayisi; depo++)
        {
            ushort d = Harita.ServisParki(depo);
            Assert.That(d, Is.EqualTo(beklenen[depo]), $"depo {depo}");
            Assert.That(Harita.Tur(Harita.SutunNo(d), Harita.SatirNo(d)), Is.EqualTo(HucreTuru.Park));
            Assert.That(Harita.SutunNo(d) / Harita.DepoKenar, Is.EqualTo(depo));
            Assert.That(Harita.ServisParkiMi(Harita.SutunNo(d), Harita.SatirNo(d)), Is.True);
        }
        Assert.That(Harita.ServisParki(Icd.DepoSayisi), Is.EqualTo(Harita.Yok));
        Assert.That(Harita.ServisParkiMi(0, 0), Is.False);
    }

    [Test]
    public void Ozel_hucreler_ve_duvarlar()
    {
        int Say(HucreTuru t) =>
            Enumerable.Range(-1, Harita.Satir + 2).Sum(sa => Enumerable.Range(-1, Harita.Sutun + 2).Count(su => Harita.Tur(su, sa) == t));

        Assert.That(Say(HucreTuru.Kontrol), Is.EqualTo(1));
        Assert.That(Say(HucreTuru.Iade), Is.EqualTo(1));
        Assert.That(Say(HucreTuru.Rampa), Is.EqualTo(2));
        Assert.That(Say(HucreTuru.Giris), Is.EqualTo(Harita.GirisSatirlari.Length));
        Assert.That(Harita.GirisSatirlari.All(sa => Harita.Tur(0, sa) == HucreTuru.Koridor), Is.True);
        Assert.That(Say(HucreTuru.Teslim), Is.EqualTo(2));
        Assert.That(Say(HucreTuru.Sarj), Is.EqualTo(2 * Icd.DepoSayisi));

        // TESLIM yuvalari rampalarin hemen altinda
        Assert.That(Harita.Tur(Harita.TeslimSutunu0, 0), Is.EqualTo(HucreTuru.Rampa));
        Assert.That(Harita.Tur(Harita.TeslimSutunu1, 0), Is.EqualTo(HucreTuru.Rampa));

        // A|B duvarinda 3, B|C duvarinda 2 gecit; gecitler iki yandan da acik
        int ab = Enumerable.Range(0, Harita.Satir).Count(sa => !Harita.SagdaDuvar(Harita.DepoKenar - 1, sa));
        int bc = Enumerable.Range(0, Harita.Satir).Count(sa => !Harita.SagdaDuvar((2 * Harita.DepoKenar) - 1, sa));
        Assert.That((ab, bc), Is.EqualTo((3, 2)));
        foreach ((int sutun, int[] gecitler) in new[] { (Harita.DepoKenar - 1, Harita.GecitAB), ((2 * Harita.DepoKenar) - 1, Harita.GecitBC) })
        {
            foreach (int sa in gecitler)
            {
                Assert.That(Harita.Tur(sutun, sa), Is.EqualTo(HucreTuru.Koridor), $"gecit ({sutun}, {sa}) solu");
                Assert.That(Harita.Tur(sutun + 1, sa), Is.EqualTo(HucreTuru.Koridor), $"gecit ({sutun}, {sa}) sagi");
            }
        }
    }

    [Test]
    public void Urun_cesitleri_C_ile_ayni()
    {
        string blok = Arasi(envanterC, "skular[ENV_SKU_SAYISI]", "};");
        (int Kg, bool Tehlikeli)[] c = [.. SkuDeseni().Matches(blok)
            .Select(m => (int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture), m.Groups[2].Value != "0"))];

        Assert.That(c, Has.Length.EqualTo(Skular.Sayi));
        for (int i = 0; i < Skular.Sayi; i++)
        {
            Assert.That((Skular.Tablo[i].AgirlikKg, Skular.Tablo[i].Tehlikeli), Is.EqualTo(c[i]), $"SKU {i}");
        }
    }
}
