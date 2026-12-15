using System.Buffers.Binary;
using System.Text;

namespace Hangar.Tests;

/// <summary>F5: fault kaydi ve guvenlik blogu cozumu, CFSR, addr2line, ELF sembolu.</summary>
[TestFixture]
public class TaniTestleri
{
    private static ushort[] FaultBlogu(FaultTipi tip, string gorev)
    {
        ushort[] r = new ushort[Icd.InFaultRecordBoyu];
        void U(int i, uint v)
        {
            r[i] = (ushort)(v >> 16);
            r[i + 1] = (ushort)v;
        }
        r[Icd.FregTip] = (ushort)tip;
        r[Icd.FregArdisik] = 2;
        U(Icd.FregPc, 0x08001234);
        U(Icd.FregLr, 0x08001201);
        U(Icd.FregCfsr, 0x00000082);
        U(Icd.FregMmfar, 0x00000000);
        U(Icd.FregWdgMaske, 0x120);
        U(Icd.FregTick, 61234);
        U(Icd.FregSatir, 123);
        U(Icd.FregXpsr, 0x61000000);
        U(Icd.FregExcReturn, 0xFFFFFFED);
        byte[] ad = Encoding.ASCII.GetBytes(gorev);
        for (int i = 0; i < ad.Length; i++)
        {
            r[Icd.FregGorev + (i / 2)] |= (ushort)(ad[i] << ((i % 2) == 0 ? 8 : 0));
        }
        return r;
    }

    [Test]
    public void Fault_blogu_C_kodlamasiyla_ayni_cozulur()
    {
        ushort[] r = FaultBlogu(FaultTipi.Mem, "Robot10");
        // test_fault_kayit.c ile ayni: "Robot10" -> reg+2 = 0x7431, reg+3 = 0x3000
        Assert.That(r[Icd.FregGorev + 2], Is.EqualTo(0x7431));
        Assert.That(r[Icd.FregGorev + 3], Is.EqualTo(0x3000));

        FaultKaydi f = TaniCozucu.Fault(r)!;
        Assert.That(f.Tip, Is.EqualTo(FaultTipi.Mem));
        Assert.That(f.Gorev, Is.EqualTo("Robot10"));
        Assert.That((f.Pc, f.Lr, f.Cfsr), Is.EqualTo((0x08001234u, 0x08001201u, 0x82u)));
        Assert.That((f.TickMs, f.Satir, f.Ardisik), Is.EqualTo((61234u, 123u, 2)));
        Assert.That(f.ExcReturn, Is.EqualTo(0xFFFFFFEDu));
    }

    [Test]
    public void Tipi_0_olan_blok_kayit_yok_sayilir()
    {
        Assert.That(TaniCozucu.Fault(new ushort[Icd.InFaultRecordBoyu]), Is.Null);
        Assert.That(TaniCozucu.Fault(null), Is.Null);
        Assert.That(TaniCozucu.Fault(new ushort[4]), Is.Null);
    }

    [Test]
    public void Guvenlik_blogu_cozulur()
    {
        ushort[] g = new ushort[Icd.InGuvenlikBoyu];
        g[Icd.GvSonKomut] = (ushort)SistemKomutTuru.Caps;
        g[Icd.GvSonSonuc] = (ushort)SistemSonucu.Red;
        g[Icd.GvKomutSayaci] = 7;
        g[Icd.GvCapsRed] = 1;
        g[Icd.GvEstopKaynak] = (ushort)EstopKaynagi.Buton;
        g[Icd.GvGuvenliMod] = 1;
        g[Icd.GvLogDrops] = 0x0001;
        g[Icd.GvLogDrops + 1] = 0x01D8;      // 66008
        g[Icd.GvEnjeksiyon] = 1;
        for (int k = 0; k < Icd.AzamiRobot; k++)
        {
            g[Icd.GvCapsOverride + k] = 0xFFFF;
        }
        g[Icd.GvCapsOverride + 3] = (ushort)Yetenek.Move;

        GuvenlikOzeti o = TaniCozucu.Guvenlik(g)!;
        Assert.That((o.SonKomut, o.SonSonuc, o.KomutSayaci, o.CapsRed),
                    Is.EqualTo((SistemKomutTuru.Caps, SistemSonucu.Red, (ushort)7, (ushort)1)));
        Assert.That(o.EstopKaynak, Is.EqualTo(EstopKaynagi.Buton));
        Assert.That(o.GuvenliMod && o.EnjeksiyonAcik, Is.True);
        Assert.That(o.LogDrops, Is.EqualTo(66008u));
        Assert.That(o.CapsOverride[3], Is.EqualTo(Yetenek.Move));
        Assert.That((ushort)o.CapsOverride[0], Is.EqualTo(0xFFFF));
    }

