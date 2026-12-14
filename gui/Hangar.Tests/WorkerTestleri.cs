namespace Hangar.Tests;

[TestFixture]
public class WorkerTestleri
{
    private SahteBaglanti sahte = null!;
    private Toplayici toplayici = null!;
    private ModbusWorker w = null!;

    [SetUp]
    public void Kur()
    {
        sahte = new SahteBaglanti();
        toplayici = new Toplayici();
        w = new ModbusWorker(sahte, "192.168.10.2", 502, toplayici);
    }

    [TearDown]
    public async Task Bitir()
    {
        await w.DisposeAsync();
        sahte.Dispose();
    }

    private Anlik Son => toplayici.Son ?? throw new InvalidOperationException("goruntu yok");

    private void Calistir(long bas, long son, long adim = 10)
    {
        for (long t = bas; t <= son; t += adim)
        {
            w.Tur(t);
        }
    }

    [Test]
    public void Ilk_turda_baglanir_once_SESSION_ID_okur()
    {
        w.Tur(0);

        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(sahte.Istekler[0], Is.EqualTo("FC04 0 22"));
        Assert.That(Son.Sistem!.OturumKimligi, Is.EqualTo(0x1122334455667788UL));
        Assert.That(Son.Robotlar, Has.Count.EqualTo(12));
        Assert.That(Son.Robotlar[11].Id, Is.EqualTo(0x1B));
        Assert.That(Son.Hedef, Is.EqualTo("192.168.10.2:502"));
    }

    [Test]
    public void Iki_saniyede_5_Hz_1_Hz_ve_2_Hz_okuma_plani()
    {
        Calistir(0, 1990);

        int Say(string k) => sahte.Istekler.Count(x => x == k);
        // 10 hizli tur (0, 200, ... 1800) + baglanirken SESSION_ID okumasi
        Assert.That(Say("FC04 0 22"), Is.EqualTo(11));
        Assert.That(Say("FC04 100 125"), Is.EqualTo(10));
        Assert.That(Say("FC04 225 125"), Is.EqualTo(10));
        Assert.That(Say("FC04 350 6"), Is.EqualTo(10));
        // 2 yavas tur (100, 1100: hizli turlardan 100 ms kaydirilmis)
        Assert.That(Say("FC03 0 4"), Is.EqualTo(2));
        Assert.That(Say("FC01 0 4"), Is.EqualTo(2));
        Assert.That(Say("FC02 0 4"), Is.EqualTo(2));
        Assert.That(Say("FC04 400 32"), Is.EqualTo(2));
        Assert.That(Say("FC04 500 60"), Is.EqualTo(2));
        Assert.That(Say("FC04 440 32"), Is.EqualTo(2));
        // 4 F4 turu (150, 650, 1150, 1650): ozet, F6 devir blogu, siparisler, urunler (2), isler
        Assert.That(Say("FC04 600 48"), Is.EqualTo(4));
        Assert.That(Say("FC04 1600 32"), Is.EqualTo(4));
        Assert.That(Say("FC04 650 112"), Is.EqualTo(4));
        Assert.That(Say("FC04 800 64"), Is.EqualTo(4));
        Assert.That(Say("FC04 864 64"), Is.EqualTo(4));
        Assert.That(Say("FC04 1200 125"), Is.EqualTo(4));
        // Saniyede ~37 istek: kartin 100/s sinirinin cok altinda
        Assert.That(sahte.Istekler, Has.Count.EqualTo(11 + 30 + 12 + 24));
        Assert.That(Son.IstekSayisi, Is.EqualTo(sahte.Istekler.Count));
    }

