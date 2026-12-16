using System.Globalization;
using System.Text;

namespace Hangar.Core;

// F5 tani kodlari: fault kaydi (fault_kayit.h), sistem komutu (regmap.h),
// fault enjeksiyonu (enjeksiyon.h), E-STOP kaynagi (modlar.h).
// F6: robot arizasi (hangar_types.h HNG_ARIZA_*), tespit (dispatcher.h
// DSP_TESPIT_*), ariza devri blogu (regmap.h REG_DV_*).
// IcdUyumTestleri bunlari C basliklariyla karsilastirir.

/// <summary>Fault tipi (FAULT_*).</summary>
public enum FaultTipi : ushort
{
    Yok = 0,
    Hard = 1,
    Mem = 2,
    Bus = 3,
    Usage = 4,
    Assert = 5,
    StackOvf = 6,
    Iwdg = 7,
}

/// <summary>Sistem komutu (SYS_KOMUT_*, HR 20).</summary>
public enum SistemKomutTuru : ushort
{
    Yok = 0,
    KaraKutu = 1,       // BLACKBOX_DUMP
    EstopKaldir = 2,    // ESTOP_RELEASE (F7: yalnizca guvenli posta kutusundan)
    Mod = 3,            // MODE_SET: arg1 depo, arg2 mod
    Caps = 4,           // CAPS_OVERRIDE: arg1 robot k, arg2 maske
    Enjeksiyon = 5,     // FAULT_INJECT: arg1 tur (yalnizca debug)
    RobotAriza = 6,     // F6: arg1 robot k, arg2 ArizaKodu | ArizaKalici (0 onar; debug / simulator)
    ZamanlamaSifirla = 7, // F8: zamanlama tablosunu (1700-1819) sifirla
}

/// <summary>Robot arizasi (HNG_ARIZA_*).</summary>
public enum ArizaKodu : byte
{
    Yok = 0,
    Motor = 1,      // robot durur, FAULT_REPORT gonderir
    Batarya = 2,    // batarya %0, FAULT_REPORT
    Comm = 3,       // robot susar: heartbeat yok
    Takili = 4,     // program donar, heartbeat surer: kira dolar
}

/// <summary>F6 servis mesaji / log olayi islemi (HNG_SERVIS_*).</summary>
public enum ServisIslemi : byte
{
    Ustlen = 1,
    Basla = 2,
    Bitti = 3,
    Birak = 4,
}

/// <summary>F6: arizali robotu kim onardi (HNG_ONARIM_*, ROBOT_ARIZA args[8]).</summary>
public enum Onaran : byte
{
    Elle = 0,
    Kendi = 1,
    Servis = 2,
}

/// <summary>Dispatcher'in arizayi nasil gordugu (DSP_TESPIT_*).</summary>
public enum ArizaTespiti : byte
{
    Yok = 0,
    Hb = 1,
    Rapor = 2,
    Kira = 3,
}

/// <summary>Sistem komutunun sonucu (SYS_SONUC_*).</summary>
public enum SistemSonucu : ushort
{
    Yok = 0,
    Tamam = 1,
    Red = 2,
    Degismedi = 3,
    Dolu = 4,
}

/// <summary>Fault enjeksiyonu (ENJ_*).</summary>
public enum EnjeksiyonTuru : ushort
{
    Yok = 0,
    NullYaz = 1,
    SifiraBol = 2,
    NullFonk = 3,
    Yigin = 4,
    Assert = 5,
    HangRobot = 6,
    SonsuzDongu = 7,
    MesgulDongu = 8,
    TersKilit = 9,
    Deadlock = 10,
    LogSeli = 11,
}

/// <summary>E-STOP'u kuran (ESTOP_SRC_*).</summary>
public enum EstopKaynagi : ushort
{
    Yok = 0,
    Buton = 1,
    Modbus = 2,
}

