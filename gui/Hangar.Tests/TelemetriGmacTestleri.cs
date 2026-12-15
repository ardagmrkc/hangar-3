using System.Net;
using Hangar.Core;
using NUnit.Framework;

namespace Hangar.Tests;

/// <summary>
/// F7 telemetri GMAC (firmware/App/sec/oturum.h madde 5): ortak vektor
/// (tests/host/test_posta.c, tools/hangar_guvenli.py), SEQ -> 32 bit sayac,
/// UdpDinleyici'nin etiketi tutmayan cerceveyi gostermemesi ve saymasi
/// (dokuman deney 12), ModbusWorker'in oturumu UdpDinleyici'ye vermesi.
/// </summary>
[TestFixture]
public class TelemetriGmacTestleri
{
    private static readonly byte[] Psk = [.. Enumerable.Range(0, 16).Select(i => (byte)i)];
    private const ulong Sid = 0x0102030405060708UL;
    private static readonly byte[] Anahtar = Posta.Anahtar(Psk, Posta.OturumBaytlari(Sid));

    private static readonly byte[] AltinKayit =
        Convert.FromHexString("1A01" + "0000A410" + "FFFFF060" + "000005DC" + "FA24" + "0000" + "01F4" + "5700" + "1234" + "0007");

    private static byte[] Tlm(uint sayac, byte[]? anahtar = null, ulong sid = Sid) =>
        TelemetriDogrulayici.Etiketle(anahtar ?? Anahtar, sid, sayac,
                                      CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, (ushort)sayac, AltinKayit));

    private static UdpDinleyici Dinleyici(uint sonraki = 0)
    {
        UdpDinleyici d = new(0, 0, IPAddress.Loopback, new TelemetriDogrulayici());
        d.OturumAyarla(new TelemetriOturumu(Sid, Anahtar, sonraki));
        return d;
    }

    [Test]
    public void C_ve_Python_ile_ayni_etiket()
    {
        // test_posta.c test_telemetri_gmac: cerceve 0..29, sayac 0x00010002
        byte[] c = [.. Enumerable.Range(0, 30).Select(i => (byte)i),
                    .. Convert.FromHexString("88347855E73318D9984AE8CBD13282FC")];
        using TelemetriDogrulayici d = new();
        d.OturumAyarla(new TelemetriOturumu(Sid, Anahtar, 0x00010003));
        Assert.That(d.Dogrula(c, Icd.BayrakAuth, 0x0002), Is.EqualTo(TelemetriDogrulama.Tamam));
        c[5] ^= 1;
        Assert.That(d.Dogrula(c, Icd.BayrakAuth, 0x0002), Is.EqualTo(TelemetriDogrulama.Etiket));
    }

    [TestCase(0x0001FFFFu, (ushort)0x0000, 0x00020000u)]
    [TestCase(0x00020001u, (ushort)0xFFFF, 0x0001FFFFu)]
    [TestCase(0x00050000u, (ushort)0x0000, 0x00050000u)]
    [TestCase(0x00050000u, (ushort)0x7FFF, 0x00057FFFu)]
    [TestCase(0x00050000u, (ushort)0x8000, 0x00048000u)]
    [TestCase(0u, (ushort)0xFFFF, 0xFFFFFFFFu)]
    public void Seq_en_yakin_32_bit_sayaca_tamamlanir(uint referans, ushort sira, uint beklenen) =>
        Assert.That(TelemetriDogrulayici.Sayac(referans, sira), Is.EqualTo(beklenen));

    [Test]
    public void Etiketle_AUTH_koyar_CRC_yi_yeniler_cerceve_cozulur()
    {
        byte[] c = Tlm(7);
        Assert.That(c, Has.Length.EqualTo(Icd.BaslikBoyu + 26 + Icd.CrcBoyu + Icd.EtiketBoyu));
        Assert.That(CerceveCozucu.Coz(c, out Cerceve? cc), Is.EqualTo(CerceveHatasi.Yok));
        Assert.That(cc!.Bayraklar, Is.EqualTo(Icd.BayrakAuth));
        Assert.That(cc.Sira, Is.EqualTo(7));
    }

    [Test]
    public void Dogrulanan_telemetri_gosterilir_SEQ_tasmasi_ust_kismi_ilerletir()
    {
        using UdpDinleyici d = Dinleyici(0x0003FFFE);
        for (uint s = 0x0003FFFE; s < 0x00040003; s++)
        {
            d.Isle(Tlm(s), true);
        }
        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.EqualTo(5));
        Assert.That(a.GmacHatasi, Is.Zero);
        Assert.That(a.SiraBoslugu, Is.Zero);
        Assert.That(a.Robotlar, Has.Count.EqualTo(1));
        Assert.That(a.GmacDenetimi && a.GmacOturumu, Is.True);
    }

    [Test]
    public void Kurcalanan_cerceve_gosterilmez_GMAC_hatasi_sayilir()
    {
        using UdpDinleyici d = Dinleyici(10);
        d.Isle(Tlm(10), true);

        // Saldirgan konumu degistirip CRC'yi yeniler: CRC tutar, etiket tutmaz
        byte[] k = Tlm(11);
        k[Icd.BaslikBoyu + 2] ^= 0x40;
        int n = k.Length - Icd.EtiketBoyu;
        System.Buffers.Binary.BinaryPrimitives.WriteUInt16BigEndian(
            k.AsSpan(n - Icd.CrcBoyu), CerceveCozucu.Crc16(k.AsSpan(2, n - Icd.CrcBoyu - 2)));
        d.Isle(k, true);

        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.EqualTo(1));
        Assert.That(a.GmacHatasi, Is.EqualTo(1));
        Assert.That(a.CrcHatasi, Is.Zero);
        Assert.That(a.SonReddedilenYasiMs, Is.LessThan(1000));
        Assert.That(a.Robotlar[0].XMm, Is.EqualTo(0xA410), "kurcalanmis konum gosterilmemeli");
    }

    [Test]
    public void Etiketsiz_yanlis_anahtarli_eski_oturumlu_ve_yeniden_oynatilan_reddedilir()
    {
        using UdpDinleyici d = Dinleyici(100);
        d.Isle(CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, 100, AltinKayit), true);   // AUTH yok
        d.Isle(Tlm(100, Posta.Anahtar(new byte[16], Posta.OturumBaytlari(Sid))), true); // baska PSK
        d.Isle(Tlm(100, Posta.Anahtar(Psk, Posta.OturumBaytlari(Sid + 1)), Sid + 1), true); // eski oturum
        d.Isle(Tlm(100 + 0x10000), true);   // ayni SEQ, 65536 cerceve sonraki sayac: etiket tutmaz

        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.Zero);
        Assert.That(a.EtiketsizTelemetri, Is.EqualTo(1));
        Assert.That(a.GmacHatasi, Is.EqualTo(3));
        Assert.That(a.Robotlar, Is.Empty);
    }

    [Test]
    public void Oturum_yokken_gosterilmez_kaynak_degisince_oturum_unutulur()
    {
        using UdpDinleyici d = new(0, 0, IPAddress.Loopback, new TelemetriDogrulayici());
        d.Isle(Tlm(1), true);
        Assert.That(d.Anlik().OturumBekleyenTelemetri, Is.EqualTo(1));
        Assert.That(d.Anlik().TelemetriSayisi, Is.Zero);

        d.OturumAyarla(new TelemetriOturumu(Sid, Anahtar, 2));
        d.Isle(Tlm(2), true);
        Assert.That(d.Anlik().TelemetriSayisi, Is.EqualTo(1));

        d.KaynakSec(IPAddress.Parse("192.168.10.2"));
        d.Isle(Tlm(3), true);
        Assert.That(d.Anlik().GmacOturumu, Is.False);
        Assert.That(d.Anlik().OturumBekleyenTelemetri, Is.EqualTo(1));
    }

    [Test]
    public void Uzun_kesintiden_sonra_kartin_sayaciyla_yeniden_esitlenir()
    {
        using UdpDinleyici d = Dinleyici(5);
        d.Isle(Tlm(5), true);
        // GUI 40000 cerceve kacirdi (> 32767): tahmin tutmaz, kartin bildirdigi sayac tutar
        d.OturumAyarla(new TelemetriOturumu(Sid, Anahtar, 40006));
        d.Isle(Tlm(40006), true);
        d.Isle(Tlm(40007), true);
        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.EqualTo(3));
        Assert.That(a.GmacHatasi, Is.Zero);
    }

    [Test]
    public void Yeni_oturum_yeni_anahtar()
    {
        using UdpDinleyici d = Dinleyici(0);
        d.Isle(Tlm(0), true);
        ulong yeni = Sid ^ 0xFF;
        byte[] k = Posta.Anahtar(Psk, Posta.OturumBaytlari(yeni));
        d.Isle(Tlm(0, k, yeni), true);                          // kart yeniden basladi, GUI henuz bilmiyor
        d.OturumAyarla(new TelemetriOturumu(yeni, k, 1));
        d.Isle(Tlm(1, k, yeni), true);
        d.Isle(Tlm(2), true);                                   // eski oturumdan yakalanmis cerceve
        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.EqualTo(2));
        Assert.That(a.GmacHatasi, Is.EqualTo(2));
    }

    [Test]
    public void Worker_oturumu_ve_kartin_telemetri_sayacini_verir()
    {
        SahteBaglanti sahte = new();
        Toplayici t = new();
        using UdpDinleyici d = new(0, 0, IPAddress.Loopback, new TelemetriDogrulayici());
        Toplayici ileten = new() { Ilet = a => { t.Report(a); d.OturumAyarla(a.TelemetriOturumu); } };
        ModbusWorker w = new(sahte, "192.168.10.2", 502, ileten, SahteBaglanti.Anahtar);
        sahte.Input[Icd.InSecureStat + Icd.GsTlmSayac] = 0x0002;
        sahte.Input[Icd.InSecureStat + Icd.GsTlmSayac + 1] = 0x0010;
        for (long z = 0; z <= 200; z += 10)
        {
            w.Tur(z);
        }

        TelemetriOturumu o = t.Son!.TelemetriOturumu!;
        ulong sid = 0;
        for (int i = 0; i < 4; i++)
        {
            sid = (sid << 16) | sahte.Input[Icd.InSessionId + i];
        }
        Assert.That(o.Kimlik, Is.EqualTo(sid));
        Assert.That(o.SonrakiSayac, Is.EqualTo(0x00020010u));
        Assert.That(o.Anahtar, Is.EqualTo(Posta.Anahtar(SahteBaglanti.Anahtar.Psk, Posta.OturumBaytlari(sid))));
        Assert.That(t.Son.PostaSayaclari, Has.Count.EqualTo(Icd.InSecureStatBoyu));

        d.Isle(Tlm(0x0002000F, o.Anahtar, sid), true);
        Assert.That(d.Anlik().TelemetriSayisi, Is.EqualTo(1));
    }

    [Test]
    public void F7_oncesi_kartta_sayac_okunamazsa_oturum_verilmez_hata_yazilmaz()
    {
        SahteBaglanti sahte = new()
        {
            Hata = k => k == $"FC04 {Icd.InSecureStat} {Icd.InSecureStatBoyu}" ? new ModbusIstisnasi(0x04, Icd.HataAdres) : null,
        };
        Toplayici t = new();
        ModbusWorker w = new(sahte, "192.168.10.2", 502, t, SahteBaglanti.Anahtar);
        for (long z = 0; z <= 200; z += 10)
        {
            w.Tur(z);
        }
        Assert.That(t.Son!.TelemetriOturumu, Is.Null);
        Assert.That(t.Son.SonHata, Is.Null);
        Assert.That(t.Son.IstisnaSayisi, Is.EqualTo(1));
    }
}
