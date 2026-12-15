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
    Servis = 7,         // F6: arizali robotu yerinde onarir, is almaz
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
    Servis = 0x0200,    // F6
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
    Servis = 0x52,      // F6: servis robotu -> arizali robot (dinleyicilere de)
    Inventory = 0x60,
    Estop = 0x7F,
    Ack = 0x80,
    LogRecord = 0x90,
    Sistem = 0xA0,      // F7 posta kutusu: KARA_KUTU / ENJEKSIYON / ROBOT_ARIZA
    FiloUret = 0xA1,    // F7 posta kutusu: filo tohumu (debug / simulator)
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

// F4: siparisler, urunler, isler (firmware/App/dispatch/*.h).

/// <summary>Siparis durumu (is_tablosu.h SIP_*).</summary>
public enum SiparisDurumu : byte
{
    Bos = 0,
    Alindi = 1,
    StokBekliyor = 2,
    Hazirlaniyor = 3,
    TeslimEdildi = 4,
    Basarisiz = 5,
}

/// <summary>Siparisin karar agacindaki adimi (SIP_ADIM_*).</summary>
public enum SiparisAdimi : byte
{
    Sec = 0,
    Pick = 1,
    Inspect = 2,
    Transfer = 3,
    Load = 4,
    Bitti = 5,
}

/// <summary>Basarisizlik nedeni (SIP_NEDEN_*).</summary>
public enum SiparisNedeni : byte
{
    Yok = 0,
    StokYok = 1,
    ZamanAsimi = 2,
    Deneme = 3,
    Devir = 4,      // F6: isin robotu 3 kez arizalandi
}

/// <summary>Urun durumu (envanter.h URUN_*).</summary>
public enum UrunDurumu : byte
{
    Yok = 0,
    Rafta = 1,
    Tasiniyor = 2,
    Kontrolde = 3,
    Rampada = 4,
    Giriste = 5,
    Yerde = 6,      // F5 YANGIN: tasiyici bulundugu hucreye birakti
    Arizada = 7,    // F6: arizali robotun ustunde (tutan o robot)
}

/// <summary>Arayuze giden urun bayraklari (ENV_B_*; gercek bozukluk gizlidir).</summary>
[Flags]
public enum UrunBayragi : byte
{
    Yok = 0,
    BozukBilinen = 0x02,
    Paketli = 0x04,
}

/// <summary>Is turu (is_tablosu.h IS_TUR_*).</summary>
public enum IsTuru : byte
{
    Pick = 1,
    Inspect = 2,
    Transfer = 3,
    Load = 4,
    Count = 5,
    Rescue = 6,
    Charge = 7,
    Evac = 8,
    Iade = 9,
    Yerlestir = 10,
}

/// <summary>Is durumu (IS_*).</summary>
public enum IsDurumu : byte
{
    Bos = 0,
    Pending = 1,
    Assigned = 2,
    InProgress = 3,
    Suspended = 4,
    Done = 5,
    Failed = 6,
}

/// <summary>Robotun bildirdigi is sonucu (IS_SONUC_*; JOB_DONE / JOB_FAIL logu).</summary>
public enum IsSonucu : byte
{
    Tamam = 0,
    Hasarli = 1,
    YolYok = 2,
    UrunYok = 3,
    KaynakYok = 4,
    Mesgul = 5,
    Yetenek = 6,
    Askiya = 7,
    Mod = 8,
    Devir = 9,      // F6: isin robotu 3 kez arizalandi (Dispatcher)
}

/// <summary>Is onceligi (IS_ONC_*): 0 en acil.</summary>
public enum IsOnceligi : byte
{
    Tahliye = 0,
    Hazmat = 1,
    Normal = 2,
    Sayim = 3,
}

/// <summary>Teslim eden kargo (envanter.h KARGO_*).</summary>
public enum Kargo : byte
{
    Yok = 0,
    Arda = 1,
    Baska = 2,
}

/// <summary>COMMAND (HR 12) degerleri (dispatcher.h DSP_KOMUT_*).</summary>
public enum SiparisKomutu : ushort
{
    Siparis = 1,
    UrunGetir = 2,
}

/// <summary>Dispatcher'in son komut sonucu (DSP_SONUC_*).</summary>
public enum KomutSonucu : ushort
{
    Yok = 0,
    Tamam = 1,
    Dolu = 2,
    Gecersiz = 3,
}

/// <summary>Urun cesitleri (envanter.c skular): agirlik ve tehlike.</summary>
public static class Skular
{
    public const int Sayi = 6;
    public const int AgirKg = 25;   // bundan agir: HEAVY ister (AGIR robot)

    public static readonly (string Ad, int AgirlikKg, bool Tehlikeli)[] Tablo =
    [
        ("Elektronik", 5, false),
        ("Gıda", 12, false),
        ("Kimyasal", 15, true),
        ("Makine parçası", 40, false),
        ("Tekstil", 3, false),
        ("Yedek parça", 20, false),
    ];

    public static string Ad(int sku) =>
        (sku >= 0) && (sku < Tablo.Length) ? $"{sku} {Tablo[sku].Ad}" : $"? ({sku})";

