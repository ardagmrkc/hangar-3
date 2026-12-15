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
    public void I32_negatif_koordinat_dis_halka_y_eksi_1250()
    {
        Assert.That(Cozucu.I32(0xFFFF, 0xFB1E), Is.EqualTo(-1250));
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
            0x0000, 0xEF42,     // x = 61250
            0xFFFF, 0xFB1E,     // y = -1250 (TESLIM, dis halka)
            0x0000, 0x01F4,     // z = 500
            0x3C07,             // batarya %60, ariza 7
            42, 3, 150,
            7, 0x0039,          // urun #7, hedef dugum 57 = (24, 0)
        ];

        RobotKaydi r = Cozucu.Robot(blok);

        Assert.That(r.Id, Is.EqualTo(0x12));
        Assert.That(r.Tip, Is.EqualTo(RobotTipi.Hazmat));
        Assert.That(r.Depo, Is.EqualTo(2));
        Assert.That(r.Durum, Is.EqualTo(RobotDurumu.Fault));
        Assert.That(r.Yetenekler, Is.EqualTo(Yetenek.Move | Yetenek.Scan | Yetenek.Detect | Yetenek.Carry | Yetenek.Hazmat));
        Assert.That(r.EtkinYetenekler, Is.EqualTo(Yetenek.Move | Yetenek.Scan | Yetenek.Detect | Yetenek.Hazmat));
        Assert.That(r.XMm, Is.EqualTo(61250));
        Assert.That(r.YMm, Is.EqualTo(-1250));
        Assert.That(r.ZMm, Is.EqualTo(500));
        Assert.That(r.BataryaYuzde, Is.EqualTo(60));
        Assert.That(r.ArizaKodu, Is.EqualTo(7));
        Assert.That(r.IsKimligi, Is.EqualTo(42));
        Assert.That(r.IsDonemi, Is.EqualTo(3));
        Assert.That(r.HbYasiMs, Is.EqualTo(150));
        Assert.That(r.Urun, Is.EqualTo(7));
        Assert.That(r.Hedef, Is.EqualTo(Harita.Dugum(24, 0)));
        Assert.That(Adlar.Hucre(r.Hedef), Is.EqualTo("(24, 0)"));
        Assert.That(Adlar.Hucre(Harita.Yok), Is.EqualTo("-"));
    }

    [Test]
    public void Dispatcher_ozeti_cozulur()
    {
        ushort[] d = new ushort[Icd.InDspBoyu];
        for (int i = 0; i < d.Length; i++)
        {
            d[i] = (ushort)(100 + i);
        }
        d[Icd.DspSonSonuc] = (ushort)KomutSonucu.Dolu;
        d[Icd.DspOtomatikStok] = 1;
        d[Icd.DspEnvTutarli] = 0;

        DispatcherOzeti o = Cozucu.Ozet(d);

        Assert.That(o.SiparisAlinan, Is.EqualTo(100));
        Assert.That(o.SiparisTeslim, Is.EqualTo(101));
        Assert.That(o.SiparisRed, Is.EqualTo(103));
        Assert.That(o.TeslimBaska, Is.EqualTo(105));
        Assert.That(o.KomutSayaci, Is.EqualTo(114));
        Assert.That(o.SonSonuc, Is.EqualTo(KomutSonucu.Dolu));
        Assert.That(o.OtomatikStok, Is.True);
        Assert.That(o.RampaBos, Is.EqualTo(119));
        Assert.That(o.SarjBos, Is.EqualTo(new[] { 120, 121, 122 }));
        Assert.That(o.Giriste, Is.EqualTo(128));
        Assert.That(o.EnvanterTutarli, Is.False);
        Assert.That(o.RezEngellenen, Is.EqualTo(138));
        Assert.That(o.Stok, Is.EqualTo(new[] { 140, 141, 142, 143, 144, 145 }));
        Assert.That(o.Askiya, Is.EqualTo(139));
        Assert.That(o.Yaslanma, Is.EqualTo(146));
        Assert.That(o.EnUzunHazmatBeklemeS, Is.EqualTo(147));
        Assert.Throws<ArgumentException>(() => Cozucu.Ozet(new ushort[Icd.InDspBoyu - 1]));
    }

    [Test]
    public void Siparis_tablosu_bos_slotlari_atlar()
    {
        ushort[] alan = new ushort[Icd.InSiparisBoyu];
        int t = 3 * Icd.SiparisBlokBoyu;
        alan[t + Icd.SiparisId] = 17;
        alan[t + Icd.SiparisSkuDurum] = (2 << 8) | (ushort)SiparisDurumu.Hazirlaniyor;
        alan[t + Icd.SiparisAdimNeden] = (ushort)SiparisAdimi.Transfer << 8;
        alan[t + Icd.SiparisKm] = 120;
        alan[t + Icd.SiparisUrun] = 9;
        alan[t + Icd.SiparisKargoHasar] = ((ushort)Kargo.Baska << 8) | 1;
        alan[t + Icd.SiparisSureS] = 75;

        SiparisKaydi[] s = Cozucu.Siparisler(alan);

        Assert.That(s, Has.Length.EqualTo(1));
        Assert.That(s[0], Is.EqualTo(new SiparisKaydi(17, 2, SiparisDurumu.Hazirlaniyor, SiparisAdimi.Transfer,
                                                       SiparisNedeni.Yok, 120, 9, Kargo.Baska, 1, 75)));
        Assert.That(Adlar.Siparis(s[0].Durum), Is.EqualTo("HAZIRLANIYOR"));
        Assert.That(Skular.Ad(s[0].Sku), Is.EqualTo("2 Kimyasal"));
        Assert.That(Skular.Aciklama(2), Does.Contain("HAZMAT"));
        Assert.That(Skular.Aciklama(3), Does.Contain("AGIR robot"));
    }

    [Test]
    public void Urun_tablosu_cozulur()
    {
        ushort[] alan = new ushort[Icd.InUrunBoyu];
        int t = 31 * Icd.UrunBlokBoyu;
        alan[t + Icd.UrunId] = 40;
        alan[t + Icd.UrunSkuDurum] = (5 << 8) | (ushort)UrunDurumu.Tasiniyor;
        alan[t + Icd.UrunDugum] = Harita.Yok;
        alan[t + Icd.UrunBayrakTutan] = ((ushort)(UrunBayragi.BozukBilinen | UrunBayragi.Paketli) << 8) | 0x13;

        UrunKaydi[] u = Cozucu.Urunler(alan);

        Assert.That(u, Has.Length.EqualTo(1));
        Assert.That(u[0], Is.EqualTo(new UrunKaydi(40, 5, UrunDurumu.Tasiniyor, Harita.Yok,
                                                    UrunBayragi.BozukBilinen | UrunBayragi.Paketli, 0x13)));
    }

    [Test]
    public void Is_tablosu_sayiya_gore_ve_kisa_okumada_sigan_kadar_cozulur()
    {
        ushort[] alan = new ushort[Icd.InIsBoyu];
        alan[0] = 30;
        for (int i = 0; i < 30; i++)
        {
            int t = 1 + (i * Icd.IsBlokBoyu);
            alan[t + Icd.IsId] = (ushort)(500 + i);
            alan[t + Icd.IsTurDurum] = ((ushort)IsTuru.Pick << 8) | (ushort)IsDurumu.Assigned;
            alan[t + Icd.IsSahipOncelik] = (ushort)((0x14 << 8) | ((int)IsOnceligi.Normal << Icd.IsOncelikKayma)
                                                    | (int)((i == 29) ? IsOnceligi.Hazmat : IsOnceligi.Normal));
            alan[t + Icd.IsSiparis] = 3;
            alan[t + Icd.IsUrun] = 11;
            alan[t + Icd.IsYasS] = (ushort)i;
        }

        IsKaydi[] tam = Cozucu.Isler(alan);
        IsKaydi[] kisa = Cozucu.Isler(alan.AsSpan(0, Icd.RegOkumaAzami));

        Assert.That(tam, Has.Length.EqualTo(30));
        Assert.That(tam[29], Is.EqualTo(new IsKaydi(529, IsTuru.Pick, IsDurumu.Assigned, 0x14, IsOnceligi.Hazmat,
                                                    IsOnceligi.Normal, 3, 11, 29)));
        Assert.That(tam[29].Yaslandi, Is.True, "normal is bekleyip HAZMAT kademesine cikti");
        Assert.That(tam[28].Yaslandi, Is.False);
        Assert.That(kisa, Has.Length.EqualTo(20), "ilk istek (125 register) 20 is tasir");
        Assert.That(Cozucu.Isler([]), Is.Empty);
    }

    [Test]
    public void Is_okumalari_yalnizca_dolu_isleri_ve_125_sinirini_kapsar()
    {
        Assert.That(Icd.IsOkumalari(0), Is.Empty);
        Assert.That(Icd.IsOkumalari(20), Is.Empty);
        Assert.That(Icd.IsOkumalari(21), Is.EqualTo(new[] { (Icd.InIsTaban + 125, 2) }));
        (int Adres, int Adet)[] hepsi = [.. Icd.IsOkumalari(Icd.IsAzami)];
        Assert.That(hepsi, Is.EqualTo(new[] { (1325, 125), (1450, 125), (1575, 10) }));
        Assert.That(hepsi[^1].Adres + hepsi[^1].Adet, Is.EqualTo(Icd.InIsTaban + Icd.InIsBoyu));
        Assert.That(Icd.UrunOkumalari.Sum(o => o.Adet), Is.EqualTo(Icd.InUrunBoyu));
        Assert.That(Icd.UrunOkumalari.All(o => o.Adet <= Icd.RegOkumaAzami), Is.True);
        for (int i = 1; i < Icd.UrunOkumalari.Length; i++)
        {
            Assert.That(Icd.UrunOkumalari[i].Adres,
                Is.EqualTo(Icd.UrunOkumalari[i - 1].Adres + Icd.UrunOkumalari[i - 1].Adet));
        }
        Assert.That(Icd.InUrunTaban + Icd.InUrunBoyu, Is.EqualTo(Icd.InIsTaban));
    }

    [Test]
    public void Dispatcher_komutu_ORDER_NEW_komut_SKU_km16()
    {
        DispatcherKomutu k = new(SiparisKomutu.Siparis, 3, 120);
        Assert.That(k.PostaMetni(), Is.EqualTo(new byte[] { 0x10, 1, 3, 0, 120 }));
        Assert.That(new DispatcherKomutu(SiparisKomutu.UrunGetir, 5, 2000).PostaMetni(),
                    Is.EqualTo(new byte[] { 0x10, 2, 5, 0x07, 0xD0 }));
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
