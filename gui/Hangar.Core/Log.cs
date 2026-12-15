using System.Buffers.Binary;
using System.Globalization;

namespace Hangar.Core;

/// <summary>Log kaynagi (LOG_SRC_*); robotlar kendi id'leriyle (0x10..0x1F).</summary>
public enum LogKaynagi : byte
{
    Sistem = 0x01,
    Safety = 0x02,
    Modbus = 0x03,
    Bus = 0x04,
    NetTx = 0x05,
    Dispatcher = 0x06,
    Wdg = 0x07,
    Logger = 0x08,
    Monitor = 0x09,
    Isr = 0x0A,
}

/// <summary>Olay katalogu (log_kayit.h EVT_*).</summary>
public enum OlayKodu : ushort
{
    Boot = 0x0001,
    LinkUp = 0x0002,
    LinkDown = 0x0003,
    ModeChange = 0x0004,
    Estop = 0x0005,
    EstopRelease = 0x0006,
    SafeMode = 0x0007,
    CapsOverride = 0x0008,
    CapsNack = 0x0009,
    FaultRecord = 0x000A,
    WdgStuck = 0x000B,
    FaultInject = 0x000C,
    BlackboxDump = 0x000D,
    OrderNew = 0x0010,
    OrderDone = 0x0011,
    JobAssign = 0x0012,
    JobDone = 0x0013,
    JobFail = 0x0014,
    Preempt = 0x0015,
    RobotFault = 0x0020,
    Failover = 0x0021,
    StaleEpoch = 0x0022,
    Pos = 0x0023,
    RobotAriza = 0x0024,
    Servis = 0x0025,        // F6: servis robotunun islemi
    BudgetOverrun = 0x0030,
    LockTimeout = 0x0031,
    QueueFull = 0x0032,
    SecTagFail = 0x0040,
    SecReplay = 0x0041,
    NetPoliced = 0x0042,
}

/// <summary>
/// 32 baytlik olay kaydi (log_rec_t, little-endian): ts_us u32, seq u16,
/// src u8, level u8, event u16, args[20], crc16 (ilk 30 bayt, CRC-16/CCITT-FALSE).
/// </summary>
public sealed record LogKaydi(
    uint TsUs,
    ushort Seq,
    byte Kaynak,
    LogSeviyesi Seviye,
    OlayKodu Olay,
    byte[] Args,
    bool CrcGecerli)
{
    /// <summary>Kaydi cozer; boy 32'den kisaysa null.</summary>
    public static LogKaydi? Coz(ReadOnlySpan<byte> b)
    {
        if (b.Length < Icd.LogKayitBoyu)
        {
            return null;
        }
        ushort crc = BinaryPrimitives.ReadUInt16LittleEndian(b[30..]);
        return new LogKaydi(
            TsUs: BinaryPrimitives.ReadUInt32LittleEndian(b),
            Seq: BinaryPrimitives.ReadUInt16LittleEndian(b[4..]),
            Kaynak: b[6],
            Seviye: (LogSeviyesi)b[7],
            Olay: (OlayKodu)BinaryPrimitives.ReadUInt16LittleEndian(b[8..]),
            Args: b.Slice(10, Icd.LogArgBoyu).ToArray(),
            CrcGecerli: CerceveCozucu.Crc16(b[..30]) == crc);
    }

    /// <summary>Kaydi 32 bayta yazar (testler ve sahte kart icin).</summary>
    public static byte[] Kodla(uint tsUs, ushort seq, byte kaynak, LogSeviyesi seviye, OlayKodu olay,
                               ReadOnlySpan<byte> args)
    {
        byte[] b = new byte[Icd.LogKayitBoyu];
        BinaryPrimitives.WriteUInt32LittleEndian(b, tsUs);
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(4), seq);
        b[6] = kaynak;
        b[7] = (byte)seviye;
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(8), (ushort)olay);
        args[..Math.Min(args.Length, Icd.LogArgBoyu)].CopyTo(b.AsSpan(10));
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(30), CerceveCozucu.Crc16(b.AsSpan(0, 30)));
        return b;
    }
}

/// <summary>LOG_RECORD (0x90) yuku: [bayrak][N][N x 32].</summary>
public sealed record LogYuku(byte Bayrak, IReadOnlyList<LogKaydi> Kayitlar)
{
    public bool Replay => (Bayrak & Icd.LogBayrakReplay) != 0;
    public bool Son => (Bayrak & Icd.LogBayrakSon) != 0;

