namespace Hangar.Core;

// ICD durum kodlari (hangar_types.h "Durum kodlari (ICD)" bolumu).

public enum RobotTipi : byte
{
    Gezgin = 0,
    Tasiyici = 1,
    Agir = 2,
    Hazmat = 3,
    Sayim = 4,
    Kontrol = 5,
    Yukleyici = 6,
}

[Flags]
public enum Yetenek : ushort
{
    Yok = 0,
    Move = 0x0001,
    Scan = 0x0002,
    Detect = 0x0004,
    Carry = 0x0008,
    Heavy = 0x0010,
    Hazmat = 0x0020,
    Count = 0x0040,
    Inspect = 0x0080,
    Load = 0x0100,
}

public enum RobotDurumu : byte
{
    Idle = 0,
    Moving = 1,
    Working = 2,
    Charging = 3,
    Fault = 4,
    Stopped = 5,
}

/// <summary>Cerceve tipleri (hangar_types.h HNG_TIP_*).</summary>
public enum MesajTipi : byte
{
    Heartbeat = 0x01,
    Telemetry = 0x02,
    OrderNew = 0x10,
    OrderStatus = 0x11,
    TaskAssign = 0x20,
    TaskAck = 0x21,
    TaskDone = 0x22,
    Progress = 0x23,
    MovePkg = 0x30,
    ModeSet = 0x40,
    CapsOverride = 0x41,
    HazardReport = 0x50,
    FaultReport = 0x51,
    Inventory = 0x60,
    Estop = 0x7F,
    Ack = 0x80,
    LogRecord = 0x90,
    Stats = 0xF0,
}

public enum SistemDurumu : ushort
{
    Init = 0,
    Run = 1,
    Estop = 2,
    Safe = 3,
}

public enum DepoModu : ushort
{
    Normal = 0,
    Yangin = 1,
    Sizinti = 2,
    Bakim = 3,
}

public enum ResetNedeni : ushort
{
    Por = 0,
    Pin = 1,
    Iwdg = 2,
    Sw = 3,
    Fault = 4,
}

public enum LogSeviyesi : ushort
{
    Error = 0,
    Warn = 1,
    Info = 2,
    Debug = 3,
}

/// <summary>Kodlarin ekranda gosterilen adlari.</summary>
public static class Adlar
{
    private static readonly string[] Tipler =
        ["GEZGİN", "TAŞIYICI", "AĞIR", "HAZMAT", "SAYIM", "KONTROL", "YÜKLEYİCİ"];

    private static readonly string[] Durumlar =
        ["BOŞTA", "HAREKETTE", "ÇALIŞIYOR", "ŞARJDA", "ARIZA", "DURDU"];

    private static readonly string[] Sistem = ["INIT", "RUN", "ESTOP", "SAFE"];
    private static readonly string[] Modlar = ["NORMAL", "YANGIN", "SIZINTI", "BAKIM"];
    private static readonly string[] Resetler = ["POR", "PIN", "IWDG", "SW", "FAULT"];
    private static readonly string[] Depolar = ["A", "B", "C"];

    private static string Bul(string[] tablo, int kod) =>
        (kod >= 0) && (kod < tablo.Length) ? tablo[kod] : $"? ({kod})";

    public static string Tip(RobotTipi t) => Bul(Tipler, (int)t);
    public static string Durum(RobotDurumu d) => Bul(Durumlar, (int)d);
    public static string Sistemin(SistemDurumu s) => Bul(Sistem, (int)s);
    public static string Mod(DepoModu m) => Bul(Modlar, (int)m);
    public static string Reset(ResetNedeni r) => Bul(Resetler, (int)r);
    public static string Depo(byte d) => Bul(Depolar, d);

    /// <summary>Yetenek bitlerini "MOVE|SCAN|DETECT" bicimine cevirir.</summary>
    public static string Yetenekler(Yetenek y)
    {
        if (y == Yetenek.Yok)
        {
            return "-";
        }

        List<string> parcalar = [];
        for (int bit = 0; bit < 16; bit++)
        {
            Yetenek tek = (Yetenek)(1 << bit);
            if ((y & tek) != 0)
            {
                parcalar.Add(Enum.IsDefined(tek) ? tek.ToString().ToUpperInvariant() : $"0x{(int)tek:X4}");
            }
        }
        return string.Join("|", parcalar);
    }

    /// <summary>Modbus exception kodunun aciklamasi (durum cubugu icin).</summary>
    public static string Istisna(byte kod) => kod switch
    {
        Icd.HataFonksiyon => "geçersiz fonksiyon kodu (01)",
        Icd.HataAdres => "geçersiz register adresi (02)",
        Icd.HataDeger => "geçersiz değer (03)",
        Icd.HataCihaz => "cihaz hatası (04)",
        Icd.HataMesgul => "kart meşgul: saniyede 100 istek sınırı aşıldı (06)",
        Icd.HataHedefYok => "hedef yok: Unit ID 1 olmalı (0B)",
        _ => $"bilinmeyen exception (0x{kod:X2})",
    };
}