    [Test]
    public void Baglanamazsa_ustel_geri_cekilme_05_1_2_4_8_s()
    {
        sahte.BasarisizBaglanma = 1000;
        List<long> denemeler = [];
        for (long t = 0; t <= 30000; t += 50)
        {
            int once = sahte.BaglanmaDenemesi;
            w.Tur(t);
            if (sahte.BaglanmaDenemesi != once)
            {
                denemeler.Add(t);
            }
        }

        Assert.That(denemeler, Is.EqualTo(new long[] { 0, 500, 1500, 3500, 7500, 15500, 23500 }));
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bekliyor));
        Assert.That(Son.SonHata, Does.Contain("reddedildi"));
        Assert.That(Son.SonrakiDenemeMs, Is.InRange(1, 8000));
    }

    [Test]
    public void Basarili_baglanti_geri_cekilmeyi_sifirlar()
    {
        sahte.BasarisizBaglanma = 3;            // 0, 500, 1500 basarisiz; 3500 basarili
        Calistir(0, 3500, 50);
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));

        sahte.Hata = k => k == "FC04 0 22" ? new BaglantiHatasi("kablo cekildi") : null;
        w.Tur(3700);                            // 3500 + 200: hizli okuma -> koptu
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bekliyor));
        Assert.That(Son.SonHata, Does.Contain("kablo"));
        Assert.That(Son.SonrakiDenemeMs, Is.EqualTo(ModbusWorker.IlkBeklemeMs));

        sahte.Hata = null;
        w.Tur(3700 + 499);
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bekliyor));
        w.Tur(3700 + 500);
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(Son.YenidenBaglanmaSayisi, Is.EqualTo(1));
    }

    [Test]
    public void Oturum_degisirse_kart_yeniden_basladi_bildirilir()
    {
        w.Tur(0);
        Assert.That(Son.OturumDegisimSayisi, Is.Zero);

        sahte.Oturum(0xAAAABBBBCCCCDDDDUL);
        w.Tur(200);

        Assert.That(Son.OturumDegisimSayisi, Is.EqualTo(1));
        Assert.That(Son.SonHata, Does.Contain("SESSION_ID"));
        Assert.That(Son.Sistem!.OturumKimligi, Is.EqualTo(0xAAAABBBBCCCCDDDDUL));
    }

    [Test]
    public void Mesgul_06_baglantiyi_koparmaz_yarim_robot_tablosu_gosterilmez()
    {
        w.Tur(0);
        Assert.That(Son.Robotlar[0].BataryaYuzde, Is.EqualTo(50));

        // Kartta robot 0 ve robot 10 degisti; ikinci parca 06 ile reddedilecek.
        sahte.Input[Icd.InRobotTaban + Icd.RobotBataryaAriza] = 90 << 8;
        sahte.Input[Icd.InRobotTaban + (10 * Icd.RobotBlokBoyu) + Icd.RobotBataryaAriza] = 10 << 8;
        sahte.Hata = k => k == "FC04 225 125" ? new ModbusIstisnasi(0x04, Icd.HataMesgul) : null;
        w.Tur(200);

        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(Son.IstisnaSayisi, Is.EqualTo(1));
        Assert.That(Son.SonHata, Does.Contain("(06)"));
        Assert.That(Son.Robotlar[0].BataryaYuzde, Is.EqualTo(50), "yarim guncelleme");
        Assert.That(sahte.KesSayisi, Is.Zero);

        sahte.Hata = null;
        w.Tur(400);
        Assert.That(Son.Robotlar[0].BataryaYuzde, Is.EqualTo(90));
        Assert.That(Son.Robotlar[10].BataryaYuzde, Is.EqualTo(10));
    }

    [Test]
    public async Task Estop_komutu_coil_0_yazar_ve_durumu_hemen_okur()
    {
        w.Tur(0);
        Task<string?> sonuc = w.Calistir(ModbusKomut.EstopKur);
        int once = sahte.Istekler.Count;
        w.Tur(50);                              // hizli okuma zamani gelmedi ama komut var

        Assert.That(await sonuc, Is.Null);
        Assert.That(sahte.Istekler[once], Is.EqualTo("FC05 0 True"));
        // Ardindan yalnizca etkilenenler: sistem blogu, coil'ler, discrete input'lar
        Assert.That(sahte.Istekler.Skip(once + 1), Is.EqualTo(new[] { "FC04 0 22", "FC01 0 4", "FC02 0 4" }));
        Assert.That(Son.Sistem!.Durum, Is.EqualTo(SistemDurumu.Estop));
        Assert.That(Son.DiscreteGirisler![Icd.DiEstopActive], Is.True);

        Task<string?> kaldir = w.Calistir(new CoilYazKomutu(Icd.CoilEstopEngage, false));
        w.Tur(60);
        Assert.That(await kaldir, Does.Contain("(03)"));
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
    }

    [Test]
    public async Task Ayarlar_FC16_ile_yazilir_ve_geri_okunur()
    {
        w.Tur(0);
        Task<string?> sonuc = w.Calistir(new HoldingYazKomutu(Icd.HrTelemPeriodMs, [250, 3, 0xCAFE, 0xF00D]));
        w.Tur(10);

        Assert.That(await sonuc, Is.Null);
        Assert.That(sahte.Istekler.TakeLast(2), Is.EqualTo(new[] { "FC16 0 4", "FC03 0 4" }));
        Assert.That(sahte.Holding, Is.EqualTo(new ushort[] { 250, 3, 0xCAFE, 0xF00D }));
        Assert.That(Son.Ayarlar, Is.EqualTo(new ushort[] { 250, 3, 0xCAFE, 0xF00D }));
    }

    [Test]
    public async Task Siparis_komutu_HR_10_12_tek_FC16_ve_ardindan_ozet_okunur()
    {
        w.Tur(0);
        Task<string?> sonuc = w.Calistir(new DispatcherKomutu(SiparisKomutu.Siparis, 3, 120));
        int once = sahte.Istekler.Count;
        w.Tur(10);

        Assert.That(await sonuc, Is.Null);
        Assert.That(sahte.Istekler.Skip(once), Is.EqualTo(new[] { "FC16 10 3", "FC04 600 48" }));
        Assert.That(sahte.SiparisYazmalari.Single(), Is.EqualTo(new ushort[] { 3, 120, 1 }));
        Assert.That(Son.Ozet!.KomutSayaci, Is.EqualTo(1));
        Assert.That(Son.Ozet.SonSonuc, Is.EqualTo(KomutSonucu.Tamam));
    }

    [Test]
    public async Task Sistem_komutu_HR_20_22_tek_FC16_sonuc_guvenlik_blogundan()
    {
        w.Tur(0);
        Task<string?> sonuc = w.Calistir(new SistemKomutu(SistemKomutTuru.Mod, 1, (ushort)DepoModu.Yangin));
        int once = sahte.Istekler.Count;
        w.Tur(10);

        Assert.That(await sonuc, Is.Null);
        // once sayac okunur, yazilir, sayac degisene kadar okunur, sistem blogu tazelenir
        Assert.That(sahte.Istekler.Skip(once), Is.EqualTo(new[] { "FC04 440 32", "FC16 20 3", "FC04 440 32", "FC04 0 22" }));
        Assert.That(sahte.SistemYazmalari.Single(), Is.EqualTo(new ushort[] { 3, 1, 1 }));
        GuvenlikOzeti g = TaniCozucu.Guvenlik(Son.GuvenlikBlogu)!;
        Assert.That((g.SonKomut, g.SonSonuc, g.KomutSayaci), Is.EqualTo((SistemKomutTuru.Mod, SistemSonucu.Tamam, (ushort)1)));
    }

    [Test]
    public async Task Gecersiz_CAPS_maskesi_NACK_olarak_doner()
    {
        w.Tur(0);
        Task<string?> red = w.Calistir(new SistemKomutu(SistemKomutTuru.Caps, 2, (ushort)(Yetenek.Carry | Yetenek.Heavy)));
        w.Tur(10);
        Task<string?> kabul = w.Calistir(new SistemKomutu(SistemKomutTuru.Caps, 2, (ushort)(Yetenek.Move | Yetenek.Scan)));
        w.Tur(20);

        Assert.That(await red, Does.Contain("NACK"));
        Assert.That(await kabul, Is.Null);
        GuvenlikOzeti g = TaniCozucu.Guvenlik(Son.GuvenlikBlogu)!;
        Assert.That(g.CapsRed, Is.EqualTo(1));
        Assert.That(g.CapsOverride[2], Is.EqualTo(Yetenek.Move | Yetenek.Scan));
    }

    [Test]
    public async Task Sonuc_gelmezse_zaman_asimi_bildirilir()
    {
        w.Tur(0);
        // Sayac degismesin: sahte yazmayi yutar
        sahte.SistemYanitsiz = true;
        Task<string?> sonuc = w.Calistir(new SistemKomutu(SistemKomutTuru.KaraKutu));
        w.Tur(10);

        Assert.That(await sonuc, Does.Contain("zaman aşımı"));
        Assert.That(sahte.Istekler.Count(x => x == "FC04 440 32"), Is.EqualTo(1 + ModbusWorker.SonucDenemesi));
    }

    [Test]
    public void F4_tablolari_cozulur_is_tablosu_dolu_is_kadar_okunur()
    {
        int s = Icd.InSiparisTaban + Icd.SiparisBlokBoyu;      // ikinci slot
        sahte.Input[s + Icd.SiparisId] = 4;
        sahte.Input[s + Icd.SiparisSkuDurum] = (1 << 8) | (ushort)SiparisDurumu.TeslimEdildi;
        int u = Icd.InUrunTaban + (20 * Icd.UrunBlokBoyu);   // ikinci okumadaki slot
        sahte.Input[u + Icd.UrunId] = 12;
        sahte.Input[u + Icd.UrunDugum] = Harita.Dugum(15, 5);
        sahte.Input[Icd.InIsTaban] = 25;
        for (int i = 0; i < 25; i++)
        {
            sahte.Input[Icd.InIsTaban + 1 + (i * Icd.IsBlokBoyu) + Icd.IsId] = (ushort)(i + 1);
        }

        Calistir(0, 150);

        Assert.That(sahte.Istekler, Does.Contain("FC04 1325 26"), "21-25. isler: 1 + 25 x 6 = 151 register");
        Assert.That(Son.Siparisler.Single().Durum, Is.EqualTo(SiparisDurumu.TeslimEdildi));
        Assert.That(Son.Urunler.Single().Dugum, Is.EqualTo(Harita.Dugum(15, 5)));
        Assert.That(Son.Isler, Has.Count.EqualTo(25));
        Assert.That(Son.Isler[24].Id, Is.EqualTo(25));
    }

    [Test]
    public void Urun_okumasinin_biri_reddedilirse_eski_urun_tablosu_kalir()
    {
        sahte.Input[Icd.InUrunTaban + Icd.UrunId] = 1;
        Calistir(0, 150);
        Assert.That(Son.Urunler, Has.Count.EqualTo(1));

        sahte.Input[Icd.InUrunTaban + Icd.UrunBlokBoyu + Icd.UrunId] = 2;
        sahte.Hata = k => k == "FC04 864 64" ? new ModbusIstisnasi(0x04, Icd.HataMesgul) : null;
        Calistir(160, 650);

        Assert.That(Son.Urunler, Has.Count.EqualTo(1), "yarim tablo gosterilmez");
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
    }

    [Test]
    public async Task Art_arda_komutlar_kartin_patlama_payini_asmaz()
    {
        Calistir(0, 150);                       // baglan + ilk hizli + ilk yavas okuma
        int once = sahte.Istekler.Count;
        List<Task<string?>> sonuclar = [];
        for (int i = 0; i < 4; i++)
        {
            sonuclar.Add(w.Calistir(new HoldingYazKomutu(0, [(ushort)(100 + i)])));
            sonuclar.Add(w.Calistir(new CoilYazKomutu(Icd.CoilTelemetryEnable, (i % 2) == 0)));
        }
        w.Tur(160);

        // 4 x (FC16 + FC03) + 4 x (FC05 + 3 okuma) = 24 istek; tam yenileme
        // olsaydi 8 x 10 = 80 olurdu. Kartin kovasi 20 + 100/s.
        Assert.That(sahte.Istekler.Count - once, Is.EqualTo(24));
        foreach (Task<string?> t in sonuclar)
        {
            Assert.That(await t, Is.Null);
        }
    }

    [Test]
    public async Task Bagli_degilken_komut_hemen_reddedilir()
    {
        sahte.BasarisizBaglanma = 10;
        w.Tur(0);
        Task<string?> sonuc = w.Calistir(ModbusKomut.EstopKur);
        w.Tur(10);

        Assert.That(await sonuc, Is.EqualTo("Karta bağlı değil"));
        Assert.That(sahte.Istekler, Is.Empty);
    }

    [Test]
    public async Task Komut_sirasinda_kopma_komutu_hatayla_bitirir()
    {
        w.Tur(0);
        sahte.Hata = k => k.StartsWith("FC05", StringComparison.Ordinal) ? new BaglantiHatasi("RST") : null;
        Task<string?> sonuc = w.Calistir(ModbusKomut.EstopKur);
        w.Tur(10);

        Assert.That(await sonuc, Does.StartWith("Gönderilemedi"));
        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bekliyor));
    }

    [Test]
    public async Task Kapatinca_durum_Kesik_ve_baglanti_kapali()
    {
        w.Tur(0);
        await w.DisposeAsync();

        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Kesik));
        Assert.That(sahte.Bagli, Is.False);
    }

    [Test]
    public async Task Arka_plan_dongusu_gercek_zamanda_calisir()
    {
        w.Baslat();
        DateTime son = DateTime.UtcNow.AddSeconds(3);
        while ((DateTime.UtcNow < son) && (toplayici.Son?.Robotlar.Count != 12 || sahte.Istekler.Count < 10))
        {
            await Task.Delay(20);
        }

        Assert.That(Son.Durum, Is.EqualTo(BaglantiDurumu.Bagli));
        Assert.That(Son.Robotlar, Has.Count.EqualTo(12));

        // Komut, dongu uyurken de hemen islenir (E-STOP beklememeli).
        Task<string?> sonuc = w.Calistir(new CoilYazKomutu(Icd.CoilTelemetryEnable, true));
        // 1 s icinde islenmezse TimeoutException
        Assert.That(await sonuc.WaitAsync(TimeSpan.FromSeconds(1)), Is.Null);
    }
}