    /// <summary>Yuku cozer; boy N ile uyusmazsa ya da N 1..40 degilse null.</summary>
    public static LogYuku? Coz(ReadOnlySpan<byte> yuk)
    {
        if (yuk.Length < Icd.LogYukBaslik)
        {
            return null;
        }
        int n = yuk[1];
        if ((n is 0 or > Icd.LogCerceveKayit) || (yuk.Length != Icd.LogYukBaslik + (n * Icd.LogKayitBoyu)))
        {
            return null;
        }
        List<LogKaydi> k = new(n);
        for (int i = 0; i < n; i++)
        {
            k.Add(LogKaydi.Coz(yuk.Slice(Icd.LogYukBaslik + (i * Icd.LogKayitBoyu), Icd.LogKayitBoyu))!);
        }
        return new LogYuku(yuk[0], k);
    }

    public static byte[] Kodla(byte bayrak, IReadOnlyList<byte[]> kayitlar)
    {
        byte[] y = new byte[Icd.LogYukBaslik + (kayitlar.Count * Icd.LogKayitBoyu)];
        y[0] = bayrak;
        y[1] = (byte)kayitlar.Count;
        for (int i = 0; i < kayitlar.Count; i++)
        {
            kayitlar[i].CopyTo(y, Icd.LogYukBaslik + (i * Icd.LogKayitBoyu));
        }
        return y;
    }
}

/// <summary>Olay kayitlarini metne cevirir (bicimleme PC'de; MCU yalnizca sayi yollar).</summary>
public static class LogBicim
{
    private static readonly CultureInfo K = CultureInfo.InvariantCulture;
    private static readonly string[] Seviyeler = ["ERROR", "WARN", "INFO", "DEBUG"];

    public static string Seviye(LogSeviyesi s) =>
        ((int)s >= 0) && ((int)s < Seviyeler.Length) ? Seviyeler[(int)s] : $"? ({(int)s})";

    public static string Kaynak(byte src) => src switch
    {
        >= Icd.DugumRobotIlk and <= Icd.DugumRobotSon => $"Robot{src:X2}",
        _ when Enum.IsDefined((LogKaynagi)src) => ((LogKaynagi)src).ToString(),
        _ => $"0x{src:X2}",
    };

    public static string Olay(OlayKodu o) =>
        Enum.IsDefined(o) ? Buyuk(o.ToString()) : $"0x{(ushort)o:X4}";

    /// <summary>"OrderNew" -> "ORDER_NEW" (dokumandaki ad).</summary>
    private static string Buyuk(string ad)
    {
        System.Text.StringBuilder sb = new();
        for (int i = 0; i < ad.Length; i++)
        {
            if ((i > 0) && char.IsUpper(ad[i]))
            {
                sb.Append('_');
            }
            sb.Append(char.ToUpperInvariant(ad[i]));
        }
        return sb.ToString();
    }

    private static string Robot(byte b) => b >= Icd.DugumRobotIlk ? $"0x{b:X2}" : $"#{b}";

    private static string Depo(byte d) => Adlar.Depo(d);

    private static string Mod(byte m) => Adlar.Mod((DepoModu)m);