/// <summary>Fault kaydi (input 400-431). Tipi YOK ise kayit yoktur.</summary>
public sealed record FaultKaydi(
    FaultTipi Tip,
    int Ardisik,
    uint Pc,
    uint Lr,
    uint Cfsr,
    uint Hfsr,
    uint Mmfar,
    uint Bfar,
    uint WdgMaske,
    uint TickMs,
    uint Satir,
    string Gorev,
    uint Xpsr,
    uint ExcReturn);

/// <summary>Guvenlik blogu (input 440-471).</summary>
public sealed record GuvenlikOzeti(
    SistemKomutTuru SonKomut,
    SistemSonucu SonSonuc,
    ushort KomutSayaci,
    ushort CapsRed,
    EstopKaynagi EstopKaynak,
    ushort EstopSayisi,
    ushort Ardisik,
    bool GuvenliMod,
    ushort KorunanKayit,
    ushort LogSeq,
    uint LogKayit,
    uint LogDrops,
    ushort LogCerceve,
    bool EnjeksiyonAcik,
    IReadOnlyList<Yetenek> CapsOverride);

/// <summary>F8 gorev sinifi (wcet_cekirdek.c wcet_siniflar, gorev_tablosu.h).</summary>
public sealed record ZamanlamaSinifi(string Ad, int Oncelik, uint ButceUs, uint DUs, uint YiginKelime);

/// <summary>F8 zamanlama tablosunun bir satiri; sureler us, son sifirlamadan beri.</summary>
public sealed record ZamanlamaSatiri(
    ZamanlamaSinifi Sinif,
    uint CMaxUs,
    uint RMaxUs,
    ushort Kacirma,
    ushort Asim,
    uint IsSayisi,
    ushort EnAzBosYigin)
{
    /// <summary>En az bos yigin / yigin boyu; olculmediyse null.</summary>
    public double? YiginPayi => EnAzBosYigin == 0xFFFF ? null : (double)EnAzBosYigin / Sinif.YiginKelime;
}

/// <summary>F8 yol planlama olcumu (input 1808-1819): BFS suresi ve planlayici sayaclari.</summary>
public sealed record PlanOzeti(
    ushort BfsMaxUs,
    ushort IsBfsMax,
    uint BfsCagri,
    uint Sunulan,
    ushort BeklemeMaxUs,
    ushort BirikmeMax,
    ushort Bayat,
    ushort Yolsuz,
    ushort Gec,
    int PeriyotMs,
    int Parti)
{
    /// <summary>Planlayici calisiyor mu (T_PLAN bildirildi).</summary>
    public bool PlanlayiciVar => PeriyotMs > 0;
}

/// <summary>F8 zamanlama tablosu (input 1700-1819).</summary>
public sealed record ZamanlamaOzeti(
    IReadOnlyList<ZamanlamaSatiri> Satirlar,
    ushort SureS,
    ushort CpuMaxBinde,
    ushort Sifirlama,
    bool Soguk,
    PlanOzeti Plan);

/// <summary>F8 zamanlama tablosunun satir sirasi (WCET_*); butce ve D dokumandan,
/// robot ve NetTx icin D = T = 2 ms (500 Hz adim ve telemetri). Oncelikler
/// deadline-monotonic (gorev_tablosu.h).</summary>
public static class ZamanlamaSiniflari
{
    public static readonly ZamanlamaSinifi[] Tablo =
    [
        new("Safety", 13, 60, 2000, 256),
        new("EMAC", 12, 60, 1000, 1024),
        new("IP-task", 11, 60, 1000, 768),
        new("Tmr Svc", 7, 10, 5000, 384),
        new("ModbusSrv", 6, 250, 10000, 1024),
        new("BusRouter", 5, 50, 10000, 384),
        new("NetTx", 9, 700, 2000, 1024),
        new("Dispatcher", 4, 650, 20000, 768),     // dokumanda 400; F8 olcumuyle
        new("Robot (16)", 10, 40, 2000, 384),
        new("WdgMgr", 3, 20, 100000, 256),
        new("Logger", 2, 500, 100000, 512),
        new("Monitor", 1, 300, 1000000, 256),
        new("Planlayıcı", 8, 600, 2000, 256),
    ];
}

