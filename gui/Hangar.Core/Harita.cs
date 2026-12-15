namespace Hangar.Core;

/// <summary>Hucre turleri (firmware/App/fleet/harita.h HRT_*).</summary>
public enum HucreTuru : byte
{
    Dis = 0,        // depo disi / dis duvar
    Koridor = 1,
    Raf = 2,
    Sarj = 3,
    Park = 4,
    Kontrol = 5,
    Iade = 6,
    Rampa = 7,
    Giris = 8,
    Teslim = 9,
    Blok = 10,
}

/// <summary>
/// F4 depo haritasi: firmware/App/fleet/harita.c'nin kopyasi (esitligini
/// Hangar.Tests/IcdUyumTestleri denetler). Uc bitisik 25 m x 25 m depo
/// (A sol, B orta, C sag), hucre 2500 mm, depo basina 10 x 10 hucre; dis
/// halka dahil 32 x 12 = 384 dugum. Depolar arasinda duvar vardir; A|B
/// duvarinda 3, B|C duvarinda 2 gecit (acik satir) bulunur. Uc GIRIS kapisi
/// A'nin sol duvarinda (satir 2, 5, 8), iki TESLIM yuvasi C'nin altindadir.
/// Dugum = (satir + 1) * 32 + (sutun + 1); y yukari dogru artar.
/// </summary>
public static class Harita
{
    public const int HucreMm = 2500;
    public const int DepoKenar = 10;
    public const int DepoMm = DepoKenar * HucreMm;
    public const int Sutun = 30;
    public const int Satir = 10;
    public const int GSutun = 32;
    public const int GSatir = 12;
    public const int DugumSayisi = GSutun * GSatir;
    public const ushort Yok = 0xFFFF;
    /// <summary>Uc GIRIS kapisinin satirlari (G1, G2, G3); harita.c giris_satiri.</summary>
    public static readonly int[] GirisSatirlari = [2, 5, 8];
    public const int TeslimSutunu0 = 24;
    public const int TeslimSutunu1 = 25;

    /// <summary>Satir 9 (ust) .. satir 0 (alt); harita.c'deki harita_metni ile ayni.</summary>
    public static readonly string[] Metin =
    [
        "SXXPXXXP#PSXXXP#XXXSSXXPXXPXXS",
        ".##.###....###..###..##.##.##.",
        ".#....#.#....#..#....#...#..#.",
        ".#.##.#.#..#.#..#.#..#.#.##.#.",
        "...#....#..#...K..#....#......",
        ".#.#.##....#.#..#.#..#.##.###.",
        ".#...P#.#....#..#....#......#.",
        ".###.##.#..###..#I#..###.##.#.",
        "..............................",
        "S##P##P##PP##P##P##PP#P#RR#P#P",
    ];

    /// <summary>A|B ve B|C duvarlarindaki gecit satirlari.</summary>
    public static readonly int[] GecitAB = [1, 4, 8];
    public static readonly int[] GecitBC = [2, 7];

    public static HucreTuru Karakter(char c) => c switch
    {
        '#' => HucreTuru.Raf,
        'S' => HucreTuru.Sarj,
        'P' => HucreTuru.Park,
        'K' => HucreTuru.Kontrol,
        'I' => HucreTuru.Iade,
        'X' => HucreTuru.Blok,
        'R' => HucreTuru.Rampa,
        _ => HucreTuru.Koridor,
    };

    public static bool Icerde(int sutun, int satir) =>
        (sutun >= 0) && (sutun < Sutun) && (satir >= 0) && (satir < Satir);

    public static HucreTuru Tur(int sutun, int satir)
    {
        if (Icerde(sutun, satir))
        {
            return Karakter(Metin[Satir - 1 - satir][sutun]);
        }
        if ((sutun == -1) && GirisSatirlari.Contains(satir))
        {
            return HucreTuru.Giris;
        }
        if ((satir == -1) && ((sutun == TeslimSutunu0) || (sutun == TeslimSutunu1)))
        {
            return HucreTuru.Teslim;
        }
        return HucreTuru.Dis;
    }

    public static ushort Dugum(int sutun, int satir) =>
        (sutun < -1) || (sutun > Sutun) || (satir < -1) || (satir > Satir)
            ? Yok
            : (ushort)(((satir + 1) * GSutun) + sutun + 1);

    public static int SutunNo(ushort dugum) => (dugum % GSutun) - 1;

    public static int SatirNo(ushort dugum) => (dugum / GSutun) - 1;

    public static bool Gecerli(ushort dugum) => dugum < DugumSayisi;

    /// <summary>
    /// F6: deponun servis park yeri (harita.c harita_servis_parki): park
    /// hucreleri alttan uste, soldan saga sirali; depodaki sonuncusu.
    /// </summary>
    public static ushort ServisParki(int depo)
    {
        ushort sonuc = Yok;
        for (int satir = 0; satir < Satir; satir++)
        {
            for (int sutun = 0; sutun < Sutun; sutun++)
            {
                if ((Tur(sutun, satir) == HucreTuru.Park) && ((sutun / DepoKenar) == depo))
                {
                    sonuc = Dugum(sutun, satir);
                }
            }
        }
        return sonuc;
    }

    public static bool ServisParkiMi(int sutun, int satir)
    {
        ushort d = Dugum(sutun, satir);
        return (d != Yok) && Enumerable.Range(0, Icd.DepoSayisi).Any(depo => ServisParki(depo) == d);
    }

    /// <summary>Hucre merkezi (mm).</summary>
    public static (int X, int Y) Merkez(ushort dugum) =>
        ((SutunNo(dugum) * HucreMm) + (HucreMm / 2), (SatirNo(dugum) * HucreMm) + (HucreMm / 2));

    /// <summary>
    /// (sutun, satir) hucresinin sag kenarinda depo duvari var mi? Yalnizca
    /// sutun 9 (A|B) ve 19 (B|C) icin; gecit satirlarinda duvar yoktur.
    /// </summary>
    public static bool SagdaDuvar(int sutun, int satir) => sutun switch
    {
        DepoKenar - 1 => !GecitAB.Contains(satir),
        (2 * DepoKenar) - 1 => !GecitBC.Contains(satir),
        _ => false,
    };
}