    [Test]
    public void Ariza_devri_blogu_cozulur()
    {
        ushort[] r = new ushort[Icd.InDevirBoyu];
        r[Icd.DvRobotAriza] = 3;
        r[Icd.DvDevir] = 2;
        r[Icd.DvKurtarma] = 1;
        r[Icd.DvSonDevirMs] = 50;
        r[Icd.DvEnUzunDevirMs] = 0xFFFF;
        r[Icd.DvArizaliMaske] = 0x0201;
        r[Icd.DvStale] = 4;
        r[Icd.DvArizaIzinli] = 1;
        r[Icd.DvRobot + 9] = (ushort)(((int)ArizaTespiti.Hb << 8) | (int)ArizaKodu.Comm);

        DevirOzeti o = TaniCozucu.Devir(r)!;
        Assert.That((o.RobotAriza, o.Devir, o.Kurtarma, o.SonDevirMs, o.EnUzunDevirMs, o.Stale),
                    Is.EqualTo(((ushort)3, (ushort)2, (ushort)1, (ushort)50, (ushort)0xFFFF, (ushort)4)));
        Assert.That(o.ArizaIzinli && o.Arizali(0) && o.Arizali(9) && !o.Arizali(1) && !o.Arizali(16), Is.True);
        Assert.That(o.Robotlar[9], Is.EqualTo((ArizaTespiti.Hb, ArizaKodu.Comm)));
        Assert.That(o.Robotlar[0], Is.EqualTo((ArizaTespiti.Yok, ArizaKodu.Yok)));
        Assert.That(TaniCozucu.Devir(new ushort[5]), Is.Null);
        Assert.That(TaniAdlari.Arizalar, Has.Length.EqualTo((int)ArizaKodu.Takili + 1));
        Assert.That(TaniAdlari.Tespit(ArizaTespiti.Kira), Is.EqualTo("kira doldu"));
        Assert.That(TaniAdlari.Komut(SistemKomutTuru.RobotAriza), Is.EqualTo("ROBOT_ARIZA"));
    }

    [Test]
    public void CFSR_HFSR_ve_WDG_maskesi_adlandirilir()
    {
        Assert.That(TaniCozucu.Cfsr(0x02000000), Is.EqualTo("DIVBYZERO"));
        Assert.That(TaniCozucu.Cfsr(0x00000082), Is.EqualTo("DACCVIOL|MMARVALID"));
        Assert.That(TaniCozucu.Cfsr(0x00020000), Is.EqualTo("INVSTATE"));
        Assert.That(TaniCozucu.Cfsr(0), Is.EqualTo("-"));
        Assert.That(TaniCozucu.MmfarGecerli(0x82) && !TaniCozucu.BfarGecerli(0x82), Is.True);
        Assert.That(TaniCozucu.Hfsr(0x40000000), Is.EqualTo("FORCED"));
        Assert.That(TaniAdlari.WdgMaskesi(0x120), Is.EqualTo("Dispatcher, Robot10"));
        Assert.That(TaniAdlari.WdgMaskesi(0), Is.EqualTo("-"));
        Assert.That(TaniCozucu.ExcReturn(0xFFFFFFFD), Does.Contain("PSP"));
        Assert.That(TaniCozucu.ExcReturn(0xFFFFFFE9), Does.Contain("MSP").And.Contain("FPU"));
        Assert.That(TaniAdlari.Enjeksiyonlar, Has.Length.EqualTo((int)EnjeksiyonTuru.LogSeli + 1));
    }

