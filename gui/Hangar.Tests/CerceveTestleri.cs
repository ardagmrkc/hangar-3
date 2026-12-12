using System.Net;
using System.Net.Sockets;
using System.Text;

namespace Hangar.Tests;

/// <summary>
/// HANGAR cercevesi, TELEMETRY kaydi ve UdpDinleyici. Altin ornekler
/// firmware testleriyle (tests/host/test_telemetri.c) ve dokumanla aynidir.
/// </summary>
[TestFixture]
public class CerceveTestleri
{
    /// <summary>Dokuman: "Ornek otobus E-STOP'u (SEQ 42, payload 00 = global)".</summary>
    private static readonly byte[] DokumanEstop =
        Convert.FromHexString("A55A027F01FF0000002A000100EE34");

    /// <summary>test_telemetri.c test_robot_kaydi_bayt_duzeni ile ayni 26 bayt.</summary>
    private static readonly byte[] AltinKayit =
        Convert.FromHexString("1A01" + "0000A410" + "FFFFF060" + "000005DC" + "FA24" + "0000" + "01F4" + "5700" + "1234" + "0007");

    [Test]
    public void Crc16_kontrol_degeri() =>
        Assert.That(CerceveCozucu.Crc16(Encoding.ASCII.GetBytes("123456789")), Is.EqualTo(0x29B1));

    [Test]
    public void Dokumandaki_estop_cozulur()
    {
        Assert.That(CerceveCozucu.Coz(DokumanEstop, out Cerceve? c), Is.EqualTo(CerceveHatasi.Yok));
        Assert.That(c!.Tip, Is.EqualTo(MesajTipi.Estop));
        Assert.That(c.Kaynak, Is.EqualTo(Icd.DugumStm32));
        Assert.That(c.Hedef, Is.EqualTo(Icd.HedefHerkes));
        Assert.That(c.Sira, Is.EqualTo(42));
        Assert.That(c.Yuk, Is.EqualTo(new byte[] { 0x00 }));
    }

    [Test]
    public void Kodla_dokumandaki_baytlari_uretir() =>
        Assert.That(CerceveCozucu.Kodla(MesajTipi.Estop, Icd.DugumStm32, Icd.HedefHerkes, 42, [0x00]),
                    Is.EqualTo(DokumanEstop));

    [Test]
    public void Altin_robot_kaydi_isaretli_alanlarla_cozulur()
    {
        TelemetriKaydi r = TelemetriCozucu.Coz(AltinKayit)[0];
        Assert.That(r, Is.EqualTo(new TelemetriKaydi(0x1A, RobotDurumu.Moving, 42000, -4000, 1500,
                                                     -1500, 0, 500, 87, 0, 0x1234, 7)));
    }

    [Test]
    public void On_alti_robotluk_telemetri_416_bayt()
    {
        byte[] yuk = [.. Enumerable.Repeat(AltinKayit, Icd.AzamiRobot).SelectMany(x => x)];
        byte[] c = CerceveCozucu.Kodla(MesajTipi.Telemetry, Icd.DugumStm32, Icd.DugumPc, 513, yuk);
        Assert.That(c, Has.Length.EqualTo(430));
        Assert.That(CerceveCozucu.Coz(c, out Cerceve? cc), Is.EqualTo(CerceveHatasi.Yok));
        Assert.That(TelemetriCozucu.Coz(cc!.Yuk), Has.Length.EqualTo(16));
    }

    [Test]
    public void Bozuk_cerceveler_ayirt_edilir()
    {
        byte[] crc = (byte[])DokumanEstop.Clone();
        crc[^1] ^= 0xFF;
        byte[] sync = (byte[])DokumanEstop.Clone();
        sync[0] = 0x00;
        byte[] surum = CerceveCozucu.Kodla(MesajTipi.Estop, 1, 0xFF, 1, [0]);
        surum[2] = 0x03;

        Assert.That(CerceveCozucu.Coz(crc, out _), Is.EqualTo(CerceveHatasi.Crc));
        Assert.That(CerceveCozucu.Coz(sync, out _), Is.EqualTo(CerceveHatasi.Sync));
        Assert.That(CerceveCozucu.Coz(surum, out _), Is.EqualTo(CerceveHatasi.Surum));
        Assert.That(CerceveCozucu.Coz(DokumanEstop.AsSpan(0, 13), out _), Is.EqualTo(CerceveHatasi.Kisa));
        Assert.That(CerceveCozucu.Coz(DokumanEstop.AsSpan(0, 14), out _), Is.EqualTo(CerceveHatasi.Boy));

        // AUTH bayragi: CRC'den sonra 16 bayt etiket beklenir (F7)
        byte[] auth = (byte[])DokumanEstop.Clone();
        auth[6] = Icd.BayrakAuth;
        Assert.That(CerceveCozucu.Coz(auth, out _), Is.EqualTo(CerceveHatasi.Boy));
    }

    [Test]
    public void Dinleyici_sayaclari_sira_boslugu_ve_crc()
    {
        using UdpDinleyici d = new(0, 0, IPAddress.Loopback);   // Baslat cagrilmaz: soket yok
        byte[] Tlm(ushort sira) => CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, sira, AltinKayit);