/// <summary>F7 kripto arka ucu (input 2093).</summary>
public enum KriptoArkaUcu : ushort
{
    Yazilim = 0,    // TF-PSA-Crypto
    Donanim = 1,    // H753 CRYP
}

/// <summary>F7 guvenlik sayaclari (input 2080-2095, posta_kutusu.c posta_kodla).</summary>
public sealed record PostaOzeti(
    uint SonSayac,
    uint Kabul,
    uint EtiketHatasi,
    uint Replay,
    ushort Bicim,
    PostaSonucu SonSonuc,
    MesajTipi SonTip,
    uint TelemetriSayaci,
    KriptoArkaUcu ArkaUc);

/// <summary>CRYP biriminin durumu (input 2096, kripto.h kripto_cryp_durum_t).</summary>
public enum CrypDurumu : ushort
{
    Yok = 0,        // birim yok (simulator)
    Etkin = 1,      // oz test gecti, GCM donanimda
    TestKaldi = 2,  // oz test kaldi: yazilimda kalindi
    Kapali = 3,     // oz test gecti, derlemede kapali (HNG_KRIPTO_CRYP 0)
}

/// <summary>Bir isin acilis olcumu (dongu): onbellek bosaltilarak en kotu, sicakken en iyi.</summary>
public readonly record struct KriptoSuresi(uint SogukMax, uint SicakMin);

/// <summary>
/// F7 kripto arka ucu ve acilis olcumu (input 2096-2127, kripto.c
/// kripto_olcum_kodla). Isler: 0 posta cozme 118 B, 1 posta sifreleme 3 B,
/// 2 telemetri GMAC 446 B.
/// </summary>
public sealed record KriptoOlcumu(
    CrypDurumu Durum,
    ushort OzTest,
    ushort Revizyon,
    ushort Tekrar,
    ushort Mhz,
    IReadOnlyList<KriptoSuresi> Sureler)
{
    public const int IsSayisi = 3;
    public const ushort OzTestYok = 0xFFFF;

    public bool OlcumVar => (Tekrar > 0) && (Mhz > 0);

    public KriptoSuresi Sure(int isNo, KriptoArkaUcu arkaUc) => Sureler[(2 * isNo) + (int)arkaUc];

    public double Mikrosaniye(uint dongu) => Mhz == 0 ? 0 : (double)dongu / Mhz;
}

/// <summary>F6 ariza devri blogu (input 1600-1631).</summary>
public sealed record DevirOzeti(
    ushort RobotAriza,
    ushort KiraDoldu,
    ushort Devir,
    ushort Kurtarma,
    ushort DevirTamam,
    ushort DevirBasarisiz,
    ushort RobotDonen,
    ushort SonDevirMs,
    ushort EnUzunDevirMs,
    ushort ArizaliMaske,
    ushort Stale,
    bool ArizaIzinli,
    IReadOnlyList<(ArizaTespiti Tespit, ArizaKodu Kod)> Robotlar,
    ushort KendiToparlama = 0,
    ushort ServisUstlenme = 0,
    ushort ServisOnarim = 0,
    ushort EnUzunServisDs = 0)
{
    /// <summary>Dispatcher robot k'yi arizali sayiyor mu?</summary>
    public bool Arizali(int k) => (k >= 0) && (k < 16) && (((ArizaliMaske >> k) & 1) != 0);
}

