using System.Buffers.Binary;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Hangar.Core;

/// <summary>Posta kutusunun sonucu (posta_kutusu.h POSTA_*).</summary>
public enum PostaSonucu : byte
{
    Tamam = 0,
    Tip = 1,
    Deger = 2,
    Izin = 3,
    Bicim = 4,
    Etiket = 5,
    Replay = 6,
    OturumYok = 7,
}

/// <summary>
/// F7 guvenli posta kutusu (firmware/App/sec/oturum.c, posta_kutusu.c ile ayni):
///  - oturum anahtari = HKDF-SHA-256(IKM = PSK, tuz = SESSION_ID, bilgi =
///    "HANGAR-3 oturum v1"), 16 bayt,
///  - nonce = SESSION_ID[0..6] + yon + sayac (BE32),
///  - AAD = VER, DIR, CTR (4), Unit ID, SESSION_ID (8),
///  - cerceve = VER DIR CTR(4) SIFRELI(N) ETIKET(16); HR 1000 = boy, 1001-1070
///    buyuk uclu paketli baytlar; yanit IN 2000-2070 ayni bicimde.
/// </summary>
public static class Posta
{
    public const byte Ver = 0x01;
    public const byte YonIstek = 0x01;
    public const byte YonYanit = 0x02;
    public const byte YonTelemetri = 0x03;
    public const int BaslikBoyu = 6;
    public const int EtiketBoyu = 16;
    public const int AnahtarBoyu = 16;
    public const int NonceBoyu = 12;
    public const int AadBoyu = 15;
    public const int DuzAzami = 118;
    public const int CerceveAsgari = BaslikBoyu + 1 + EtiketBoyu;
    public const int CerceveAzami = BaslikBoyu + DuzAzami + EtiketBoyu;
    public const byte Ack = (byte)MesajTipi.Ack;

    private static readonly byte[] Bilgi = Encoding.ASCII.GetBytes("HANGAR-3 oturum v1");

    public static byte[] OturumBaytlari(ulong oturum)
    {
        byte[] b = new byte[8];
        BinaryPrimitives.WriteUInt64BigEndian(b, oturum);
        return b;
    }

    public static byte[] Anahtar(ReadOnlySpan<byte> psk, ReadOnlySpan<byte> oturum)
    {
        byte[] k = new byte[AnahtarBoyu];
        HKDF.DeriveKey(HashAlgorithmName.SHA256, psk, k, oturum, Bilgi);
        return k;
    }

    public static byte[] Nonce(ReadOnlySpan<byte> oturum, byte yon, uint sayac)
    {
        byte[] n = new byte[NonceBoyu];
        oturum[..7].CopyTo(n);
        n[7] = yon;
        BinaryPrimitives.WriteUInt32BigEndian(n.AsSpan(8), sayac);
        return n;
    }

    public static byte[] Aad(ReadOnlySpan<byte> oturum, byte yon, uint sayac, byte birim)
    {
        byte[] a = new byte[AadBoyu];
        a[0] = Ver;
        a[1] = yon;
        BinaryPrimitives.WriteUInt32BigEndian(a.AsSpan(2), sayac);
        a[6] = birim;
        oturum[..8].CopyTo(a.AsSpan(7));
        return a;
    }

    /// <summary>Duz metni muhurler: VER DIR CTR SIFRELI ETIKET.</summary>
    public static byte[] Muhurle(byte[] anahtar, ReadOnlySpan<byte> oturum, byte yon, uint sayac, byte birim,
                                 ReadOnlySpan<byte> duz)
    {
        if (duz.Length is < 1 or > DuzAzami)
        {
            throw new ArgumentOutOfRangeException(nameof(duz), "duz metin 1-118 bayt");
        }
        byte[] c = new byte[BaslikBoyu + duz.Length + EtiketBoyu];
        c[0] = Ver;
        c[1] = yon;
        BinaryPrimitives.WriteUInt32BigEndian(c.AsSpan(2), sayac);
        using AesGcm aes = new(anahtar, EtiketBoyu);
        aes.Encrypt(Nonce(oturum, yon, sayac), duz, c.AsSpan(BaslikBoyu, duz.Length),
                    c.AsSpan(BaslikBoyu + duz.Length), Aad(oturum, yon, sayac, birim));
        return c;
    }

    /// <summary>Cerceveyi dogrular ve acar; bicim / yon / etiket tutmazsa null.</summary>
    public static byte[]? Ac(byte[] anahtar, ReadOnlySpan<byte> oturum, byte yon, byte birim,
                             ReadOnlySpan<byte> cerceve, out uint sayac)
    {
        sayac = 0;
        if ((cerceve.Length < CerceveAsgari) || (cerceve.Length > CerceveAzami) ||
            (cerceve[0] != Ver) || (cerceve[1] != yon))
        {
            return null;
        }
        sayac = BinaryPrimitives.ReadUInt32BigEndian(cerceve[2..]);
        int n = cerceve.Length - BaslikBoyu - EtiketBoyu;
        byte[] duz = new byte[n];
        try
        {
            using AesGcm aes = new(anahtar, EtiketBoyu);
            aes.Decrypt(Nonce(oturum, yon, sayac), cerceve.Slice(BaslikBoyu, n), cerceve[(BaslikBoyu + n)..],
                        duz, Aad(oturum, yon, sayac, birim));
        }
        catch (AuthenticationTagMismatchException)
        {
            return null;
        }
        return duz;
    }