    [Test]
    public void Addr2line_ciktisi_ayristirilir_IAR_etiketleri_temizlenir()
    {
        // arm-none-eabi-addr2line -f -C, IAR Debug ELF'iyle gercek cikti
        const string cikti =
            "??enjeksiyon_denetle_4\r\n" +
            "C:\\x\\firmware\\App\\diag\\enjeksiyon.c:?\r\n" +
            "enjeksiyon_denetle\r\n" +
            "C:\\x\\firmware\\App\\diag/enjeksiyon.c:138 (discriminator 2)\r\n" +
            "??\r\n" +
            "??:0\r\n";
        IReadOnlyList<KaynakYeri> y = Addr2Line.Ayristir(cikti, [0x0800E146, 0x0800E14E, 0x00000010]);

        Assert.That(y[0].Fonksiyon, Is.EqualTo("enjeksiyon_denetle"));
        Assert.That(y[0].Satir, Is.Zero);
        Assert.That(y[1].Dosya, Does.EndWith("enjeksiyon.c"));
        Assert.That(y[1].Satir, Is.EqualTo(138));
        Assert.That(y[1].Kisa, Is.EqualTo("enjeksiyon.c:138 (enjeksiyon_denetle)"));
        Assert.That((y[2].Fonksiyon, y[2].Dosya, y[2].Satir), Is.EqualTo((string.Empty, string.Empty, 0)));
        Assert.That(y[2].Kisa, Is.EqualTo("?"));
    }

    [Test]
    public void Assert_kaydinda_PC_donus_adresi_oldugu_icin_bir_eksigi_sorulur()
    {
        FaultKaydi mem = TaniCozucu.Fault(FaultBlogu(FaultTipi.Mem, "Dispatcher"))!;
        FaultKaydi asr = TaniCozucu.Fault(FaultBlogu(FaultTipi.Assert, "Dispatcher"))!;

        Assert.That(Addr2Line.SorguAdresleri(mem), Is.EqualTo((0x08001234u, 0x080011FFu)));
        Assert.That(Addr2Line.SorguAdresleri(asr), Is.EqualTo((0x08001233u, 0x080011FFu)));
    }