        d.Isle(Tlm(10), true);
        d.Isle(Tlm(11), true);
        d.Isle(Tlm(14), true);                  // 12, 13 kayip
        d.Isle(DokumanEstop, false);
        byte[] bozuk = (byte[])DokumanEstop.Clone();
        bozuk[^1] ^= 1;
        d.Isle(bozuk, false);
        d.Isle(CerceveCozucu.Kodla(MesajTipi.Heartbeat, 0x13, 1, 0, [2, 87, 0, 0]), false);
        d.Isle([1, 2, 3], false);

        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.EqualTo(3));
        Assert.That(a.SiraBoslugu, Is.EqualTo(2));
        Assert.That(a.CrcHatasi, Is.EqualTo(1));
        Assert.That(a.DigerHata, Is.EqualTo(1));
        Assert.That(a.BusSayisi, Is.EqualTo(2));
        Assert.That(a.HeartbeatSayisi, Is.EqualTo(1));
        Assert.That(a.CanliRobotSayisi, Is.EqualTo(1));
        Assert.That(a.EstopSayisi, Is.EqualTo(1));
        Assert.That(a.Robotlar, Has.Count.EqualTo(1));
        Assert.That(a.Robotlar[0].YMm, Is.EqualTo(-4000));
    }

    [Test]
    public void Dinleyici_sira_tasmasini_bosluk_saymaz()
    {
        using UdpDinleyici d = new(0, 0, IPAddress.Loopback);
        d.Isle(CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, 0xFFFF, AltinKayit), true);
        d.Isle(CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, 0x0000, AltinKayit), true);
        Assert.That(d.Anlik().SiraBoslugu, Is.Zero);
    }

    [Test]
    public void Dinleyici_yalnizca_secilen_kaynaktan_kabul_eder()
    {
        using UdpDinleyici d = new(0, 0, IPAddress.Loopback);
        byte[] Tlm(ushort sira) => CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, sira, AltinKayit);
        IPAddress kart = IPAddress.Parse("192.168.10.2");
        d.KaynakSec(kart);

        // Ayni PC'deki modbus_sim (127.0.0.1) karta karismaz.
        d.Isle(Tlm(1), true, IPAddress.Loopback);
        d.Isle(CerceveCozucu.Kodla(MesajTipi.Heartbeat, 0x13, 1, 0, [2, 87, 0, 0]), false, IPAddress.Loopback);
        UdpAnlik a = d.Anlik();
        Assert.That(a.TelemetriSayisi + a.BusSayisi, Is.Zero);
        Assert.That(a.Robotlar, Is.Empty);
        Assert.That(a.YabanciPaket, Is.EqualTo(2));
        Assert.That(a.SonYabanciKaynak, Is.EqualTo("127.0.0.1"));
        Assert.That(a.SonYabanciYasiMs, Is.LessThan(1000));
        Assert.That(a.BeklenenKaynak, Is.EqualTo("192.168.10.2"));

        // Karttan gelen (IPv4-mapped bicimde de) kabul edilir.
        d.Isle(Tlm(50), true, kart);
        d.Isle(Tlm(51), true, IPAddress.Parse("::ffff:192.168.10.2"));
        a = d.Anlik();
        Assert.That(a.TelemetriSayisi, Is.EqualTo(2));
        Assert.That(a.Robotlar, Has.Count.EqualTo(1));
        Assert.That(a.SiraBoslugu, Is.Zero);

        // Kaynak degisince eski robotlar ve sira takibi silinir.
        d.KaynakSec(IPAddress.Loopback);
        a = d.Anlik();
        Assert.That(a.Robotlar, Is.Empty);
        Assert.That(a.YabanciPaket, Is.Zero);
        Assert.That(a.SonTelemetriYasiMs, Is.EqualTo(double.PositiveInfinity));
        d.Isle(Tlm(7), true, IPAddress.Loopback);
        Assert.That(d.Anlik().SiraBoslugu, Is.Zero, "yeni kaynagin ilk sirasi bosluk sayilmaz");

        // null: herkes kabul (gonderen verilmezse de denetim yok)
        d.KaynakSec(null);
        d.Isle(Tlm(8), true, kart);
        d.Isle(Tlm(9), true);
        Assert.That(d.Anlik().TelemetriSayisi, Is.EqualTo(5));
    }

    [Test]
    public async Task Dinleyici_gercek_soketten_alir_ve_tutulan_portu_bildirir()
    {
        int tlm = BosUdpPort();
        int bus = BosUdpPort();
        using UdpDinleyici d = new(tlm, bus, IPAddress.Loopback);
        d.Baslat();
        using UdpClient gonderen = new();
        gonderen.Send(CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, 1, AltinKayit), new IPEndPoint(IPAddress.Loopback, tlm));
        gonderen.Send(DokumanEstop, new IPEndPoint(IPAddress.Loopback, bus));
        await SimulatorTestleri.BekleAsync(() => d.Anlik().TelemetriSayisi == 1 && d.Anlik().EstopSayisi == 1);

        // Soketten gelen paketin gonderen adresi de denetlenir.
        d.KaynakSec(IPAddress.Parse("192.0.2.1"));
        gonderen.Send(CerceveCozucu.Kodla(MesajTipi.Telemetry, 1, 0, 2, AltinKayit), new IPEndPoint(IPAddress.Loopback, tlm));
        await SimulatorTestleri.BekleAsync(() => d.Anlik().YabanciPaket == 1);
        Assert.That(d.Anlik().TelemetriSayisi, Is.EqualTo(1));
        Assert.That(d.Anlik().SonYabanciKaynak, Is.EqualTo("127.0.0.1"));

        using UdpDinleyici ikinci = new(tlm, bus, IPAddress.Loopback);
        ikinci.Baslat();
        string? hata = ikinci.Anlik().Hata;
        Assert.That(hata, Does.Contain($"UDP {tlm} "));
        Assert.That(hata, Does.Contain($"UDP {bus} "));
    }

    internal static int BosUdpPort()
    {
        using UdpClient u = new(new IPEndPoint(IPAddress.Loopback, 0));
        return ((IPEndPoint)u.Client.LocalEndPoint!).Port;
    }
}
