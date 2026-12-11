namespace Hangar.Core;

/// <summary>
/// Modbus exception cevabi (FC | 0x80). Baglanti saglamdir, yalnizca bu istek
/// reddedilmistir (ornek: 02 gecersiz adres, 06 istek siniri asildi).
/// </summary>
public sealed class ModbusIstisnasi : Exception
{
    public ModbusIstisnasi()
    {
    }

    public ModbusIstisnasi(string message) : base(message)
    {
    }

    public ModbusIstisnasi(string message, Exception innerException) : base(message, innerException)
    {
    }

    public ModbusIstisnasi(byte fonksiyon, byte kod)
        : base($"FC{fonksiyon:D2}: {Adlar.Istisna(kod)}")
    {
        Fonksiyon = fonksiyon;
        Kod = kod;
    }

    public byte Fonksiyon { get; }

    public byte Kod { get; }
}

/// <summary>
/// Tasima hatasi (baglanti kurulamadi, koptu, zaman asimi, bozuk cevap).
/// Baglanti kullanilamaz; ModbusWorker yeniden baglanir.
/// </summary>
public sealed class BaglantiHatasi : IOException
{
    public BaglantiHatasi()
    {
    }

    public BaglantiHatasi(string message) : base(message)
    {
    }

    public BaglantiHatasi(string message, Exception innerException) : base(message, innerException)
    {
    }
}

/// <summary>
/// Modbus TCP istemcisi soyutlamasi. Gercegi EasyModbusBaglanti; testlerde
/// sahte baglanti kullanilir. Thread-safe degildir: yalnizca ModbusWorker cagirir.
/// Hatalar: ModbusIstisnasi (istek reddedildi) veya BaglantiHatasi (baglanti gitti).
/// </summary>
public interface IModbusBaglanti : IDisposable
{
    bool Bagli { get; }

    void Baglan(string ip, int port, int zamanAsimiMs);

    void Kes();

    ushort[] InputOku(int adres, int adet);

    ushort[] HoldingOku(int adres, int adet);

    bool[] CoilOku(int adres, int adet);

    bool[] DiscreteOku(int adres, int adet);

    void CoilYaz(int adres, bool deger);

    void HoldingYaz(int adres, IReadOnlyList<ushort> degerler);
}
