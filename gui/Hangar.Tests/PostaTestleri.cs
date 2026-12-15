namespace Hangar.Tests;

/// <summary>
/// F7 posta kutusu: kartin (tests/host/test_posta.c) ve Python'un
/// (tools/hangar_guvenli.py) ortak vektoru. PSK 00..0F, SESSION_ID 01..08,
/// Unit ID 1, sayac 1, MODE_SET depo 1 mod 2.
/// </summary>
[TestFixture]
public class PostaTestleri
{
    private static readonly byte[] Psk = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15];
    private static readonly byte[] Sid = [1, 2, 3, 4, 5, 6, 7, 8];

    [Test]
    public void Oturum_anahtari_HKDF_SHA256_ile_kartla_ayni()
    {
        Assert.That(Convert.ToHexStringLower(Posta.Anahtar(Psk, Sid)), Is.EqualTo("7d988d5e4e1bc3f9af191e9419eaa355"));
        Assert.That(Posta.OturumBaytlari(0x0102030405060708UL), Is.EqualTo(Sid));
    }

    [Test]
    public void Nonce_ve_AAD_bicimi()
    {
        Assert.That(Convert.ToHexStringLower(Posta.Nonce(Sid, Posta.YonYanit, 0x01020304)),
                    Is.EqualTo("01020304050607" + "02" + "01020304"));
        Assert.That(Convert.ToHexStringLower(Posta.Aad(Sid, Posta.YonIstek, 7, 1)),
                    Is.EqualTo("01" + "01" + "00000007" + "01" + "0102030405060708"));
    }

    [Test]
    public void Istek_ve_yanit_vektoru_kartla_ayni()
    {
        byte[] k = Posta.Anahtar(Psk, Sid);
        byte[] istek = Posta.Muhurle(k, Sid, Posta.YonIstek, 1, 1, [0x40, 1, 2]);
        Assert.That(Convert.ToHexStringLower(istek), Is.EqualTo("010100000001429e746947909463db38e396e75000ae9975c1"));

        byte[] yanit = Convert.FromHexString("0102000000013b91bf79ca2a1438c1aa978771fdade2f8ca8f");
        Assert.That(Posta.Ac(k, Sid, Posta.YonYanit, 1, yanit, out uint sayac), Is.EqualTo(new byte[] { 0x80, 0x40, 0 }));
        Assert.That(sayac, Is.EqualTo(1));
    }

    [Test]
    public void Kurcalanan_yanlis_yonlu_veya_baska_birimli_cerceve_acilmaz()
    {
        byte[] k = Posta.Anahtar(Psk, Sid);
        byte[] c = Posta.Muhurle(k, Sid, Posta.YonIstek, 5, 1, [0x7F, 0]);
        Assert.That(Posta.Ac(k, Sid, Posta.YonIstek, 1, c, out _), Is.EqualTo(new byte[] { 0x7F, 0 }));
        for (int i = 0; i < c.Length; i++)
        {
            byte[] b = (byte[])c.Clone();
            b[i] ^= 0x01;
            Assert.That(Posta.Ac(k, Sid, Posta.YonIstek, 1, b, out _), Is.Null, $"bayt {i}");
        }
        Assert.That(Posta.Ac(k, Sid, Posta.YonYanit, 1, c, out _), Is.Null, "yon");
        Assert.That(Posta.Ac(k, Sid, Posta.YonIstek, 2, c, out _), Is.Null, "Unit ID (AAD)");
        Assert.That(Posta.Ac(k, [8, 7, 6, 5, 4, 3, 2, 1], Posta.YonIstek, 1, c, out _), Is.Null, "baska oturum");
        Assert.That(Posta.Ac(k, Sid, Posta.YonIstek, 1, c.AsSpan(0, Posta.CerceveAsgari - 1), out _), Is.Null, "kisa");
    }

    [Test]
    public void Paketle_ve_coz_buyuk_uclu_tek_boyda_sifirla_doldurur()
    {
        ushort[] r = Posta.Paketle([0x01, 0x02, 0x03]);
        Assert.That(r, Is.EqualTo(new ushort[] { 3, 0x0102, 0x0300 }));
        Assert.That(Posta.Coz(r), Is.EqualTo(new byte[] { 1, 2, 3 }));
        Assert.That(Posta.Coz(new ushort[] { 141, 0 }), Is.Null, "140'tan uzun");
        Assert.That(Posta.Coz(new ushort[] { 5, 0 }), Is.Null, "register yetmiyor");
    }

    [Test]
    public void Komut_metinleri_posta_kutusu_h_ile_ayni()
    {
        Assert.That(new SistemKomutu(SistemKomutTuru.EstopKaldir).PostaMetni(), Is.EqualTo(new byte[] { 0x7F, 0 }));
        Assert.That(new SistemKomutu(SistemKomutTuru.Mod, 2, 3).PostaMetni(), Is.EqualTo(new byte[] { 0x40, 2, 3 }));
        Assert.That(new SistemKomutu(SistemKomutTuru.Caps, 4, 0x0109).PostaMetni(), Is.EqualTo(new byte[] { 0x41, 4, 1, 9 }));
        Assert.That(new SistemKomutu(SistemKomutTuru.KaraKutu).PostaMetni(), Is.EqualTo(new byte[] { 0xA0, 1, 0, 0, 0, 0 }));
        Assert.That(new DispatcherKomutu(SiparisKomutu.UrunGetir, 5, 300).PostaMetni(),
                    Is.EqualTo(new byte[] { 0x10, 2, 5, 1, 44 }));
        Assert.That(new FiloUretKomutu(0xCAFEF00D).PostaMetni(), Is.EqualTo(new byte[] { 0xA1, 0xCA, 0xFE, 0xF0, 0x0D }));
    }

    [Test]
    public void PSK_secrets_h_bicimini_okur_hatali_boyu_reddeder()
    {
        string dosya = Path.GetTempFileName();
        try
        {
            File.WriteAllText(dosya, "#define HNG_PSK { 0x48, 0x41, 0x4E, 0x47, 0x41, 0x52, 0x2D, 0x33, \\\n" +
                                     "                  0x2D, 0x4F, 0x52, 0x4E, 0x45, 0x4B, 0x2D, 0x31 }\n");
            OnPaylasimliAnahtar a = OnPaylasimliAnahtar.Oku(dosya, true);
            Assert.That(a.Psk, Is.EqualTo(OnPaylasimliAnahtar.OrnekAnahtar.Psk));
            File.WriteAllText(dosya, "#define HNG_PSK { 0x01, 0x02 }\n");
            Assert.Throws<InvalidDataException>(() => OnPaylasimliAnahtar.Oku(dosya, false));
        }
        finally
        {
            File.Delete(dosya);
        }
    }
}