public static class TaniCozucu
{
    /// <summary>Gorev adi register'lari (2 karakter / register, ilk karakter ust baytta, 0 ile biter).</summary>
    public static string GorevAdi(IReadOnlyList<ushort> r, int ilk, int registerSayisi)
    {
        StringBuilder sb = new();
        for (int i = 0; i < registerSayisi; i++)
        {
            foreach (int b in new[] { r[ilk + i] >> 8, r[ilk + i] & 0xFF })
            {
                if (b == 0)
                {
                    return sb.ToString();
                }
                sb.Append((b is >= 0x20 and < 0x7F) ? (char)b : '?');
            }
        }
        return sb.ToString();
    }

    /// <summary>32 register'lik fault blogu; tip 0 (kayit yok) ise null.</summary>
    public static FaultKaydi? Fault(IReadOnlyList<ushort>? r)
    {
        if ((r is null) || (r.Count < Icd.InFaultRecordBoyu) || (r[Icd.FregTip] == 0))
        {
            return null;
        }
        uint U(int i) => Cozucu.U32(r[i], r[i + 1]);
        return new FaultKaydi(
            Tip: (FaultTipi)r[Icd.FregTip],
            Ardisik: r[Icd.FregArdisik],
            Pc: U(Icd.FregPc),
            Lr: U(Icd.FregLr),
            Cfsr: U(Icd.FregCfsr),
            Hfsr: U(Icd.FregHfsr),
            Mmfar: U(Icd.FregMmfar),
            Bfar: U(Icd.FregBfar),
            WdgMaske: U(Icd.FregWdgMaske),
            TickMs: U(Icd.FregTick),
            Satir: U(Icd.FregSatir),
            Gorev: GorevAdi(r, Icd.FregGorev, Icd.FaultGorevAdi / 2),
            Xpsr: U(Icd.FregXpsr),
            ExcReturn: U(Icd.FregExcReturn));
    }

    public static GuvenlikOzeti? Guvenlik(IReadOnlyList<ushort>? r)
    {
        if ((r is null) || (r.Count < Icd.InGuvenlikBoyu))
        {
            return null;
        }
        Yetenek[] caps = new Yetenek[Icd.AzamiRobot];
        for (int k = 0; k < caps.Length; k++)
        {
            caps[k] = (Yetenek)r[Icd.GvCapsOverride + k];
        }
        return new GuvenlikOzeti(
            SonKomut: (SistemKomutTuru)r[Icd.GvSonKomut],
            SonSonuc: (SistemSonucu)r[Icd.GvSonSonuc],
            KomutSayaci: r[Icd.GvKomutSayaci],
            CapsRed: r[Icd.GvCapsRed],
            EstopKaynak: (EstopKaynagi)r[Icd.GvEstopKaynak],
            EstopSayisi: r[Icd.GvEstopSayisi],
            Ardisik: r[Icd.GvArdisik],
            GuvenliMod: r[Icd.GvGuvenliMod] != 0,
            KorunanKayit: r[Icd.GvKorunanKayit],
            LogSeq: r[Icd.GvLogSeq],
            LogKayit: Cozucu.U32(r[Icd.GvLogKayit], r[Icd.GvLogKayit + 1]),
            LogDrops: Cozucu.U32(r[Icd.GvLogDrops], r[Icd.GvLogDrops + 1]),
            LogCerceve: r[Icd.GvLogCerceve],
            EnjeksiyonAcik: r[Icd.GvEnjeksiyon] != 0,
            CapsOverride: caps);
    }

    public static PostaOzeti? Posta(IReadOnlyList<ushort>? r)
    {
        if ((r is null) || (r.Count < Icd.InSecureStatBoyu))
        {
            return null;
        }
        uint U(int i) => Cozucu.U32(r[i], r[i + 1]);
        return new PostaOzeti(
            SonSayac: U(Icd.GsSonSayac),
            Kabul: U(Icd.GsKabul),
            EtiketHatasi: U(Icd.GsEtiketHatasi),
            Replay: U(Icd.GsReplay),
            Bicim: r[Icd.GsBicim],
            SonSonuc: (PostaSonucu)r[Icd.GsSonSonuc],
            SonTip: (MesajTipi)r[Icd.GsSonTip],
            TelemetriSayaci: U(Icd.GsTlmSayac),
            ArkaUc: (KriptoArkaUcu)r[Icd.GsArkaUc]);
    }