    /// <summary>"40 kg, ağır" gibi kisa aciklama.</summary>
    public static string Aciklama(int sku)
    {
        if ((sku < 0) || (sku >= Tablo.Length))
        {
            return "-";
        }
        (string _, int kg, bool tehlikeli) = Tablo[sku];
        string ek = tehlikeli ? ", tehlikeli (HAZMAT)" : kg > AgirKg ? ", ağır (AGIR robot)" : string.Empty;
        return $"{kg} kg{ek}";
    }
}

/// <summary>Kodlarin ekranda gosterilen adlari.</summary>
public static class Adlar
{
    private static readonly string[] Tipler =
        ["GEZGİN", "TAŞIYICI", "AĞIR", "HAZMAT", "SAYIM", "KONTROL", "YÜKLEYİCİ", "SERVİS"];

    private static readonly string[] Durumlar =
        ["BOŞTA", "HAREKETTE", "ÇALIŞIYOR", "ŞARJDA", "ARIZA", "DURDU"];

    private static readonly string[] Sistem = ["INIT", "RUN", "ESTOP", "SAFE"];
    private static readonly string[] Modlar = ["NORMAL", "YANGIN", "SIZINTI", "BAKIM"];
    private static readonly string[] Resetler = ["POR", "PIN", "IWDG", "SW", "FAULT"];
    private static readonly string[] Depolar = ["A", "B", "C"];

    private static readonly string[] SiparisDurumlari =
        ["-", "ALINDI", "STOK BEKLİYOR", "HAZIRLANIYOR", "TESLİM EDİLDİ", "BAŞARISIZ"];

    private static readonly string[] SiparisAdimlari = ["ürün seçimi", "PICK", "INSPECT", "TRANSFER", "LOAD", "bitti"];
    private static readonly string[] SiparisNedenleri =
        ["-", "stok yok", "zaman aşımı", "iş tekrar tekrar başarısız", "robot 3 kez arızalandı"];

    private static readonly string[] UrunDurumlari =
        ["-", "rafta", "taşınıyor", "kontrolde", "rampada", "girişte", "yerde", "arızalı robotta"];

    private static readonly string[] IsSonuclari =
        ["TAMAM", "HASARLI", "YOL YOK", "ÜRÜN YOK", "KAYNAK YOK", "MEŞGUL", "YETENEK", "ASKIYA", "MOD", "DEVİR"];

    private static readonly string[] IsTurleri =
        ["?", "PICK", "INSPECT", "TRANSFER", "LOAD", "COUNT", "RESCUE", "CHARGE", "EVAC", "İADE", "YERLEŞTİR"];

    private static readonly string[] IsDurumlari =
        ["-", "BEKLİYOR", "ATANDI", "SÜRÜYOR", "ASKIDA", "BİTTİ", "BAŞARISIZ"];

    private static readonly string[] Oncelikler = ["0 tahliye / kurtarma", "1 hazmat", "2 normal", "3 sayım"];
    private static readonly string[] Kargolar = ["-", "ArdaKargo", "Başka kargo"];
    private static readonly string[] KomutSonuclari = ["-", "kabul edildi", "tablo / kapı dolu", "geçersiz"];

    private static string Bul(string[] tablo, int kod) =>
        (kod >= 0) && (kod < tablo.Length) ? tablo[kod] : $"? ({kod})";

    public static string Tip(RobotTipi t) => Bul(Tipler, (int)t);
    public static string Durum(RobotDurumu d) => Bul(Durumlar, (int)d);
    public static string Sistemin(SistemDurumu s) => Bul(Sistem, (int)s);
    public static string Mod(DepoModu m) => Bul(Modlar, (int)m);
    public static string Reset(ResetNedeni r) => Bul(Resetler, (int)r);
    public static string Depo(byte d) => Bul(Depolar, d);
    public static string Siparis(SiparisDurumu d) => Bul(SiparisDurumlari, (int)d);
    public static string Adim(SiparisAdimi a) => Bul(SiparisAdimlari, (int)a);
    public static string Neden(SiparisNedeni n) => Bul(SiparisNedenleri, (int)n);
    public static string Urun(UrunDurumu d) => Bul(UrunDurumlari, (int)d);
    public static string IsTurAdi(IsTuru t) => Bul(IsTurleri, (int)t);
    public static string IsDurumAdi(IsDurumu d) => Bul(IsDurumlari, (int)d);
    public static string IsSonucAdi(IsSonucu s) => Bul(IsSonuclari, (int)s);
    public static string Oncelik(IsOnceligi o) => Bul(Oncelikler, (int)o);
    public static string KargoAdi(Kargo k) => Bul(Kargolar, (int)k);
    public static string Sonuc(KomutSonucu s) => Bul(KomutSonuclari, (int)s);

    /// <summary>Hucre: "(24, 0)"; yoksa "-".</summary>
    public static string Hucre(ushort dugum) =>
        Harita.Gecerli(dugum) ? $"({Harita.SutunNo(dugum)}, {Harita.SatirNo(dugum)})" : "-";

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
