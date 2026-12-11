using EasyModbus;

namespace Hangar.Tests;

[TestFixture]
public class CozucuTestleri
{
    [Test]
    public void U32_ust_kelime_once_gelir()
    {
        Assert.That(Cozucu.U32(0x0001, 0x86A0), Is.EqualTo(100000u));
        Assert.That(Cozucu.U32(0xDEAD, 0xBEEF), Is.EqualTo(0xDEADBEEFu));
    }

    [Test]
    public void I32_negatif_koordinat_koridor_y_eksi_4000()
    {
        Assert.That(Cozucu.I32(0xFFFF, 0xF060), Is.EqualTo(-4000));
        Assert.That(Cozucu.I32(0x8000, 0x0000), Is.EqualTo(int.MinValue));
    }

    [Test]
    public void I32_EasyModbus_HighLow_donusumuyle_ayni()
    {
        // Dokuman 32 bit degerleri ConvertRegistersToInt(..., HighLow) ile tanimlar.
        Random rnd = new(20261211);
        for (int i = 0; i < 1000; i++)
        {
            ushort ust = (ushort)rnd.Next(0, 0x10000);
            ushort alt = (ushort)rnd.Next(0, 0x10000);
            // EasyModbus register'lari isaretli int16 olarak verir.
            int[] ham = [unchecked((short)ust), unchecked((short)alt)];
            int beklenen = ModbusClient.ConvertRegistersToInt(ham, ModbusClient.RegisterOrder.HighLow);
            Assert.That(Cozucu.I32(ust, alt), Is.EqualTo(beklenen), $"ust 0x{ust:X4} alt 0x{alt:X4}");
        }
    }

    [Test]
    public void Sistem_blogu_cozulur()
    {
        ushort[] s = new ushort[Icd.InSistemBoyu];
        s[0] = 0x0200;
        s[1] = 2;
        s[2] = 0x0001;
        s[3] = 0x0002;
        s[4] = 14;
        s[5] = 0;
        s[6] = 1;
        s[7] = 3;
        s[8] = 123;
        s[9] = 4;
        s[10] = 5;
        s[11] = 6;
        s[12] = 7;
        s[13] = 8;
        s[14] = 0x0123;
        s[15] = 0x4567;
        s[16] = 0x89AB;
        s[17] = 0xCDEF;
        s[18] = 2;
        s[20] = 0xDEAD;
        s[21] = 0xBEEF;

        SistemBilgisi b = Cozucu.Sistem(s);

        Assert.That(b.FwSurumu, Is.EqualTo(0x0200));
        Assert.That(b.Durum, Is.EqualTo(SistemDurumu.Estop));
        Assert.That(b.CalismaS, Is.EqualTo(65538u));
        Assert.That(b.RobotSayisi, Is.EqualTo(14));
        Assert.That(b.DepoModlari, Is.EqualTo(new[] { DepoModu.Normal, DepoModu.Yangin, DepoModu.Bakim }));
        Assert.That(b.CpuYukuBinde, Is.EqualTo(123));
        Assert.That(b.AktifIs, Is.EqualTo(4));
        Assert.That(b.BekleyenIs, Is.EqualTo(5));
        Assert.That(b.LogKaybi, Is.EqualTo(6));
        Assert.That(b.PolisKaybi, Is.EqualTo(7));
        Assert.That(b.MinBosTampon, Is.EqualTo(8));
        Assert.That(b.OturumKimligi, Is.EqualTo(0x0123456789ABCDEFul));
        Assert.That(b.SonReset, Is.EqualTo(ResetNedeni.Iwdg));
        Assert.That(b.SurumOzeti, Is.EqualTo(0xDEADBEEFu));
    }

