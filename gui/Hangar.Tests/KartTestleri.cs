namespace Hangar.Tests;

/// <summary>
/// Kart ustunde (HIL) kabul testleri. Yalnizca HANGAR_KART_IP ortam degiskeni
/// verilince kosar, yoksa atlanir:
///   $env:HANGAR_KART_IP = "192.168.10.2"; dotnet test --filter TestCategory=HIL
/// E-STOP testi ayrica HANGAR_KART_ESTOP=1 ister (kart resetlenene kadar ESTOP'ta kalir).
/// </summary>
[TestFixture]
[Category("HIL")]
[NonParallelizable]
public class KartTestleri
{
    private string ip = string.Empty;
    private EasyModbusBaglanti m = null!;

    [OneTimeSetUp]
    public void KartVarMi()
    {
        ip = Environment.GetEnvironmentVariable("HANGAR_KART_IP") ?? string.Empty;
        if (ip.Length == 0)
        {
            Assert.Ignore("HANGAR_KART_IP verilmedi; kart testleri atlandi");
        }
    }

    [SetUp]
    public void Baglan()
    {
        m = new EasyModbusBaglanti();
        m.Baglan(ip, Icd.TcpPort, 2000);
    }

    [TearDown]
    public void Kes()
    {
        m.Dispose();
        Thread.Sleep(300);
    }

    [Test]
    public void Sistem_blogu_ICD_ile_tutarli()
    {
        SistemBilgisi s = Cozucu.Sistem(m.InputOku(0, Icd.InSistemBoyu));
        TestContext.Out.WriteLine($"FW 0x{s.FwSurumu:X4}, {s.Durum}, {s.CalismaS} s, {s.RobotSayisi} robot, " +
                                  $"SESSION_ID {s.OturumKimligi:X16}, reset {s.SonReset}, bos tampon {s.MinBosTampon}");

        Assert.That(s.FwSurumu, Is.EqualTo(Icd.FwSurumu));
        Assert.That(s.Durum, Is.AnyOf(SistemDurumu.Run, SistemDurumu.Estop));
        Assert.That(s.RobotSayisi, Is.InRange(12, 16));
        Assert.That(s.OturumKimligi, Is.Not.Zero);
        Assert.That(Enum.IsDefined(s.SonReset), Is.True);
        Assert.That(s.MinBosTampon, Is.GreaterThan(0));
    }

    [Test]
    public void Robot_tablosu_ICD_ile_tutarli()
    {
        int n = m.InputOku(Icd.InRobotCount, 1)[0];
        ushort[] alan = new ushort[Icd.InRobotBoyu];
        foreach ((int adres, int adet) in Icd.RobotOkumalari)
        {
            m.InputOku(adres, adet).CopyTo(alan, adres - Icd.InRobotTaban);
        }
        RobotKaydi[] r = Cozucu.Robotlar(alan, n);
        for (int k = 0; k < r.Length; k++)
        {
            Assert.That(r[k].Id, Is.EqualTo(0x10 + k));
            Assert.That(Enum.IsDefined(r[k].Tip), Is.True);
            Assert.That(r[k].Depo, Is.LessThan(3));
            Assert.That(r[k].BataryaYuzde, Is.InRange(0, 100));
            Assert.That(r[k].EtkinYetenekler & ~r[k].Yetenekler, Is.EqualTo(Yetenek.Yok));
        }
        Assert.That(alan.Skip(n * Icd.RobotBlokBoyu).All(v => v == 0), Is.True, "filo disi bloklar sifir olmali");
        // F4: YUKLEYICI'ler TESLIM yuvalarinda (C deposu), KONTROL istasyonunda.
        Assert.That(r.Where(x => x.Tip == RobotTipi.Yukleyici).Select(x => (int)x.Depo), Is.All.EqualTo(2));
        Assert.That(r.Count(x => x.Tip == RobotTipi.Kontrol), Is.EqualTo(1));
    }