    public static ZamanlamaOzeti? Zamanlama(IReadOnlyList<ushort>? r)
    {
        if ((r is null) || (r.Count < Icd.InTimingTableBoyu))
        {
            return null;
        }
        ZamanlamaSatiri[] satirlar = new ZamanlamaSatiri[Icd.WcetSinifSayisi];
        for (int s = 0; s < satirlar.Length; s++)
        {
            int b = s * Icd.ZtSatirBoyu;
            int n = Icd.ZtIsSayisi + (2 * s);
            satirlar[s] = new ZamanlamaSatiri(
                ZamanlamaSiniflari.Tablo[s],
                CMaxUs: r[b + Icd.ZtCMax],
                RMaxUs: Cozucu.U32(r[b + Icd.ZtRMax], r[b + Icd.ZtRMax + 1]),
                Kacirma: r[b + Icd.ZtKacirma],
                Asim: r[b + Icd.ZtAsim],
                IsSayisi: Cozucu.U32(r[n], r[n + 1]),
                EnAzBosYigin: r[Icd.ZtYigin + s]);
        }
        PlanOzeti plan = new(
            BfsMaxUs: r[Icd.ZtBfsMax],
            IsBfsMax: r[Icd.ZtIsBfsMax],
            BfsCagri: Cozucu.U32(r[Icd.ZtBfsCagri], r[Icd.ZtBfsCagri + 1]),
            Sunulan: Cozucu.U32(r[Icd.ZtPlanSunulan], r[Icd.ZtPlanSunulan + 1]),
            BeklemeMaxUs: r[Icd.ZtPlanBeklemeMax],
            BirikmeMax: r[Icd.ZtPlanBirikmeMax],
            Bayat: r[Icd.ZtPlanBayat],
            Yolsuz: r[Icd.ZtPlanYolsuz],
            Gec: r[Icd.ZtPlanGec],
            PeriyotMs: r[Icd.ZtPlanParam] >> 8,
            Parti: r[Icd.ZtPlanParam] & 0xFF);
        return new ZamanlamaOzeti(satirlar, r[Icd.ZtSureS], r[Icd.ZtCpuMax], r[Icd.ZtSifirlama],
                                  r[Icd.ZtSoguk] != 0, plan);
    }

    public static KriptoOlcumu? KriptoOlcumu(IReadOnlyList<ushort>? r)
    {
        if ((r is null) || (r.Count < Icd.InKriptoOlcumBoyu))
        {
            return null;
        }
        KriptoSuresi[] sureler = new KriptoSuresi[2 * Hangar.Core.KriptoOlcumu.IsSayisi];
        for (int i = 0; i < sureler.Length; i++)
        {
            int b = Icd.KoSure + (4 * i);
            sureler[i] = new KriptoSuresi(Cozucu.U32(r[b], r[b + 1]), Cozucu.U32(r[b + 2], r[b + 3]));
        }
        return new KriptoOlcumu(
            Durum: (CrypDurumu)r[Icd.KoCrypDurum],
            OzTest: r[Icd.KoOzTest],
            Revizyon: r[Icd.KoRevizyon],
            Tekrar: r[Icd.KoTekrar],
            Mhz: r[Icd.KoMhz],
            Sureler: sureler);
    }

