using System.Diagnostics;
using System.Net;
using System.Net.Sockets;

namespace Hangar.Tests;

/// <summary>
/// tests/host/sim/modbus_sim'i (firmware'in regmap + modbus_pdu + policer +
/// fleet_gen + davranis kodu, TCP arkasinda) baslatir. Yol: HANGAR_SIM ortam
/// degiskeni veya build/host/modbus_sim(.exe). Bulunamazsa testler atlanir;
/// HANGAR_SIM verilmis ama dosya yoksa (CI) basarisiz olur. UDP (telemetri,
/// otobus aynasi) yalnizca port verilirse 127.0.0.1'e gonderilir; yoksa
/// kapali (0), boylece acik bir GUI'nin 5001/5002'sine karismaz.
/// </summary>
internal sealed class SimSureci : IDisposable
{
    public const uint Tohum = 12345;

    private static readonly string[] Adlar = ["modbus_sim.exe", "modbus_sim"];

    private readonly Process surec;

    private SimSureci(Process surec, int port)
    {
        this.surec = surec;
        Port = port;
    }

    public int Port { get; }

    public static SimSureci Baslat(int telemetriPortu = 0, int busPortu = 0, uint tohum = Tohum,
                                   int logPortu = 0, string ek = "")
    {
        string? yol = Environment.GetEnvironmentVariable("HANGAR_SIM");
        bool zorunlu = !string.IsNullOrEmpty(yol);
        if (!zorunlu)
        {
            string kok = DepoKoku.Bul();
            yol = Adlar
                .Select(a => Path.Combine(kok, "build", "host", a))
                .FirstOrDefault(File.Exists);
        }
        if ((yol is null) || !File.Exists(yol))
        {
            if (zorunlu)
            {
                Assert.Fail($"HANGAR_SIM={yol} bulunamadi");
            }
            Assert.Ignore("modbus_sim yok: once host testlerini derleyin (cmake --build build/host)");
        }

        int port = BosPort();
        Process p = new()
        {
            StartInfo = new ProcessStartInfo(yol!, $"{port} {tohum} --udp 127.0.0.1 --tlm {telemetriPortu} --bus {busPortu} --log {logPortu} {ek}")
            {
                RedirectStandardOutput = true,
                UseShellExecute = false,
                CreateNoWindow = true,
            },
        };
        p.Start();
        // "hazir" satiri gelene kadar okunur (oncesinde baska satir olabilir)
        DateTime son = DateTime.UtcNow.AddSeconds(5);
        string? okunan = null;
        while (DateTime.UtcNow < son)
        {
            Task<string?> satir = p.StandardOutput.ReadLineAsync();
            TimeSpan kalan = son - DateTime.UtcNow;
            if ((kalan <= TimeSpan.Zero) || !satir.Wait(kalan) || (satir.Result is null))
            {
                break;
            }
            okunan = satir.Result;
            if (okunan.Contains("hazir", StringComparison.Ordinal))
            {
                return new SimSureci(p, port);
            }
        }
        p.Kill();
        p.Dispose();
        Assert.Fail($"modbus_sim baslamadi: {okunan ?? "zaman asimi"}");
        return null!;
    }

    public void Dispose()
    {
        if (!surec.HasExited)
        {
            surec.Kill();
            surec.WaitForExit(2000);
        }
        surec.Dispose();
    }

    private static int BosPort()
    {
        TcpListener l = new(IPAddress.Loopback, 0);
        l.Start();
        int port = ((IPEndPoint)l.LocalEndpoint).Port;
        l.Stop();
        return port;
    }
}

/// <summary>EasyModbusBaglanti'nin gercek bir Modbus TCP sunucusuna karsi testleri.</summary>
[TestFixture]
[Category("Sim")]
[NonParallelizable]
public class SimulatorTestleri
{
    private SimSureci sim = null!;
    private EasyModbusBaglanti m = null!;
    private readonly PostaIstemcisi posta = new(OnPaylasimliAnahtar.Yukle());

    [OneTimeSetUp]
    public void SimBaslat() => sim = SimSureci.Baslat();

    [OneTimeTearDown]
    public void SimDurdur() => sim?.Dispose();

    [SetUp]
    public void Baglan()
    {
        m = new EasyModbusBaglanti();
        m.Baglan("127.0.0.1", sim.Port, 1000);
    }