    /// <summary>Cerceve -> register'lar: boy + buyuk uclu paketli baytlar.</summary>
    public static ushort[] Paketle(ReadOnlySpan<byte> cerceve)
    {
        ushort[] r = new ushort[1 + ((cerceve.Length + 1) / 2)];
        r[0] = (ushort)cerceve.Length;
        for (int i = 0; i < cerceve.Length; i++)
        {
            r[1 + (i / 2)] |= (ushort)((i % 2) == 0 ? cerceve[i] << 8 : cerceve[i]);
        }
        return r;
    }

    /// <summary>Register'lar (boy + baytlar) -> cerceve; boy siginmazsa null.</summary>
    public static byte[]? Coz(IReadOnlyList<ushort> r)
    {
        ArgumentNullException.ThrowIfNull(r);
        if ((r.Count == 0) || (r[0] > CerceveAzami) || ((1 + ((r[0] + 1) / 2)) > r.Count))
        {
            return null;
        }
        byte[] c = new byte[r[0]];
        for (int i = 0; i < c.Length; i++)
        {
            ushort w = r[1 + (i / 2)];
            c[i] = (byte)((i % 2) == 0 ? w >> 8 : w);
        }
        return c;
    }

    public static string Ad(PostaSonucu s) => s switch
    {
        PostaSonucu.Tamam => "kabul edildi",
        PostaSonucu.Tip => "kart komut tipini kabul etmedi",
        PostaSonucu.Deger => "kart geçersiz değer diye reddetti",
        PostaSonucu.Izin => "bu derlemede kapalı (izin yok)",
        PostaSonucu.Bicim => "çerçeve biçimi hatalı",
        PostaSonucu.Etiket => "etiket doğrulanamadı: PSK karttakiyle aynı mı?",
        PostaSonucu.Replay => "eski sayaç (replay) reddedildi",
        PostaSonucu.OturumYok => "kartta güvenli oturum açık değil",
        _ => $"bilinmeyen sonuç {(byte)s}",
    };
}

/// <summary>Posta kutusu istegi dogrulamadan gecemedi (exception 03) ya da yanit dogrulanamadi.</summary>
public sealed class PostaHatasi : Exception
{
    public PostaHatasi()
    {
    }

    public PostaHatasi(string message) : base(message)
    {
    }

    public PostaHatasi(string message, Exception innerException) : base(message, innerException)
    {
    }

    public PostaHatasi(PostaSonucu neden) : base($"Güvenli komut reddedildi: {Posta.Ad(neden)}")
    {
        Neden = neden;
    }

    /// <summary>Kartin SON_SONUC'u (IN 2089); yanit dogrulanamadiysa null.</summary>
    public PostaSonucu? Neden { get; }
}

/// <summary>
/// Bir Modbus baglantisi uzerinden posta kutusu istemcisi (ModbusWorker,
/// testler). Oturum anahtarini SESSION_ID degisince yeniden turetir; sayaci
/// karttaki SON_SAYAC'tan (baska istemci de gondermis olabilir) devam ettirir.
/// Thread-safe degildir.
/// </summary>
public sealed class PostaIstemcisi(OnPaylasimliAnahtar anahtar)
{
    private byte[]? oturumAnahtari;
    private ulong oturum;
    private uint sayac;

    /// <summary>Gonderilen son istek sayaci.</summary>
    public uint Sayac => sayac;

    /// <summary>Bir gonderimdeki Modbus istegi (SON_SAYAC, FC16, yanit).</summary>
    public const int IstekSayisi = 3;