    public static DevirOzeti? Devir(IReadOnlyList<ushort>? r)
    {
        if ((r is null) || (r.Count < Icd.InDevirBoyu))
        {
            return null;
        }
        (ArizaTespiti, ArizaKodu)[] robotlar = new (ArizaTespiti, ArizaKodu)[Icd.AzamiRobot];
        for (int k = 0; k < robotlar.Length; k++)
        {
            ushort d = r[Icd.DvRobot + k];
            robotlar[k] = ((ArizaTespiti)(d >> 8), (ArizaKodu)(d & 0xFF));
        }
        return new DevirOzeti(
            RobotAriza: r[Icd.DvRobotAriza],
            KiraDoldu: r[Icd.DvKiraDoldu],
            Devir: r[Icd.DvDevir],
            Kurtarma: r[Icd.DvKurtarma],
            DevirTamam: r[Icd.DvDevirTamam],
            DevirBasarisiz: r[Icd.DvDevirBasarisiz],
            RobotDonen: r[Icd.DvRobotDonen],
            SonDevirMs: r[Icd.DvSonDevirMs],
            EnUzunDevirMs: r[Icd.DvEnUzunDevirMs],
            ArizaliMaske: r[Icd.DvArizaliMaske],
            Stale: r[Icd.DvStale],
            ArizaIzinli: r[Icd.DvArizaIzinli] != 0,
            Robotlar: robotlar,
            KendiToparlama: r[Icd.DvKendiToparlama],
            ServisUstlenme: r[Icd.DvServisUstlenme],
            ServisOnarim: r[Icd.DvServisOnarim],
            EnUzunServisDs: r[Icd.DvEnUzunServisDs]);
    }

    // ---- Cortex-M7 fault durum register'lari (ARMv7-M ARM B3.2.15-B3.2.18)

    private static readonly (int Bit, string Ad, string Aciklama)[] CfsrBitleri =
    [
        (0, "IACCVIOL", "komut erişim ihlali (MPU / XN bölge)"),
        (1, "DACCVIOL", "veri erişim ihlali (MPU)"),
        (3, "MUNSTKERR", "istisna dönüşünde yığından alma hatası (MPU)"),
        (4, "MSTKERR", "istisna girişinde yığına yazma hatası (MPU)"),
        (5, "MLSPERR", "FPU tembel kaydetme hatası (MPU)"),
        (7, "MMARVALID", "MMFAR geçerli"),
        (8, "IBUSERR", "komut getirme veri yolu hatası"),
        (9, "PRECISERR", "kesin veri yolu hatası (BFAR'daki adres)"),
        (10, "IMPRECISERR", "kesin olmayan veri yolu hatası"),
        (11, "UNSTKERR", "istisna dönüşünde veri yolu hatası"),
        (12, "STKERR", "istisna girişinde veri yolu hatası (yığın taşması?)"),
        (13, "LSPERR", "FPU tembel kaydetme veri yolu hatası"),
        (15, "BFARVALID", "BFAR geçerli"),
        (16, "UNDEFINSTR", "tanımsız komut"),
        (17, "INVSTATE", "geçersiz durum (Thumb biti 0: NULL fonksiyon işaretçisi?)"),
        (18, "INVPC", "geçersiz EXC_RETURN"),
        (19, "NOCP", "yardımcı işlemci yok"),
        (24, "UNALIGNED", "hizasız erişim"),
        (25, "DIVBYZERO", "sıfıra bölme"),
    ];

    private static readonly (int Bit, string Ad, string Aciklama)[] HfsrBitleri =
    [
        (1, "VECTTBL", "vektör tablosu okunamadı"),
        (30, "FORCED", "yetkisi kapalı / iç içe fault HardFault'a yükseldi"),
        (31, "DEBUGEVT", "hata ayıklama olayı"),
    ];

    /// <summary>CFSR'deki bitler: ("DIVBYZERO", "sifira bolme") listesi.</summary>
    public static IReadOnlyList<(string Ad, string Aciklama)> CfsrAyrinti(uint cfsr) => Bitler(CfsrBitleri, cfsr);

    public static IReadOnlyList<(string Ad, string Aciklama)> HfsrAyrinti(uint hfsr) => Bitler(HfsrBitleri, hfsr);