    [TearDown]
    public void Kes()
    {
        m.Dispose();
        Thread.Sleep(250);      // policer kovasi dolsun (100/s, 20 patlama)
    }

    [Test]
    public void Sistem_blogu_tek_istekte_okunur()
    {
        SistemBilgisi s = Cozucu.Sistem(m.InputOku(0, Icd.InSistemBoyu));

        Assert.That(s.FwSurumu, Is.EqualTo(Icd.FwSurumu));
        Assert.That(s.Durum, Is.EqualTo(SistemDurumu.Run));
        Assert.That(s.RobotSayisi, Is.EqualTo(15));             // tohum 12345: 12 + 3 servis
        Assert.That(s.OturumKimligi, Is.Not.Zero, "F7: SESSION_ID rastgele (psa_generate_random)");
        Assert.That(s.SonReset, Is.EqualTo(ResetNedeni.Por));
    }

    [Test]
    public void Robot_tablosu_uc_istekte_okunur_ve_cozulur()
    {
        ushort[] alan = new ushort[Icd.InRobotBoyu];
        foreach ((int adres, int adet) in Icd.RobotOkumalari)
        {
            m.InputOku(adres, adet).CopyTo(alan, adres - Icd.InRobotTaban);
        }
        RobotKaydi[] r = Cozucu.Robotlar(alan, 15);

        // fleet_gen (F4): 3 TASIYICI, 2 YUKLEYICI (TESLIM yuvalarinda, C
        // deposu), 1 KONTROL (kontrol istasyonunda), sonra tekil tipler.
        Assert.That(r[0].Id, Is.EqualTo(0x10));
        Assert.That(r[0].Tip, Is.EqualTo(RobotTipi.Tasiyici));
        Assert.That(r[0].Yetenekler, Is.EqualTo(Yetenek.Move | Yetenek.Scan | Yetenek.Carry));
        Assert.That(r[3].Tip, Is.EqualTo(RobotTipi.Yukleyici));
        Assert.That(r[3].Depo, Is.EqualTo(2));
        Assert.That(r[5].Tip, Is.EqualTo(RobotTipi.Kontrol));
        // F6: son uc kimlik SERVIS robotu (is almaz, hatti dinler)
        for (int k = 12; k < 15; k++)
        {
            Assert.That(r[k].Tip, Is.EqualTo(RobotTipi.Servis));
            Assert.That(r[k].Yetenekler & Yetenek.Servis, Is.EqualTo(Yetenek.Servis));
        }
        for (int k = 0; k < r.Length; k++)
        {
            // Robotlar is yapip depolar arasinda gezer; konum haritanin
            // icinde ya da dis halkasinda (GIRIS, TESLIM) kalir.
            Assert.That(r[k].Id, Is.EqualTo(0x10 + k));
            Assert.That(r[k].BataryaYuzde, Is.InRange(1, 100));
            Assert.That(r[k].XMm, Is.InRange(-Harita.HucreMm, Harita.Sutun * Harita.HucreMm));
            Assert.That(r[k].YMm, Is.InRange(-Harita.HucreMm, Harita.Satir * Harita.HucreMm));
            Assert.That(r[k].ZMm, Is.InRange(0, 6000));
        }
    }