    /// <summary>En kucuk ELF32 LE: .data (8 bayt), .strtab, .symtab, .bss (NOBITS).</summary>
    private static byte[] OrnekElf()
    {
        const uint adres = 0x0801B1F0;
        byte[] veri = [0x11, 0x22, 0x33, 0x44, 0x78, 0x56, 0x34, 0x12];
        byte[] str = Encoding.ASCII.GetBytes("\0hng_build_hash\0diger\0bss_deger\0");
        int veriOfs = 52, strOfs = veriOfs + veri.Length, symOfs = strOfs + str.Length;
        symOfs = (symOfs + 3) & ~3;
        int symBoy = 4 * 16;
        int shOfs = symOfs + symBoy;
        byte[] b = new byte[shOfs + (5 * 40)];
        b[0] = 0x7F;
        b[1] = (byte)'E';
        b[2] = (byte)'L';
        b[3] = (byte)'F';
        b[4] = 1;
        b[5] = 1;
        b[6] = 1;
        BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(0x20), (uint)shOfs);
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(0x2E), 40);
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(0x30), 5);
        veri.CopyTo(b, veriOfs);
        str.CopyTo(b, strOfs);

        void Sym(int i, uint isim, uint deger, ushort shndx)
        {
            int o = symOfs + (i * 16);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o), isim);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 4), deger);
            BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(o + 14), shndx);
        }
        Sym(1, 16, adres, 1);           // diger
        Sym(2, 1, adres + 4, 1);        // hng_build_hash
        Sym(3, 22, 0x24000000, 4);      // bss_deger

        void Bolum(int i, uint tip, uint addr, int ofs, int boy, uint link = 0, uint entsize = 0)
        {
            int o = shOfs + (i * 40);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 4), tip);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 12), addr);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 16), (uint)ofs);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 20), (uint)boy);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 24), link);
            BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(o + 36), entsize);
        }
        Bolum(1, 1, adres, veriOfs, veri.Length);
        Bolum(2, 3, 0, strOfs, str.Length);
        Bolum(3, 2, 0, symOfs, symBoy, 2, 16);
        Bolum(4, 8, 0x24000000, 0, 16);
        return b;
    }

    [Test]
    public void ELF_sembol_degeri_okunur()
    {
        byte[] elf = OrnekElf();
        Assert.That(ElfOkuyucu.SembolDegeri(elf, "hng_build_hash"), Is.EqualTo(0x12345678u));
        Assert.That(ElfOkuyucu.SembolDegeri(elf, "diger"), Is.EqualTo(0x44332211u));
        Assert.That(ElfOkuyucu.SembolDegeri(elf, "hng_build"), Is.Null, "onek eslesmesi sayilmaz");
        Assert.That(ElfOkuyucu.SembolDegeri(elf, "bss_deger"), Is.Null, ".bss'te deger yok");
        Assert.That(ElfOkuyucu.SembolDegeri(elf, "yok"), Is.Null);
        Assert.That(ElfOkuyucu.SembolDegeri(new byte[64], "hng_build_hash"), Is.Null, "ELF degil");
    }

    [Test]
    public void F7_guvenlik_sayaclari_cozulur()
    {
        // posta_kutusu.c posta_kodla: u32'ler yuksek word once
        ushort[] r = new ushort[Icd.InSecureStatBoyu];
        r[Icd.GsSonSayac + 1] = 20;
        r[Icd.GsKabul] = 1;
        r[Icd.GsKabul + 1] = 2;
        r[Icd.GsEtiketHatasi + 1] = 4;
        r[Icd.GsReplay + 1] = 2;
        r[Icd.GsBicim] = 3;
        r[Icd.GsSonSonuc] = (ushort)PostaSonucu.Deger;
        r[Icd.GsSonTip] = (ushort)MesajTipi.ModeSet;
        r[Icd.GsTlmSayac] = 0x0002;
        r[Icd.GsTlmSayac + 1] = 0x0010;
        r[Icd.GsArkaUc] = 1;

        PostaOzeti p = TaniCozucu.Posta(r)!;
        Assert.That((p.SonSayac, p.Kabul, p.EtiketHatasi, p.Replay, p.Bicim), Is.EqualTo((20u, 0x10002u, 4u, 2u, (ushort)3)));
        Assert.That((p.SonSonuc, p.SonTip), Is.EqualTo((PostaSonucu.Deger, MesajTipi.ModeSet)));
        Assert.That(p.TelemetriSayaci, Is.EqualTo(0x00020010u));
        Assert.That(p.ArkaUc, Is.EqualTo(KriptoArkaUcu.Donanim));
        Assert.That(TaniCozucu.Posta(null), Is.Null);
        Assert.That(TaniCozucu.Posta(new ushort[15]), Is.Null);
    }

    [Test]
    public void F7_kripto_olcum_blogu_cozulur()
    {
        Assert.That(Icd.KoSure + (4 * 2 * KriptoOlcumu.IsSayisi), Is.EqualTo(Icd.InKriptoOlcumBoyu));

        ushort[] r = new ushort[Icd.InKriptoOlcumBoyu];
        r[Icd.KoCrypDurum] = (ushort)CrypDurumu.Etkin;
        r[Icd.KoRevizyon] = 0x2003;
        r[Icd.KoTekrar] = 16;
        r[Icd.KoMhz] = 480;
        // is 2 (telemetri GMAC), arka uc 1 (CRYP): soguk 0x00011234, sicak 7319
        int b = Icd.KoSure + (4 * ((2 * 2) + 1));
        r[b] = 0x0001;
        r[b + 1] = 0x1234;
        r[b + 3] = 7319;

        KriptoOlcumu o = TaniCozucu.KriptoOlcumu(r)!;
        Assert.That((o.Durum, o.OzTest, o.Revizyon, o.Tekrar, o.Mhz),
                    Is.EqualTo((CrypDurumu.Etkin, (ushort)0, (ushort)0x2003, (ushort)16, (ushort)480)));
        Assert.That(o.OlcumVar, Is.True);
        Assert.That(o.Sure(2, KriptoArkaUcu.Donanim), Is.EqualTo(new KriptoSuresi(0x00011234u, 7319u)));
        Assert.That(o.Sure(2, KriptoArkaUcu.Yazilim), Is.EqualTo(new KriptoSuresi(0u, 0u)));
        Assert.That(o.Mikrosaniye(480), Is.EqualTo(1.0));
        Assert.That(TaniCozucu.KriptoOlcumu(null), Is.Null);
        Assert.That(TaniCozucu.KriptoOlcumu(new ushort[31]), Is.Null);

        // F8 zamanlama tablosu (test_wcet.c test_tablo_kodlama ile ayni ornek)
        ushort[] z = new ushort[Icd.InTimingTableBoyu];
        int rb = 8 * Icd.ZtSatirBoyu;
        z[rb + Icd.ZtCMax] = 0xFFFF;
        z[rb + Icd.ZtRMax] = 0x0001;
        z[rb + Icd.ZtRMax + 1] = 0x2345;
        z[rb + Icd.ZtKacirma] = 3;
        z[rb + Icd.ZtAsim] = 4;
        z[Icd.ZtIsSayisi + 16] = 0x0001;
        z[Icd.ZtIsSayisi + 17] = 0x86A0;
        z[Icd.ZtYigin + 8] = 96;
        z[Icd.ZtYigin + 0] = 0xFFFF;
        z[Icd.ZtSureS] = 1800;
        z[Icd.ZtCpuMax] = 171;
        z[Icd.ZtSifirlama] = 2;
        z[Icd.ZtSoguk] = 1;
        z[Icd.ZtBfsMax] = 180;
        z[Icd.ZtIsBfsMax] = 5;
        z[Icd.ZtBfsCagri] = 0x0001;
        z[Icd.ZtBfsCagri + 1] = 0x0002;
        z[Icd.ZtPlanSunulan + 1] = 40;
        z[Icd.ZtPlanBeklemeMax] = 0xFFFF;
        z[Icd.ZtPlanBirikmeMax] = 16;
        z[Icd.ZtPlanBayat] = 7;
        z[Icd.ZtPlanYolsuz] = 8;
        z[Icd.ZtPlanGec] = 9;
        z[Icd.ZtPlanParam] = 0x0203;
        ZamanlamaOzeti zo = TaniCozucu.Zamanlama(z)!;
        ZamanlamaSatiri robot = zo.Satirlar[8];
        Assert.That((robot.Sinif.Ad, robot.CMaxUs, robot.RMaxUs, robot.Kacirma, robot.Asim, robot.IsSayisi),
                    Is.EqualTo(("Robot (16)", 0xFFFFu, 0x00012345u, (ushort)3, (ushort)4, 100000u)));
        Assert.That(robot.YiginPayi, Is.EqualTo(0.25));
        Assert.That(zo.Satirlar[0].YiginPayi, Is.Null);
        Assert.That((zo.SureS, zo.CpuMaxBinde, zo.Sifirlama, zo.Soguk),
                    Is.EqualTo(((ushort)1800, (ushort)171, (ushort)2, true)));
        Assert.That(zo.Satirlar.Count, Is.EqualTo(Icd.WcetSinifSayisi));
        Assert.That(ZamanlamaSiniflari.Tablo.Length, Is.EqualTo(Icd.WcetSinifSayisi));
        Assert.That(zo.Plan, Is.EqualTo(new PlanOzeti(180, 5, 0x00010002u, 40u, 0xFFFF, 16, 7, 8, 9, 2, 3)));
        Assert.That(zo.Plan.PlanlayiciVar, Is.True);
        Assert.That(zo.Satirlar[Icd.WcetSinifSayisi - 1].Sinif.Ad, Is.EqualTo("Planlayıcı"));
        Assert.That(TaniCozucu.Zamanlama(new ushort[100]), Is.Null);

        // Simulator: CRYP yok, oz test denenmedi, olcum yok
        ushort[] sim = new ushort[Icd.InKriptoOlcumBoyu];
        sim[Icd.KoOzTest] = KriptoOlcumu.OzTestYok;
        KriptoOlcumu s = TaniCozucu.KriptoOlcumu(sim)!;
        Assert.That((s.Durum, s.OlcumVar), Is.EqualTo((CrypDurumu.Yok, false)));
    }

    [Test]
    public void IAR_Debug_ELF_inde_build_hash_build_info_h_ile_ayni()
    {
        string kok = DepoKoku.Bul();
        string elf = Path.Combine(kok, "firmware", "EWARM", "Debug", "Exe", "nefes_led.out");
        string[] basliklar = Directory.Exists(Path.Combine(kok, "firmware"))
            ? Directory.GetFiles(Path.Combine(kok, "firmware"), "build_info.h", SearchOption.AllDirectories)
            : [];
        Assume.That(File.Exists(elf) && (basliklar.Length > 0), "IAR derlemesi yok (CI)");

        System.Text.RegularExpressions.Match m = System.Text.RegularExpressions.Regex.Match(
            File.ReadAllText(basliklar[0]), @"HNG_BUILD_HASH\s+0x([0-9A-Fa-f]{8})");
        Assume.That(m.Success, "build_info.h bicimi");
        uint beklenen = Convert.ToUInt32(m.Groups[1].Value, 16);
        Assert.That(ElfOkuyucu.SembolDegeri(elf, "hng_build_hash"), Is.EqualTo(beklenen));
    }
}