    /// <summary>"DACCVIOL|MMARVALID" bicimi; bit yoksa "-".</summary>
    public static string Cfsr(uint cfsr) => Kisa(CfsrBitleri, cfsr);

    public static string Hfsr(uint hfsr) => Kisa(HfsrBitleri, hfsr);

    public static bool MmfarGecerli(uint cfsr) => (cfsr & (1u << 7)) != 0;

    public static bool BfarGecerli(uint cfsr) => (cfsr & (1u << 15)) != 0;

    private static List<(string, string)> Bitler((int Bit, string Ad, string Aciklama)[] tablo, uint deger) =>
        [.. tablo.Where(t => (deger & (1u << t.Bit)) != 0).Select(t => (t.Ad, t.Aciklama))];

    private static string Kisa((int Bit, string Ad, string Aciklama)[] tablo, uint deger)
    {
        string s = string.Join("|", tablo.Where(t => (deger & (1u << t.Bit)) != 0).Select(t => t.Ad));
        return s.Length == 0 ? "-" : s;
    }

    /// <summary>EXC_RETURN: hangi yigin ve FPU cercevesi.</summary>
    public static string ExcReturn(uint e)
    {
        if ((e & 0xFFFFFF00u) != 0xFFFFFF00u)
        {
            return string.Format(CultureInfo.InvariantCulture, "0x{0:X8}", e);
        }
        string yigin = (e & 0x4) != 0 ? "PSP (görev)" : "MSP (kesme / çekirdek)";
        string fpu = (e & 0x10) == 0 ? ", FPU çerçevesi" : string.Empty;
        return string.Format(CultureInfo.InvariantCulture, "0x{0:X8}: {1}{2}", e, yigin, fpu);
    }
}

public static class TaniAdlari
{
    private static readonly string[] FaultTipleri =
        ["-", "HARD", "MEM", "BUS", "USAGE", "ASSERT", "STACK_OVF", "IWDG"];

    private static readonly string[] FaultAciklamalari =
    [
        "kayıt yok",
        "HardFault (yükseltilmiş fault)",
        "MemManage (MPU / erişim ihlali)",
        "BusFault (veri yolu hatası)",
        "UsageFault (tanımsız komut, sıfıra bölme, geçersiz durum)",
        "configASSERT",
        "yığın taşması (vApplicationStackOverflowHook)",
        "IWDG reseti (watchdog)",
    ];

    private static readonly string[] Komutlar =
        ["-", "BLACKBOX_DUMP", "ESTOP_RELEASE", "MODE_SET", "CAPS_OVERRIDE", "FAULT_INJECT", "ROBOT_ARIZA"];

    /// <summary>F6 ariza kodu: (ad, ne olur).</summary>
    public static readonly (string Ad, string Aciklama)[] Arizalar =
    [
        ("-", "arıza yok / onarıldı"),
        ("MOTOR", "robot durur ve arızayı bildirir (FAULT_REPORT); servis robotu onarır (20 s)"),
        ("BATARYA", "batarya %0, robot durur ve bildirir; servis robotu değiştirir (10 s)"),
        ("İLETİŞİM", "robot susar: heartbeat kesilir (300 ms'de tespit); 5 s sonra kendini toparlar"),
        ("TAKILI", "program donar, heartbeat sürer: kira dolar (1000 ms); 3 s sonra watchdog toparlar"),
    ];

    private static readonly string[] ServisIslemleri = ["-", "üstlendi", "onarıma başladı", "onardı", "bıraktı"];
    private static readonly string[] Onaranlar = ["elle", "kendini toparladı", "servis robotu"];

    private static readonly string[] Tespitler = ["-", "heartbeat kesildi", "robot bildirdi", "kira doldu"];

    private static readonly string[] Sonuclar = ["-", "TAMAM", "RED (NACK)", "DEĞİŞMEDİ", "DOLU"];
    private static readonly string[] EstopKaynaklari = ["-", "buton (PC13)", "Modbus (coil 0)"];

