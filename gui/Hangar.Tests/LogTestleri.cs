using System.Buffers.Binary;
using System.Net;
using System.Net.Sockets;
using System.Text;
using Microsoft.Data.Sqlite;

namespace Hangar.Tests;

/// <summary>F5: log kaydi (32 bayt), LOG_RECORD yuku, UDP 5003 dinleyici, SQLite.</summary>
[TestFixture]
public class LogTestleri
{
    private static byte[] Kayit(ushort seq, OlayKodu olay = OlayKodu.QueueFull, byte kaynak = (byte)LogKaynagi.Dispatcher,
                                LogSeviyesi seviye = LogSeviyesi.Info, byte[]? args = null) =>
        LogKaydi.Kodla(1000u * seq, seq, kaynak, seviye, olay, args ?? []);

    private static byte[] Cerceve(byte bayrak, IEnumerable<ushort> seqler, ushort sira = 0) =>
        CerceveCozucu.Kodla(MesajTipi.LogRecord, Icd.DugumStm32, Icd.DugumPc, sira,
                            LogYuku.Kodla(bayrak, [.. seqler.Select(s => Kayit(s))]));

    private static IEnumerable<ushort> Aralik(int bas, int adet) => Enumerable.Range(bas, adet).Select(i => (ushort)i);

    [Test]
    public void CRC16_CCITT_FALSE_ve_kayit_duzeni()
    {
        Assert.That(CerceveCozucu.Crc16(Encoding.ASCII.GetBytes("123456789")), Is.EqualTo(0x29B1));

        byte[] b = Kayit(0x1234, OlayKodu.ModeChange, (byte)LogKaynagi.Safety, LogSeviyesi.Warn, [1, 0, 1]);
        Assert.That(b, Has.Length.EqualTo(32));
        Assert.That(BinaryPrimitives.ReadUInt16LittleEndian(b.AsSpan(4)), Is.EqualTo(0x1234));
        Assert.That(b[6], Is.EqualTo(0x02));
        Assert.That(b[7], Is.EqualTo(1));
        Assert.That(BinaryPrimitives.ReadUInt16LittleEndian(b.AsSpan(8)), Is.EqualTo(0x0004));

        LogKaydi k = LogKaydi.Coz(b)!;
        Assert.That((k.Seq, k.Kaynak, k.Seviye, k.Olay, k.CrcGecerli),
                    Is.EqualTo(((ushort)0x1234, (byte)2, LogSeviyesi.Warn, OlayKodu.ModeChange, true)));
        Assert.That(LogBicim.Aciklama(k), Is.EqualTo("depo B: NORMAL → YANGIN"));

        b[12] ^= 0xFF;
        Assert.That(LogKaydi.Coz(b)!.CrcGecerli, Is.False);
    }

    [Test]
    public void LOG_RECORD_yuku_boyu_N_ile_uyusmali()
    {
        byte[] y = LogYuku.Kodla(Icd.LogBayrakReplay | Icd.LogBayrakSon, [Kayit(1), Kayit(2)]);
        LogYuku c = LogYuku.Coz(y)!;
        Assert.That((c.Replay, c.Son, c.Kayitlar.Count), Is.EqualTo((true, true, 2)));
        Assert.That(LogYuku.Coz(y.AsSpan(0, y.Length - 1)), Is.Null);
        Assert.That(LogYuku.Coz([0, 0]), Is.Null, "N = 0");
        byte[] cok = new byte[2 + (41 * 32)];
        cok[1] = 41;
        Assert.That(LogYuku.Coz(cok), Is.Null, "N > 40");
    }