    [Test]
    public void Siparis_komutu_kabul_edilir_F4_bloklari_tutarli_okunur()
    {
        DispatcherOzeti once = Cozucu.Ozet(m.InputOku(Icd.InDspTaban, Icd.InDspBoyu));
        Assert.That(once.EnvanterTutarli, Is.True);
        Assert.That(once.UrunAktif, Is.GreaterThan(0));

        Assert.That(posta.Gonder(m, new DispatcherKomutu(SiparisKomutu.Siparis, 0, 30).PostaMetni()),
                    Is.EqualTo(PostaSonucu.Tamam));
        Assert.That(m.HoldingOku(Icd.HrOrderSku, Icd.HrSiparisSayisi), Is.EqualTo(new ushort[] { 0, 30, 0 }),
                    "COMMAND hep 0 okunur");

        DispatcherOzeti sonra = Cozucu.Ozet(m.InputOku(Icd.InDspTaban, Icd.InDspBoyu));
        Assert.That(sonra.KomutSayaci, Is.EqualTo(once.KomutSayaci + 1));
        Assert.That(sonra.SiparisAlinan + sonra.SiparisRed, Is.EqualTo(once.SiparisAlinan + once.SiparisRed + 1));

        SiparisKaydi[] siparisler = Cozucu.Siparisler(m.InputOku(Icd.InSiparisTaban, Icd.InSiparisBoyu));
        if (sonra.SonSonuc == KomutSonucu.Tamam)
        {
            SiparisKaydi s = siparisler.Single(k => k.Id == sonra.SonSiparis);
            Assert.That((s.Sku, s.Km), Is.EqualTo(((byte)0, (ushort)30)));
        }

        ushort[] urunAlani = new ushort[Icd.InUrunBoyu];
        foreach ((int adres, int adet) in Icd.UrunOkumalari)
        {
            m.InputOku(adres, adet).CopyTo(urunAlani, adres - Icd.InUrunTaban);
        }
        UrunKaydi[] urunler = Cozucu.Urunler(urunAlani);
        Assert.That(urunler, Has.Length.EqualTo(sonra.UrunAktif));
        Assert.That(urunler.Count(u => u.Durum == UrunDurumu.Rafta), Is.EqualTo(sonra.Rafta));

        IsKaydi[] isler = Cozucu.Isler(m.InputOku(Icd.InIsTaban, Icd.RegOkumaAzami));
        Assert.That(isler.All(j => j.Id != 0 && j.Durum != IsDurumu.Bos), Is.True);

        Assert.That(posta.Gonder(m, new DispatcherKomutu(SiparisKomutu.Siparis, Skular.Sayi, 10).PostaMetni()),
                    Is.EqualTo(PostaSonucu.Deger), "gecersiz SKU");
        ModbusIstisnasi e = Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(Icd.HrOrderSku, [0, 10, 1]))!;
        Assert.That(e.Kod, Is.EqualTo(Icd.HataAdres), "F7: duz yol kapali");
    }

    [Test]
    public void Yazilan_0xCAFE_negatif_degil_isaretsiz_okunur()
    {
        ushort[] eski = m.HoldingOku(0, Icd.HrSayisi);
        try
        {
            Assert.That(posta.Gonder(m, new FiloUretKomutu(0xCAFEF00D).PostaMetni()), Is.EqualTo(PostaSonucu.Tamam));
            Assert.That(m.HoldingOku(Icd.HrRngSeed, 2), Is.EqualTo(new ushort[] { 0xCAFE, 0xF00D }));
        }
        finally
        {
            posta.Gonder(m, new FiloUretKomutu(Cozucu.U32(eski[2], eski[3])).PostaMetni());
        }
        Assert.That(m.HoldingOku(0, Icd.HrSayisi), Is.EqualTo(eski));
    }

    [Test]
    public void Tohum_yazilinca_filo_yeniden_uretilir_eskisiyle_geri_gelir()
    {
        ushort[] eski = m.HoldingOku(Icd.HrRngSeed, 2);
        Assert.That(((uint)eski[0] << 16) | eski[1], Is.EqualTo(SimSureci.Tohum));
        try
        {
            posta.Gonder(m, new FiloUretKomutu(73).PostaMetni());
            Assert.That(Cozucu.Sistem(m.InputOku(0, Icd.InSistemBoyu)).RobotSayisi, Is.EqualTo(16));

            // 0: donanim RNG; register secilen (sifir olmayan) tohumu gosterir
            posta.Gonder(m, new FiloUretKomutu(0).PostaMetni());
            ushort[] secilen = m.HoldingOku(Icd.HrRngSeed, 2);
            Assert.That(((uint)secilen[0] << 16) | secilen[1], Is.Not.Zero);
            Assert.That(Cozucu.Sistem(m.InputOku(0, Icd.InSistemBoyu)).RobotSayisi, Is.InRange(12 + Icd.ServisRobotSayisi, 16));
        }
        finally
        {
            posta.Gonder(m, new FiloUretKomutu(Cozucu.U32(eski[0], eski[1])).PostaMetni());
        }
        Assert.That(Cozucu.Sistem(m.InputOku(0, Icd.InSistemBoyu)).RobotSayisi, Is.EqualTo(15));
    }

    [Test]
    public void Gecersiz_adres_02_ve_gecersiz_deger_03()
    {
        ModbusIstisnasi a = Assert.Throws<ModbusIstisnasi>(() => m.InputOku(22, 1))!;
        Assert.That(a.Kod, Is.EqualTo(Icd.HataAdres));
        Assert.That(a.Fonksiyon, Is.EqualTo(0x04));

        ModbusIstisnasi d = Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(Icd.HrTelemPeriodMs, [Icd.TelemPeriyotAsgari - 1]))!;
        Assert.That(d.Kod, Is.EqualTo(Icd.HataDeger));
        Assert.That(m.Bagli, Is.True, "exception baglantiyi koparmamali");
    }

    [Test]
    public void F7_posta_kutusu_replay_ve_kurcalamayi_reddeder()
    {
        Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(Icd.HrSysKomut, [3, 0, 0]))!.Kod,
                    Is.EqualTo(Icd.HataAdres), "duz sistem komutu kapali");
        byte[] mod = new SistemKomutu(SistemKomutTuru.Mod, 0, m.InputOku(Icd.InDepotModeA, 1)[0]).PostaMetni();
        Assert.That(posta.Gonder(m, mod), Is.EqualTo(PostaSonucu.Tamam));

        // Ayni sayacla tekrar: replay; biti degismis: etiket
        ushort[] s = m.InputOku(Icd.InSessionId, 4);
        byte[] sid = Posta.OturumBaytlari(((ulong)Cozucu.U32(s[0], s[1]) << 32) | Cozucu.U32(s[2], s[3]));
        byte[] k = Posta.Anahtar(OnPaylasimliAnahtar.Yukle().Psk, sid);
        byte[] tekrar = Posta.Muhurle(k, sid, Posta.YonIstek, posta.Sayac, Icd.UnitId, mod);
        ushort[] st = m.InputOku(Icd.InSecureStat, Icd.InSecureStatBoyu);
        Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(Icd.HrSecureReq, Posta.Paketle(tekrar)))!.Kod,
                    Is.EqualTo(Icd.HataDeger));
        byte[] bozuk = Posta.Muhurle(k, sid, Posta.YonIstek, posta.Sayac + 1, Icd.UnitId, mod);
        bozuk[7] ^= 1;
        Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(Icd.HrSecureReq, Posta.Paketle(bozuk)))!.Kod,
                    Is.EqualTo(Icd.HataDeger));
        ushort[] st2 = m.InputOku(Icd.InSecureStat, Icd.InSecureStatBoyu);
        Assert.That(Cozucu.U32(st2[Icd.GsReplay], st2[Icd.GsReplay + 1]),
                    Is.EqualTo(Cozucu.U32(st[Icd.GsReplay], st[Icd.GsReplay + 1]) + 1));
        Assert.That(Cozucu.U32(st2[Icd.GsEtiketHatasi], st2[Icd.GsEtiketHatasi + 1]),
                    Is.EqualTo(Cozucu.U32(st[Icd.GsEtiketHatasi], st[Icd.GsEtiketHatasi + 1]) + 1));
        Assert.That((PostaSonucu)st2[Icd.GsSonSonuc], Is.EqualTo(PostaSonucu.Etiket));
        Assert.That(posta.Gonder(m, mod), Is.EqualTo(PostaSonucu.Tamam), "reddedilenlerden sonra kabul");
    }

    [Test]
    public void Unit_id_yanlissa_0B_sessizce_0_donmez()
    {
        // EasyModbus tek basina bu cevaba 0 dondurur; sarmalayici yakalar.
        using EasyModbusBaglanti yanlis = new(unitId: 2);
        m.Kes();                                // sim en fazla 2 istemci kabul eder
        yanlis.Baglan("127.0.0.1", sim.Port, 1000);
        ModbusIstisnasi e = Assert.Throws<ModbusIstisnasi>(() => yanlis.InputOku(0, 1))!;
        Assert.That(e.Kod, Is.EqualTo(Icd.HataHedefYok));
    }

    [Test]
    public void Mesgul_06_yakalanir_hicbir_okuma_sahte_sifir_donmez()
    {
        int normal = 0;
        int mesgul = 0;
        for (int i = 0; i < 80; i++)
        {
            try
            {
                ushort[] r = m.InputOku(Icd.InFwVersion, 1);
                Assert.That(r[0], Is.EqualTo(Icd.FwSurumu), "06 cevabi veri sanildi");
                normal++;
            }
            catch (ModbusIstisnasi e) when (e.Kod == Icd.HataMesgul)
            {
                mesgul++;
            }
        }
        Assert.That(mesgul, Is.GreaterThan(0));
        Assert.That(normal, Is.GreaterThanOrEqualTo(20));
        Assert.That(m.Bagli, Is.True);
    }

    [Test]
    public void Ucuncu_istemci_reddedilir()
    {
        using EasyModbusBaglanti ikinci = new();
        using EasyModbusBaglanti ucuncu = new();
        ikinci.Baglan("127.0.0.1", sim.Port, 1000);
        Assert.That(ikinci.InputOku(0, 1), Is.EqualTo(new ushort[] { Icd.FwSurumu }));

        // Kartta (backlog 2) ucuncu SYN'e RST doner; simulatorde baglanti
        // kabul edilip hemen kapatilir. Iki durumda da BaglantiHatasi.
        Assert.Throws<BaglantiHatasi>(() =>
        {
            ucuncu.Baglan("127.0.0.1", sim.Port, 1000);
            ucuncu.InputOku(0, 1);
        });
        Assert.That(ucuncu.Bagli, Is.False);
    }

    [Test]
    public async Task Worker_uctan_uca_robotlari_okur_ve_ayar_yazar()
    {
        m.Kes();
        Toplayici t = new();
        await using ModbusWorker w = new(new EasyModbusBaglanti(), "127.0.0.1", sim.Port, t);
        w.Baslat();
        await BekleAsync(() => t.Son?.Robotlar.Count == 15 && t.Son.Ayarlar is not null);

        Anlik a = t.Son!;
        Assert.That(a.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(a.Sistem!.FwSurumu, Is.EqualTo(Icd.FwSurumu));
        Assert.That(a.SonGecikmeMs, Is.GreaterThan(0));
        // F7: simulatorde CRYP yok, oz test denenmedi, olcum yok (IN 2096-2127)
        KriptoOlcumu o = TaniCozucu.KriptoOlcumu(a.KriptoOlcumu)!;
        Assert.That((o.Durum, o.OzTest, o.OlcumVar), Is.EqualTo((CrypDurumu.Yok, KriptoOlcumu.OzTestYok, false)));

        // GUI'nin "Ayarlari yaz" dugmesi gibi yalnizca 0-1 (tohum 2-3'e dokunulmaz)
        ushort[] eski = [.. a.Ayarlar!];
        Assert.That(await w.Calistir(new HoldingYazKomutu(0, [250, 3])), Is.Null);
        await BekleAsync(() => t.Son?.Ayarlar?[0] == 250);
        Assert.That(t.Son!.Ayarlar!.Skip(2), Is.EqualTo(eski.Skip(2)), "tohum degismemeli");
        Assert.That(t.Son.Robotlar, Has.Count.EqualTo(15));
        Assert.That(await w.Calistir(new HoldingYazKomutu(0, eski[0..2])), Is.Null);
        Assert.That(await w.Calistir(new HoldingYazKomutu(0, [Icd.TelemPeriyotAsgari - 1])), Does.Contain("(03)"));
        Assert.That(t.Son!.IstisnaSayisi, Is.EqualTo(1));
    }

    internal static async Task BekleAsync(Func<bool> kosul, int ms = 3000)
    {
        DateTime son = DateTime.UtcNow.AddMilliseconds(ms);
        while (!kosul())
        {
            if (DateTime.UtcNow > son)
            {
                Assert.Fail("kosul zamaninda saglanmadi");
            }
            await Task.Delay(20);
        }
    }
}