    [Test]
    public void FC16_yazilir_FC03_ile_geri_okunur_ve_eski_hali_yazilir()
    {
        ushort[] eski = m.HoldingOku(0, Icd.HrSayisi);
        try
        {
            m.HoldingYaz(0, [250, 3]);
            Assert.That(m.HoldingOku(0, Icd.HrSayisi), Is.EqualTo(new ushort[] { 250, 3, eski[2], eski[3] }));
            // F7: RNG_SEED duz yoldan yazilamaz, dort register'lik yazim atomik reddedilir
            Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(0, [100, 2, 0xCAFE, 0xF00D]))!.Kod,
                        Is.EqualTo(Icd.HataAdres));
        }
        finally
        {
            m.HoldingYaz(0, eski[..2]);
        }
        Assert.That(m.HoldingOku(0, Icd.HrSayisi), Is.EqualTo(eski));
    }

    [Test]
    public void F7_posta_kutusu_kartin_PSK_si_ile_kabul_edilir()
    {
        PostaIstemcisi posta = new(OnPaylasimliAnahtar.Yukle());
        ushort mod = m.InputOku(Icd.InDepotModeA, 1)[0];
        Assert.That(posta.Gonder(m, new SistemKomutu(SistemKomutTuru.Mod, 0, mod).PostaMetni()),
                    Is.EqualTo(PostaSonucu.Tamam));
        Assert.That(m.DiscreteOku(Icd.DiSecureSessionReady, 1)[0], Is.True);
    }

    [Test]
    public void Exception_02_03_06_dogru_ayrisir()
    {
        Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.InputOku(22, 1))!.Kod, Is.EqualTo(Icd.HataAdres));
        Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.HoldingYaz(0, [49]))!.Kod, Is.EqualTo(Icd.HataDeger));
        Thread.Sleep(300);
        int mesgul = 0;
        for (int i = 0; i < 80; i++)
        {
            try
            {
                Assert.That(m.InputOku(0, 1)[0], Is.EqualTo(Icd.FwSurumu));
            }
            catch (ModbusIstisnasi e) when (e.Kod == Icd.HataMesgul)
            {
                mesgul++;
            }
        }
        TestContext.Out.WriteLine($"80 istekte {mesgul} exception 06");
        Assert.That(mesgul, Is.GreaterThan(0), "100 istek/s siniri calismiyor");
    }

    [Test]
    public async Task Worker_iki_saniye_kopmadan_okur()
    {
        m.Kes();
        Toplayici t = new();
        await using ModbusWorker w = new(new EasyModbusBaglanti(), ip, Icd.TcpPort, t);
        w.Baslat();
        await SimulatorTestleri.BekleAsync(() => t.Son?.Robotlar.Count > 0, 5000);
        long once = t.Son!.IstekSayisi;
        await Task.Delay(2000);
        Anlik a = t.Son!;
        TestContext.Out.WriteLine($"2 s'de {a.IstekSayisi - once} istek, RTT {a.SonGecikmeMs:F2} ms, istisna {a.IstisnaSayisi}");
        Assert.That(a.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(a.IstisnaSayisi, Is.Zero);
        // 5 Hz x 4 + 1 Hz x 5 + 2 Hz x (5..8) = 35-41 istek/s
        Assert.That(a.IstekSayisi - once, Is.InRange(60, 90));
    }

    [Test]
    public async Task Estop_kurulur_ve_Modbus_ile_kaldirilamaz()
    {
        if (Environment.GetEnvironmentVariable("HANGAR_KART_ESTOP") != "1")
        {
            Assert.Ignore("HANGAR_KART_ESTOP=1 verilmedi (kart resetlenene kadar ESTOP'ta kalir)");
        }
        m.CoilYaz(Icd.CoilEstopEngage, true);
        await Task.Delay(50);
        Assert.That(m.InputOku(Icd.InSystemState, 1)[0], Is.EqualTo((ushort)SistemDurumu.Estop));
        Assert.That(m.DiscreteOku(Icd.DiEstopActive, 1)[0], Is.True);
        Assert.That(Assert.Throws<ModbusIstisnasi>(() => m.CoilYaz(Icd.CoilEstopEngage, false))!.Kod,
                    Is.EqualTo(Icd.HataDeger));
    }
}