    [Test]
    public void Olaylar_katalog_bicimiyle_aciklanir()
    {
        byte[] a = new byte[20];
        a[0] = (byte)FaultTipi.Mem;
        BinaryPrimitives.WriteUInt32LittleEndian(a.AsSpan(4), 0x08001234);
        BinaryPrimitives.WriteUInt32LittleEndian(a.AsSpan(12), 0x82);
        LogKaydi f = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 1, LogSeviyesi.Error, OlayKodu.FaultRecord, a))!;
        Assert.That(LogBicim.Aciklama(f), Does.StartWith("MEM: PC 0x08001234").And.Contain("DACCVIOL"));

        byte[] p = new byte[20];
        BinaryPrimitives.WriteInt32LittleEndian(p, -2500);
        BinaryPrimitives.WriteInt32LittleEndian(p.AsSpan(4), 12500);
        p[12] = (byte)RobotDurumu.Moving;
        p[13] = 77;
        BinaryPrimitives.WriteUInt16LittleEndian(p.AsSpan(14), 42);
        LogKaydi pos = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 0x13, LogSeviyesi.Info, OlayKodu.Pos, p))!;
        Assert.That(LogBicim.Aciklama(pos), Is.EqualTo("(-2500, 12500, 0) mm, HAREKETTE, %77, iş 42"));
        Assert.That(LogBicim.Kaynak(0x13), Is.EqualTo("Robot13"));
        Assert.That(LogBicim.Kaynak((byte)LogKaynagi.Wdg), Is.EqualTo("Wdg"));
        Assert.That(LogBicim.Olay(OlayKodu.BlackboxDump), Is.EqualTo("BLACKBOX_DUMP"));
        Assert.That(LogBicim.Olay((OlayKodu)0x7777), Is.EqualTo("0x7777"));

        byte[] w = new byte[20];
        BinaryPrimitives.WriteUInt32LittleEndian(w, 0x120);
        LogKaydi wdg = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 7, LogSeviyesi.Error, OlayKodu.WdgStuck, w))!;
        Assert.That(LogBicim.Aciklama(wdg), Is.EqualTo("check-in yapmayan: Dispatcher, Robot10"));
    }

    [Test]
    public void F8_butce_asimi_aciklanir()
    {
        // wcet.c: [slot, sinif, olay (1 asim, 2 kacirma), 0, C us u32, R us u32]
        byte[] b = new byte[20];
        b[0] = 9;
        b[1] = 8;
        b[2] = 1;
        BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(4), 57);
        BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(8), 130);
        LogKaydi k = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 0x09, LogSeviyesi.Warn, OlayKodu.BudgetOverrun, b))!;
        Assert.That(LogBicim.Aciklama(k), Is.EqualTo("Robot (16): bütçe aşımı, C 57 µs, R 130 µs"));
        b[1] = 0;
        b[2] = 3;
        k = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 0x09, LogSeviyesi.Warn, OlayKodu.BudgetOverrun, b))!;
        Assert.That(LogBicim.Aciklama(k), Is.EqualTo("Safety: deadline kaçırma ve bütçe aşımı, C 57 µs, R 130 µs"));
    }

    [Test]
    public void F6_ariza_ve_devir_olaylari_aciklanir()
    {
        byte[] r = new byte[20];
        r[0] = 0x1A;
        r[1] = (byte)ArizaTespiti.Hb;
        r[2] = (byte)ArizaKodu.Comm;
        BinaryPrimitives.WriteUInt16LittleEndian(r.AsSpan(4), 350);
        BinaryPrimitives.WriteUInt16LittleEndian(r.AsSpan(6), 4);
        LogKaydi rf = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 3, LogSeviyesi.Warn, OlayKodu.RobotFault, r))!;
        Assert.That(LogBicim.Aciklama(rf),
                    Is.EqualTo("robot 0x1A arızalı: heartbeat kesildi, İLETİŞİM, heartbeat yaşı 350 ms, iş 4"));
        r[1] = (byte)ArizaTespiti.Yok;
        rf = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 3, LogSeviyesi.Info, OlayKodu.RobotFault, r))!;
        Assert.That(LogBicim.Aciklama(rf), Is.EqualTo("robot 0x1A geri döndü (onarıldı)"));

        byte[] d = new byte[20];
        BinaryPrimitives.WriteUInt16LittleEndian(d, 4);
        BinaryPrimitives.WriteUInt16LittleEndian(d.AsSpan(2), 2);
        d[4] = 0x1A;
        d[5] = 0x11;
        BinaryPrimitives.WriteUInt16LittleEndian(d.AsSpan(6), 150);
        d[8] = (byte)IsTuru.Rescue;
        d[9] = 1;
        LogKaydi fo = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 3, LogSeviyesi.Warn, OlayKodu.Failover, d))!;
        Assert.That(LogBicim.Aciklama(fo), Is.EqualTo("iş 4 (dönem 2) devredildi: robot 0x1A → 0x11, 150 ms, RESCUE, 1. devir"));
        Assert.That(LogBicim.Olay(OlayKodu.RobotAriza), Is.EqualTo("ROBOT_ARIZA"));

        byte[] j = new byte[20];
        j[5] = (byte)IsSonucu.Devir;
        LogKaydi jf = LogKaydi.Coz(LogKaydi.Kodla(0, 0, 3, LogSeviyesi.Warn, OlayKodu.JobFail, j))!;
        Assert.That(LogBicim.Aciklama(jf), Does.EndWith("sonuç DEVİR"));
    }

    [Test]
    public void SEQ_boslugu_kayip_kayit_olarak_sayilir_geri_gitmesi_yeniden_baslama()
    {
        using LogDinleyici d = new(0);
        d.Isle(Cerceve(0, Aralik(0, 40)));
        d.Isle(Cerceve(0, Aralik(50, 40)));       // 40-49 kayip (LOG_DROPS)
        d.Isle(Cerceve(0, Aralik(3, 5)));         // kart yeniden basladi

        LogAnlik a = d.Anlik();
        Assert.That(a.KayitSayisi, Is.EqualTo(85));
        Assert.That((a.KayipKayit, a.BoslukSayisi, a.OturumYenilenmesi), Is.EqualTo((10L, 1L, 1L)));
        Assert.That(a.SonBosluk, Is.EqualTo("39 → 50 (10 kayıt)"));
        LogSatiri s = a.Canli.Single(x => x.OncekiKayip > 0);
        Assert.That((s.Kayit.Seq, s.OncekiKayip), Is.EqualTo(((ushort)50, 10)));
    }

    [Test]
    public void SEQ_65535_ten_0_a_sarmasi_bosluk_degil()
    {
        using LogDinleyici d = new(0);
        d.Isle(Cerceve(0, [65534, 65535, 0, 1]));
        Assert.That(d.Anlik().KayipKayit, Is.Zero);
    }

    [Test]
    public void Kara_kutu_dokumu_REPLAY_ile_gelir_SON_ile_biter_canli_SEQ_i_bozmaz()
    {
        using LogDinleyici d = new(0);
        d.Isle(Cerceve(0, Aralik(0, 10)));
        d.Isle(Cerceve(Icd.LogBayrakReplay, Aralik(400, 40)));
        Assert.That(d.Anlik().DokumSuruyor, Is.True);
        d.Isle(Cerceve(Icd.LogBayrakReplay | Icd.LogBayrakSon, Aralik(440, 11)));
        d.Isle(Cerceve(0, Aralik(10, 5)));

        LogAnlik a = d.Anlik();
        Assert.That((a.DokumSuruyor, a.DokumTamam, a.KaraKutu.Count), Is.EqualTo((false, true, 51)));
        Assert.That(a.KaraKutu.All(x => x.Replay), Is.True);
        Assert.That((a.KayitSayisi, a.KayipKayit), Is.EqualTo((15L, 0L)));

        d.Isle(Cerceve(Icd.LogBayrakReplay, Aralik(0, 3)));      // yeni dokum eskisini siler
        Assert.That(d.Anlik().KaraKutu, Has.Count.EqualTo(3));
    }

    [Test]
    public void Bozuk_cerceve_ve_bozuk_kayit_ayri_sayilir_yabanci_kaynak_atilir()
    {
        using LogDinleyici d = new(0);
        byte[] c = Cerceve(0, Aralik(0, 2));
        c[20] ^= 0x01;
        d.Isle(c);
        byte[] k = Kayit(5);
        k[15] ^= 0xFF;          // kayit CRC'si bozuk, cerceve CRC'si (yeniden hesaplanir) saglam
        d.Isle(CerceveCozucu.Kodla(MesajTipi.LogRecord, 1, 0, 0, LogYuku.Kodla(0, [Kayit(4), k])));
        d.Isle(CerceveCozucu.Kodla(MesajTipi.Heartbeat, 1, 0, 0, [1, 2, 3]));
        d.KaynakSec(IPAddress.Parse("192.168.10.2"));
        d.Isle(Cerceve(0, Aralik(6, 1)), IPAddress.Parse("127.0.0.1"));

        LogAnlik a = d.Anlik();
        Assert.That((a.CrcHatasi, a.KayitCrcHatasi, a.DigerHata, a.YabanciPaket, a.KayitSayisi),
                    Is.EqualTo((1L, 1L, 1L, 1L, 1L)));
    }

    [Test]
    public void Kayitlar_SQLite_a_yazilir_bosluk_sorgulanabilir()
    {
        string klasor = Path.Combine(Path.GetTempPath(), "hangar_test_" + Guid.NewGuid().ToString("N"));
        string yol = Path.Combine(klasor, "log.db");
        try
        {
            using (LogDinleyici d = new(0))
            {
                Assert.That(d.VeritabaniAc(yol), Is.True);
                d.Isle(Cerceve(0, Aralik(0, 40)));
                d.Isle(Cerceve(0, Aralik(45, 5)));
                d.Isle(Cerceve(Icd.LogBayrakReplay | Icd.LogBayrakSon, Aralik(900, 3)));
                Assert.That(d.Anlik().VeritabaniKayit, Is.EqualTo(48));
            }

            using SqliteConnection b = new($"Data Source={yol};Pooling=False");
            b.Open();
            using SqliteCommand k = b.CreateCommand();
            k.CommandText = "SELECT COUNT(*), SUM(replay), SUM(onceki_kayip) FROM log";
            using (SqliteDataReader r = k.ExecuteReader())
            {
                Assert.That(r.Read(), Is.True);
                Assert.That((r.GetInt64(0), r.GetInt64(1), r.GetInt64(2)), Is.EqualTo((48L, 3L, 5L)));
            }
            k.CommandText = "SELECT seq, length(args), metin FROM log WHERE onceki_kayip > 0";
            using (SqliteDataReader r = k.ExecuteReader())
            {
                Assert.That(r.Read(), Is.True);
                Assert.That((r.GetInt32(0), r.GetInt32(1)), Is.EqualTo((45, 20)));
                Assert.That(r.GetString(2), Does.StartWith("Dispatcher QUEUE_FULL"));
            }
        }
        finally
        {
            SqliteConnection.ClearAllPools();
            if (Directory.Exists(klasor))
            {
                Directory.Delete(klasor, true);
            }
        }
    }

    [Test]
    public void Acilamayan_veritabani_hatasi_bildirilir_alim_surer()
    {
        using LogDinleyici d = new(0);
        string yol = Path.Combine(Path.GetTempPath(), "hangar_yok_" + Guid.NewGuid().ToString("N"), "\0gecersiz.db");
        Assert.That(d.VeritabaniAc(yol), Is.False);
        Assert.That(d.Anlik().VeritabaniHatasi, Is.Not.Null);
        d.Isle(Cerceve(0, Aralik(0, 2)));
        Assert.That(d.Anlik().KayitSayisi, Is.EqualTo(2));
    }
}