    /// <summary>wdg.h slotlari (wdg.c gorev adlariyla ayni).</summary>
    public static readonly string[] WdgSlotlari =
    [
        "Safety", "TmrSvc", "ModbusSrv", "BusRouter", "NetTx", "Dispatcher", "Logger", "Monitor",
        "Robot10", "Robot11", "Robot12", "Robot13", "Robot14", "Robot15", "Robot16", "Robot17",
        "Robot18", "Robot19", "Robot1A", "Robot1B", "Robot1C", "Robot1D", "Robot1E", "Robot1F",
        "Planlayici",
    ];

    /// <summary>Enjeksiyon turu: (kisa ad, beklenen sonuc).</summary>
    public static readonly (string Ad, string Beklenen)[] Enjeksiyonlar =
    [
        ("-", "-"),
        ("NULL adrese yazma", "MEM (MPU), Dispatcher, enjeksiyon.c satırı"),
        ("sıfıra bölme", "USAGE (DIVBYZERO), Dispatcher"),
        ("NULL fonksiyon işaretçisi", "MEM (IACCVIOL) / USAGE (INVSTATE), Dispatcher, PC 0, LR çağıran satır"),
        ("yığın taşması", "STACK_OVF, Dispatcher"),
        ("configASSERT", "ASSERT, enjeksiyon.c satırı"),
        ("Robot10 takılır (HANG)", "IWDG, WDG maskesi Robot10"),
        ("Dispatcher sonsuz döngü", "IWDG (açlık), görev Dispatcher"),
        ("öncelik 10 meşgul döngü", "IWDG (açlık), görev Mesgul10; Modbus da durur, cevap gelmez (tekrar basmayın)"),
        ("ters kilit sırası", "ASSERT, kilit.c (lock_take)"),
        ("deadlock (Dispatcher + Robot10)", "IWDG, WDG maskesi Dispatcher, Robot10"),
        ("log seli (600 olay)", "reset yok: LOG_DROPS artar, SEQ boşluğu"),
    ];

    private static string Bul(string[] tablo, int kod) =>
        (kod >= 0) && (kod < tablo.Length) ? tablo[kod] : $"? ({kod})";

    public static string Fault(FaultTipi t) => Bul(FaultTipleri, (int)t);
    public static string FaultAciklama(FaultTipi t) => Bul(FaultAciklamalari, (int)t);
    public static string Komut(SistemKomutTuru k) => Bul(Komutlar, (int)k);
    public static string Sonuc(SistemSonucu s) => Bul(Sonuclar, (int)s);
    public static string Estop(EstopKaynagi k) => Bul(EstopKaynaklari, (int)k);
    public static string Tespit(ArizaTespiti t) => Bul(Tespitler, (int)t);
    public static string Servis(ServisIslemi i) => Bul(ServisIslemleri, (int)i);
    public static string OnaranAdi(Onaran o) => Bul(Onaranlar, (int)o);

    public static string Ariza(ArizaKodu k) =>
        ((int)k >= 0) && ((int)k < Arizalar.Length) ? Arizalar[(int)k].Ad : $"? ({(int)k})";

    public static string Enjeksiyon(EnjeksiyonTuru t) =>
        ((int)t >= 0) && ((int)t < Enjeksiyonlar.Length) ? Enjeksiyonlar[(int)t].Ad : $"? ({(int)t})";

    /// <summary>WDG maskesindeki slot adlari: "Dispatcher, Robot10"; bos ise "-".</summary>
    public static string WdgMaskesi(uint maske)
    {
        List<string> adlar = [];
        for (int i = 0; i < 32; i++)
        {
            if ((maske & (1u << i)) != 0)
            {
                adlar.Add(i < WdgSlotlari.Length ? WdgSlotlari[i] : $"slot {i}");
            }
        }
        return adlar.Count == 0 ? "-" : string.Join(", ", adlar);
    }
}