    [Test]
    public void Robot_blogu_cozulur()
    {
        ushort[] blok =
        [
            0x1203,             // id 0x12, HAZMAT
            0x0204,             // depo C, FAULT
            0x002F, 0x0027,     // caps, etkin caps
            0x0001, 0x3880,     // x = 80000
            0xFFFF, 0xF060,     // y = -4000 (transfer koridoru)
            0x0000, 0x01F4,     // z = 500
            0x3C07,             // batarya %60, ariza 7
            42, 3, 150, 0, 0,
        ];

        RobotKaydi r = Cozucu.Robot(blok);

        Assert.That(r.Id, Is.EqualTo(0x12));
        Assert.That(r.Tip, Is.EqualTo(RobotTipi.Hazmat));
        Assert.That(r.Depo, Is.EqualTo(2));
        Assert.That(r.Durum, Is.EqualTo(RobotDurumu.Fault));
        Assert.That(r.Yetenekler, Is.EqualTo(Yetenek.Move | Yetenek.Scan | Yetenek.Detect | Yetenek.Carry | Yetenek.Hazmat));
        Assert.That(r.EtkinYetenekler, Is.EqualTo(Yetenek.Move | Yetenek.Scan | Yetenek.Detect | Yetenek.Hazmat));
        Assert.That(r.XMm, Is.EqualTo(80000));
        Assert.That(r.YMm, Is.EqualTo(-4000));
        Assert.That(r.ZMm, Is.EqualTo(500));
        Assert.That(r.BataryaYuzde, Is.EqualTo(60));
        Assert.That(r.ArizaKodu, Is.EqualTo(7));
        Assert.That(r.IsKimligi, Is.EqualTo(42));
        Assert.That(r.IsDonemi, Is.EqualTo(3));
        Assert.That(r.HbYasiMs, Is.EqualTo(150));
    }

    [Test]
    public void Robotlar_adedi_0_ile_16_arasinda_sinirlanir()
    {
        ushort[] alan = new ushort[Icd.InRobotBoyu];
        Assert.That(Cozucu.Robotlar(alan, 12), Has.Length.EqualTo(12));
        Assert.That(Cozucu.Robotlar(alan, 20), Has.Length.EqualTo(16));
        Assert.That(Cozucu.Robotlar(alan, -1), Is.Empty);
        Assert.That(Cozucu.Robotlar(alan.AsSpan(0, 40), 16), Has.Length.EqualTo(2));
    }

    [Test]
    public void Kisa_blok_ArgumentException()
    {
        Assert.Throws<ArgumentException>(() => Cozucu.Sistem(new ushort[21]));
        Assert.Throws<ArgumentException>(() => Cozucu.Robot(new ushort[15]));
    }

    [Test]
    public void Robot_okumalari_256_registeri_bosluksuz_ve_125_sinirinda_kaplar()
    {
        int beklenen = Icd.InRobotTaban;
        foreach ((int adres, int adet) in Icd.RobotOkumalari)
        {
            Assert.That(adres, Is.EqualTo(beklenen));
            Assert.That(adet, Is.InRange(1, Icd.RegOkumaAzami));
            beklenen += adet;
        }
        Assert.That(beklenen, Is.EqualTo(Icd.InRobotTaban + Icd.InRobotBoyu));
        Assert.That(Icd.RobotOkumalari, Has.Length.EqualTo(3));
    }

    [Test]
    public void Yetenek_ve_istisna_adlari()
    {
        Assert.That(Adlar.Yetenekler(Yetenek.Move | Yetenek.Carry | Yetenek.Load), Is.EqualTo("MOVE|CARRY|LOAD"));
        Assert.That(Adlar.Yetenekler(Yetenek.Yok), Is.EqualTo("-"));
        Assert.That(Adlar.Yetenekler((Yetenek)0x8001), Is.EqualTo("MOVE|0x8000"));
        Assert.That(Adlar.Istisna(Icd.HataMesgul), Does.Contain("(06)"));
        Assert.That(Adlar.Istisna(Icd.HataAdres), Does.Contain("(02)"));
        Assert.That(Adlar.Istisna(Icd.HataHedefYok), Does.Contain("(0B)"));
        Assert.That(Adlar.Tip(RobotTipi.Yukleyici), Is.EqualTo("YÜKLEYİCİ"));
        Assert.That(Adlar.Tip((RobotTipi)9), Is.EqualTo("? (9)"));
        Assert.That(Adlar.Depo(2), Is.EqualTo("C"));
    }
}