    /// <summary>Args'i olay katalogundaki bicime gore aciklar.</summary>
    public static string Aciklama(LogKaydi k)
    {
        byte[] a = k.Args;
        ushort U16(int i) => BinaryPrimitives.ReadUInt16LittleEndian(a.AsSpan(i));
        uint U32(int i) => BinaryPrimitives.ReadUInt32LittleEndian(a.AsSpan(i));
        int I32(int i) => BinaryPrimitives.ReadInt32LittleEndian(a.AsSpan(i));
        return k.Olay switch
        {
            OlayKodu.Boot => string.Format(K, "açılış: reset {0}, önceki fault {1}, ardışık {2}{3}, BUILD_HASH {4:X8}",
                Adlar.Reset((ResetNedeni)a[0]), TaniAdlari.Fault((FaultTipi)a[1]), a[2], a[3] != 0 ? ", SAFE MOD" : "", U32(4)),
            OlayKodu.LinkUp => "Ethernet bağlantısı geldi, adres atandı",
            OlayKodu.LinkDown => "Ethernet bağlantısı koptu",
            OlayKodu.ModeChange => $"depo {Depo(a[0])}: {Mod(a[1])} → {Mod(a[2])}",
            OlayKodu.Estop => $"E-STOP, kaynak {TaniAdlari.Estop((EstopKaynagi)a[0])}",
            OlayKodu.EstopRelease => "E-STOP kaldırıldı",
            OlayKodu.SafeMode => $"SAFE mod: art arda {a[0]} fault",
            OlayKodu.CapsOverride => string.Format(K, "robot {0}: maske {1}", Robot(a[0]), Adlar.Yetenekler((Yetenek)U16(2))),
            OlayKodu.CapsNack => string.Format(K, "robot {0}: geçersiz maske {1} (0x{2:X4}) reddedildi",
                Robot(a[0]), Adlar.Yetenekler((Yetenek)U16(2)), U16(2)),
            OlayKodu.FaultRecord => string.Format(K, "{0}: PC 0x{1:X8}, LR 0x{2:X8}, CFSR {3}{4}",
                TaniAdlari.Fault((FaultTipi)a[0]), U32(4), U32(8), TaniCozucu.Cfsr(U32(12)),
                U32(16) != 0 ? $", satır {U32(16)}" : ""),
            OlayKodu.BudgetOverrun => string.Format(K, "{0}: {1} C {2} µs, R {3} µs",
                a[1] < ZamanlamaSiniflari.Tablo.Length ? ZamanlamaSiniflari.Tablo[a[1]].Ad : $"sınıf {a[1]}",
                (a[2] & 2) != 0 ? ((a[2] & 1) != 0 ? "deadline kaçırma ve bütçe aşımı," : "deadline kaçırma,") : "bütçe aşımı,",
                U32(4), U32(8)),
            OlayKodu.WdgStuck => $"check-in yapmayan: {TaniAdlari.WdgMaskesi(U32(0))}",
            OlayKodu.FaultInject => $"enjeksiyon: {TaniAdlari.Enjeksiyon((EnjeksiyonTuru)a[0])}",
            OlayKodu.BlackboxDump => $"kara kutu dökümü: {U16(0)} kayıt",
            OlayKodu.OrderNew => string.Format(K, "sipariş {0}: {1}, {2} km", U16(0), Skular.Ad(a[2]), U16(4)),
            OlayKodu.OrderDone => string.Format(K, "sipariş {0}: {1}, neden {2}, {3} s", U16(0),
                Adlar.Siparis((SiparisDurumu)a[2]), Adlar.Neden((SiparisNedeni)a[3]), U16(4)),
            OlayKodu.JobAssign => string.Format(K, "iş {0} (dönem {1}) → robot {2}: {3}, öncelik {4}", U16(0), U16(2),
                Robot(a[4]), Adlar.IsTurAdi((IsTuru)a[5]), a[6]),
            OlayKodu.JobDone or OlayKodu.JobFail => string.Format(K, "iş {0} (dönem {1}), robot {2}, sonuç {3}",
                U16(0), U16(2), Robot(a[4]), Adlar.IsSonucAdi((IsSonucu)a[5])),
            OlayKodu.RobotFault => a[1] == (byte)ArizaTespiti.Yok
                ? string.Format(K, "robot {0} geri döndü (onarıldı)", Robot(a[0]))
                : string.Format(K, "robot {0} arızalı: {1}, {2}, heartbeat yaşı {3} ms, iş {4}", Robot(a[0]),
                    TaniAdlari.Tespit((ArizaTespiti)a[1]), TaniAdlari.Ariza((ArizaKodu)a[2]), U16(4), U16(6)),
            OlayKodu.Failover => string.Format(K, "iş {0} (dönem {1}) devredildi: robot {2} → {3}, {4} ms, {5}, {6}. devir",
                U16(0), U16(2), Robot(a[4]), Robot(a[5]), U16(6), Adlar.IsTurAdi((IsTuru)a[8]), a[9]),
            OlayKodu.RobotAriza => a[0] == (byte)ArizaKodu.Yok
                ? string.Format(K, "onarıldı ({0}): {1}, iş {2} (dönem {3})", TaniAdlari.OnaranAdi((Onaran)a[8]),
                    Adlar.Durum((RobotDurumu)a[1]), U16(2), U16(4))
                : string.Format(K, "arıza {0}: iş {1} (dönem {2}), ürün {3}", TaniAdlari.Ariza((ArizaKodu)a[0]),
                    U16(2), U16(4), U16(6)),
            OlayKodu.Servis => string.Format(K, "robot {0} ({1}): {2}, talepten {3:0.0} s, servis robotu {4}",
                Robot(a[1]), TaniAdlari.Ariza((ArizaKodu)a[2]), TaniAdlari.Servis((ServisIslemi)a[0]), U16(4) / 10.0,
                Adlar.Hucre(U16(6))),
            OlayKodu.Preempt => string.Format(K, "iş {0} askıya alındı, lehine iş {1}, robot {2}", U16(0), U16(2), Robot(a[4])),
            OlayKodu.StaleEpoch => string.Format(K, "eski dönem: iş {0} dönem {1}, robot {2}", U16(0), U16(2), Robot(a[4])),
            OlayKodu.Pos => string.Format(K, "({0}, {1}, {2}) mm, {3}, %{4}, iş {5}", I32(0), I32(4), I32(8),
                Adlar.Durum((RobotDurumu)a[12]), a[13], U16(14)),
            OlayKodu.LockTimeout => $"kilit {a[0]} zaman aşımı",
            OlayKodu.QueueFull => $"kuyruk {a[0]} dolu",
            _ => Ham(a),
        };
    }

    private static string Ham(byte[] a)
    {
        int son = Array.FindLastIndex(a, x => x != 0);
        return son < 0 ? string.Empty : "args " + Convert.ToHexString(a, 0, son + 1);
    }
}