/// <summary>F5 sistem komutlari ve log akisi, PC simulatorune karsi (modbus_sim --log --fault).</summary>
[TestFixture]
[Category("Sim")]
[NonParallelizable]
public class F5SimTestleri
{
    private static int BosUdpPortu()
    {
        using UdpClient u = new(new IPEndPoint(IPAddress.Loopback, 0));
        return ((IPEndPoint)u.Client.LocalEndPoint!).Port;
    }

    private static void Bekle(Func<bool> kosul, int ms = 5000)
    {
        long son = Environment.TickCount64 + ms;
        while (!kosul() && (Environment.TickCount64 < son))
        {
            Thread.Sleep(20);
        }
    }

    [Test]
    public void Fault_kaydi_kara_kutu_dokumu_ve_sistem_komutlari()
    {
        int port = BosUdpPortu();
        using LogDinleyici log = new(port, IPAddress.Loopback);
        log.Baslat();
        using SimSureci sim = SimSureci.Baslat(logPortu: port, ek: "--fault 5");
        using EasyModbusBaglanti m = new();
        m.Baglan("127.0.0.1", sim.Port, 1000);
        PostaIstemcisi posta = new(OnPaylasimliAnahtar.Yukle());

        // Fault kaydi (sim: ASSERT, Dispatcher, satir 123) ve korunan kara kutu
        FaultKaydi f = TaniCozucu.Fault(m.InputOku(Icd.InFaultRecord, Icd.InFaultRecordBoyu))!;
        Assert.That((f.Tip, f.Gorev, f.Satir), Is.EqualTo((FaultTipi.Assert, "Dispatcher", 123u)));
        GuvenlikOzeti g = TaniCozucu.Guvenlik(m.InputOku(Icd.InGuvenlikTaban, Icd.InGuvenlikBoyu))!;
        Assert.That(g.KorunanKayit, Is.EqualTo(51));
        Assert.That(g.EnjeksiyonAcik, Is.False, "simulatorde FAULT_INJECT yok");

        // Canli akis: EVT_BOOT gelir
        Bekle(() => log.Anlik().Canli.Any(s => s.Kayit.Olay == OlayKodu.Boot));
        Assert.That(log.Anlik().Canli.Any(s => s.Kayit.Olay == OlayKodu.Boot), Is.True, "EVT_BOOT");

        // BLACKBOX_DUMP: 51 kayit REPLAY ile, son kayit FAULT_RECORD
        posta.Gonder(m, new SistemKomutu(SistemKomutTuru.KaraKutu).PostaMetni());
        Bekle(() => log.Anlik().DokumTamam);
        LogAnlik a = log.Anlik();
        Assert.That(a.DokumTamam, Is.True);
        Assert.That(a.KaraKutu, Has.Count.EqualTo(51));
        Assert.That(a.KaraKutu[^1].Kayit.Olay, Is.EqualTo(OlayKodu.FaultRecord));
        Assert.That(a.KaraKutu.All(s => s.Kayit.CrcGecerli), Is.True);
        Bekle(() => TaniCozucu.Guvenlik(m.InputOku(Icd.InGuvenlikTaban, Icd.InGuvenlikBoyu))!.KorunanKayit == 0);
        Assert.That(TaniCozucu.Guvenlik(m.InputOku(Icd.InGuvenlikTaban, Icd.InGuvenlikBoyu))!.KorunanKayit, Is.Zero);

        // MODE_SET: depo B YANGIN -> DEPOT_MODE_B, MODE_CHANGE logu; sonra NORMAL
        posta.Gonder(m, new SistemKomutu(SistemKomutTuru.Mod, 1, (ushort)DepoModu.Yangin).PostaMetni());
        Bekle(() => m.InputOku(Icd.InDepotModeA + 1, 1)[0] == (ushort)DepoModu.Yangin);
        Assert.That(m.InputOku(Icd.InDepotModeA + 1, 1)[0], Is.EqualTo((ushort)DepoModu.Yangin));
        Bekle(() => log.Anlik().Canli.Any(s => s.Kayit.Olay == OlayKodu.ModeChange));
        Assert.That(log.Anlik().Canli.Single(s => s.Kayit.Olay == OlayKodu.ModeChange).Aciklama,
                    Is.EqualTo("depo B: NORMAL → YANGIN"));
        posta.Gonder(m, new SistemKomutu(SistemKomutTuru.Mod, 1, 0).PostaMetni());

        // Gecersiz CAPS_OVERRIDE: NACK
        posta.Gonder(m, new SistemKomutu(SistemKomutTuru.Caps, 0, (ushort)Yetenek.Carry).PostaMetni());
        Bekle(() => TaniCozucu.Guvenlik(m.InputOku(Icd.InGuvenlikTaban, Icd.InGuvenlikBoyu))!.CapsRed == 1);
        g = TaniCozucu.Guvenlik(m.InputOku(Icd.InGuvenlikTaban, Icd.InGuvenlikBoyu))!;
        Assert.That((g.SonKomut, g.SonSonuc, g.CapsRed), Is.EqualTo((SistemKomutTuru.Caps, SistemSonucu.Red, (ushort)1)));

        // FAULT_INJECT simulatorde (release gibi) kapali: posta kutusu IZIN
        Assert.That(posta.Gonder(m, new SistemKomutu(SistemKomutTuru.Enjeksiyon, 1).PostaMetni()),
                    Is.EqualTo(PostaSonucu.Izin));

        Assert.That(log.Anlik().KayipKayit, Is.Zero, "SEQ boslugu yok");
    }
}