/// <summary>
/// F3 kabul olcutu PC'de: simulator 16 robotu (tohum 73) 10 Hz yayinlar,
/// UdpDinleyici (GUI'nin haritasini besleyen sinif) hepsini alir.
/// </summary>
[TestFixture]
[Category("Sim")]
[NonParallelizable]
public class SimulatorUdpTestleri
{
    [Test]
    public async Task On_alti_robot_500_Hz_telemetri_ve_heartbeat_E_STOP_ile_durur()
    {
        int tlm = CerceveTestleri.BosUdpPort();
        int bus = CerceveTestleri.BosUdpPort();
        using UdpDinleyici d = new(tlm, bus, System.Net.IPAddress.Loopback, new TelemetriDogrulayici());
        d.Baslat();
        Assert.That(d.Anlik().Hata, Is.Null);
        using SimSureci sim = SimSureci.Baslat(tlm, bus, 73);

        // F7: oturum anahtari gelmeden telemetri gosterilmez (GMAC dogrulanamaz)
        await SimulatorTestleri.BekleAsync(() => d.Anlik().OturumBekleyenTelemetri >= 3, 3000);
        Assert.That(d.Anlik().TelemetriSayisi, Is.Zero);
        Assert.That(d.Anlik().Robotlar, Is.Empty);

        // Worker'in goruntusu AnaForm.Goster'deki gibi dinleyiciye oturumu verir
        Toplayici t = new() { Ilet = x => d.OturumAyarla(x.TelemetriOturumu) };
        await using ModbusWorker w = new(new EasyModbusBaglanti(), "127.0.0.1", sim.Port, t);
        w.Baslat();
        await SimulatorTestleri.BekleAsync(() => d.Anlik().TelemetriSayisi >= 25, 8000);
        UdpAnlik a = d.Anlik();
        Assert.That(a.GmacOturumu, Is.True);
        Assert.That(a.GmacHatasi + a.EtiketsizTelemetri, Is.Zero, "simulatorun butun telemetrisi GMAC'li ve tutmali");
        Assert.That(a.Robotlar, Has.Count.EqualTo(16));
        // Varsayilan 2 ms (500 Hz): robotun her adimi
        double hz = 1000.0 / Icd.TelemPeriyotVarsayilan;
        Assert.That(a.TelemetriHz, Is.InRange(0.8 * hz, 1.1 * hz));
        Assert.That(a.SiraBoslugu, Is.Zero);
        Assert.That(a.CrcHatasi + a.DigerHata, Is.Zero);
        Assert.That(a.CanliRobotSayisi, Is.EqualTo(16));
        Assert.That(a.Robotlar.Select(r => (int)r.Id), Is.EqualTo(Enumerable.Range(0x10, 16)));
        foreach (TelemetriKaydi r in a.Robotlar)
        {
            Assert.That(r.YMm, Is.InRange(-Harita.HucreMm, Harita.Satir * Harita.HucreMm), $"robot {r.Id:X2}");
            Assert.That(r.XMm, Is.InRange(-Harita.HucreMm, Harita.Sutun * Harita.HucreMm));
            Assert.That(r.ZMm, Is.InRange(0, 6000));
        }

        Assert.That(t.Son?.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(await w.Calistir(ModbusKomut.EstopKur), Is.Null);
        await SimulatorTestleri.BekleAsync(() => d.Anlik().EstopSayisi >= 1);
        long sira = d.Anlik().TelemetriSayisi;
        await SimulatorTestleri.BekleAsync(() => d.Anlik().TelemetriSayisi >= sira + 2);
        Assert.That(d.Anlik().Robotlar.All(r => r.Durum == RobotDurumu.Stopped && r.VxMmS == 0 && r.VyMmS == 0 && r.VzMmS == 0),
                    Is.True, "E-STOP'tan sonra butun robotlar DURDU ve hizi 0 olmali");
    }
}

/// <summary>E-STOP ayri bir simulatorde denenir (E-STOP kalicidir).</summary>
[TestFixture]
[Category("Sim")]
[NonParallelizable]
public class SimulatorEstopTestleri
{
    [Test]
    public async Task Estop_kurulur_ESTOP_durumu_gorulur_Modbus_ile_kaldirilamaz()
    {
        using SimSureci sim = SimSureci.Baslat();
        Toplayici t = new();
        await using ModbusWorker w = new(new EasyModbusBaglanti(), "127.0.0.1", sim.Port, t);
        w.Baslat();
        await SimulatorTestleri.BekleAsync(() => t.Son?.Sistem?.Durum == SistemDurumu.Run);

        Assert.That(await w.Calistir(ModbusKomut.EstopKur), Is.Null);
        await SimulatorTestleri.BekleAsync(() => t.Son?.Sistem?.Durum == SistemDurumu.Estop);
        await SimulatorTestleri.BekleAsync(() => t.Son?.DiscreteGirisler?[Icd.DiEstopActive] == true);

        string? kaldir = await w.Calistir(new CoilYazKomutu(Icd.CoilEstopEngage, false));
        Assert.That(kaldir, Does.Contain("(03)"));
        Assert.That(t.Son!.Sistem!.Durum, Is.EqualTo(SistemDurumu.Estop));
    }
}