    /// <summary>
    /// Duz metni muhurler, HR 1000'e yazar, IN 2000'deki yaniti dogrular ve
    /// kartin sonucunu dondurur. Exception 03 (bicim, etiket, replay, oturum
    /// yok): PostaHatasi; diger Modbus hatalari aynen gecer.
    /// </summary>
    public PostaSonucu Gonder(IModbusBaglanti m, ulong oturumKimligi, ReadOnlySpan<byte> duz)
    {
        ArgumentNullException.ThrowIfNull(m);
        byte[] sid = Posta.OturumBaytlari(oturumKimligi);
        if ((oturumAnahtari is null) || (oturum != oturumKimligi))
        {
            oturumAnahtari = Posta.Anahtar(anahtar.Psk, sid);
            oturum = oturumKimligi;
            sayac = 0;
        }
        ushort[] st = m.InputOku(Icd.InSecureStat, 2);
        sayac = Math.Max(sayac, Cozucu.U32(st[0], st[1])) + 1;
        byte[] cerceve = Posta.Muhurle(oturumAnahtari, sid, Posta.YonIstek, sayac, Icd.UnitId, duz);
        try
        {
            m.HoldingYaz(Icd.HrSecureReq, Posta.Paketle(cerceve));
        }
        catch (ModbusIstisnasi e) when (e.Kod == Icd.HataDeger)
        {
            ushort[] s = m.InputOku(Icd.InSecureStat, Icd.InSecureStatBoyu);
            throw new PostaHatasi((PostaSonucu)s[Icd.GsSonSonuc]);
        }

        byte[]? yc = Posta.Coz(m.InputOku(Icd.InSecureResp, Icd.InSecureRespBoyu));
        uint ys = 0;
        byte[]? d = (yc is null) ? null : Posta.Ac(oturumAnahtari, sid, Posta.YonYanit, Icd.UnitId, yc, out ys);
        if ((d is null) || (ys != sayac) || (d.Length != 3) || (d[0] != Posta.Ack) || (d[1] != duz[0]))
        {
            throw new PostaHatasi("Kartın güvenli yanıtı doğrulanamadı");
        }
        return (PostaSonucu)d[2];
    }

    /// <summary>SESSION_ID'yi (IN 14-17) okuyup gonderir (testler, betikler).</summary>
    public PostaSonucu Gonder(IModbusBaglanti m, ReadOnlySpan<byte> duz)
    {
        ArgumentNullException.ThrowIfNull(m);
        ushort[] s = m.InputOku(Icd.InSessionId, 4);
        ulong o = ((ulong)Cozucu.U32(s[0], s[1]) << 32) | Cozucu.U32(s[2], s[3]);
        return Gonder(m, o, duz);
    }
}

/// <summary>
/// Onceden paylasilan anahtar (PSK). Sirasiyla HANGAR_PSK_DOSYA ortam
/// degiskeni, sonra calisma dizininden, uygulama dizininden ve cagiran kaynak
/// dosyanin derlendigi dizinden (cikti repo disina alinsa da) yukari dogru
/// firmware/App/sec/secrets.h (.gitignore), yoksa secrets.example.h (herkese
/// acik ornek anahtar; simulator secrets.h'siz derlenirse onu kullanir).
/// </summary>
public sealed record OnPaylasimliAnahtar(byte[] Psk, string Kaynak, bool Ornek)
{
    public const string OrtamDegiskeni = "HANGAR_PSK_DOSYA";
    private static readonly string[] Klasor = ["firmware", "App", "sec"];

    /// <summary>secrets.example.h'deki herkese acik anahtar ("HANGAR-3-ORNEK-1").</summary>
    public static OnPaylasimliAnahtar OrnekAnahtar { get; } =
        new(Encoding.ASCII.GetBytes("HANGAR-3-ORNEK-1"), "yerleşik örnek anahtar", true);

    public static OnPaylasimliAnahtar Yukle([CallerFilePath] string kaynak = "")
    {
        string? dosya = Environment.GetEnvironmentVariable(OrtamDegiskeni);
        if (!string.IsNullOrEmpty(dosya))
        {
            return Oku(dosya, false);
        }
        foreach (string ad in new[] { "secrets.h", "secrets.example.h" })
        {
            string? yol = Bul(Environment.CurrentDirectory, ad) ?? Bul(AppContext.BaseDirectory, ad)
                          ?? (Path.IsPathRooted(kaynak) ? Bul(Path.GetDirectoryName(kaynak)!, ad) : null);
            if (yol is not null)
            {
                return Oku(yol, ad != "secrets.h");
            }
        }
        return OrnekAnahtar;
    }

    /// <summary>#define HNG_PSK { 0x.., ... } (16 bayt) satirini okur.</summary>
    public static OnPaylasimliAnahtar Oku(string yol, bool ornek)
    {
        string metin = File.ReadAllText(yol).Replace("\\\n", " ", StringComparison.Ordinal)
                                             .Replace("\\\r\n", " ", StringComparison.Ordinal);
        Match m = Regex.Match(metin, @"#define\s+HNG_PSK\s*\{([^}]*)\}");
        if (!m.Success)
        {
            throw new InvalidDataException($"{yol}: HNG_PSK bulunamadı");
        }
        byte[] psk = m.Groups[1].Value.Split([',', ' ', '\t', '\r', '\n'], StringSplitOptions.RemoveEmptyEntries)
                      .Select(x => Convert.ToByte(x, x.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? 16 : 10))
                      .ToArray();
        if (psk.Length != Posta.AnahtarBoyu)
        {
            throw new InvalidDataException($"{yol}: HNG_PSK 16 bayt olmalı ({psk.Length})");
        }
        return new OnPaylasimliAnahtar(psk, yol, ornek);
    }

    private static string? Bul(string baslangic, string ad)
    {
        for (DirectoryInfo? d = new(baslangic); d is not null; d = d.Parent)
        {
            string yol = Path.Combine([d.FullName, .. Klasor, ad]);
            if (File.Exists(yol))
            {
                return yol;
            }
        }
        return null;
    }
}
