using System.Net.Sockets;
using EasyModbus;
using EasyModbus.Exceptions;

namespace Hangar.Core;

/// <summary>
/// EasyModbusTCP 5.6.0 ustune ince katman. Kutuphanenin uc eksigini kapatir
/// (PC simulatorunde denendi, bkz. README F2):
/// 1. Exception 06 (mesgul) ve 0B (hedef yok) cevaplarini tanimaz, sessizce 0
///    dondurur. Burada ham cevap ReceiveDataChanged olayiyla yakalanir ve
///    exception biti (0x80) her cevapta denetlenir.
/// 2. Cevabin transaction id'sini ve uzunlugunu denetlemez; zaman asimindan
///    sonra gec gelen bir cevap bir sonraki istegin cevabi sanilabilir. Burada
///    uyusmazlikta baglanti kapatilir (yeniden baglanmak akisi sifirlar).
/// 3. Register'lari isaretli (int16) dondurur: 0xCAFE -> -13570. Burada
///    ushort'a cevrilir.
/// </summary>
public sealed class EasyModbusBaglanti : IModbusBaglanti
{
    private const byte FcCoil = 0x01;
    private const byte FcDiscrete = 0x02;
    private const byte FcHolding = 0x03;
    private const byte FcInput = 0x04;
    private const byte FcCoilYaz = 0x05;
    private const byte FcRegisterlerYaz = 0x10;

    private readonly byte unitId;
    private ModbusClient? istemci;
    private bool bagli;
    private byte[]? sonGiden;
    private byte[]? sonGelen;

    public EasyModbusBaglanti(byte unitId = Icd.UnitId)
    {
        this.unitId = unitId;
    }

    public bool Bagli => bagli;

    public void Baglan(string ip, int port, int zamanAsimiMs)
    {
        Kes();
        ModbusClient c = new(ip, port)
        {
            UnitIdentifier = unitId,
            ConnectionTimeout = zamanAsimiMs,
        };
        c.SendDataChanged += _ => sonGiden = c.sendData;
        c.ReceiveDataChanged += _ => sonGelen = c.receiveData;

        try
        {
            c.Connect();
        }
        catch (Exception e) when (TasimaHatasi(e))
        {
            Kapat(c);
            throw new BaglantiHatasi($"{ip}:{port} bağlantı kurulamadı: {e.Message}", e);
        }

        istemci = c;
        bagli = true;
    }

    public void Kes()
    {
        bagli = false;
        if (istemci is not null)
        {
            Kapat(istemci);
            istemci = null;
        }
    }

    public void Dispose() => Kes();

    public ushort[] InputOku(int adres, int adet) =>
        Isaretsiz(Cagir(FcInput, c => c.ReadInputRegisters(adres, adet)), adet);

    public ushort[] HoldingOku(int adres, int adet) =>
        Isaretsiz(Cagir(FcHolding, c => c.ReadHoldingRegisters(adres, adet)), adet);

    public bool[] CoilOku(int adres, int adet) =>
        Uzunluk(Cagir(FcCoil, c => c.ReadCoils(adres, adet)), adet);

    public bool[] DiscreteOku(int adres, int adet) =>
        Uzunluk(Cagir(FcDiscrete, c => c.ReadDiscreteInputs(adres, adet)), adet);

    public void CoilYaz(int adres, bool deger) =>
        Cagir(FcCoilYaz, c =>
        {
            c.WriteSingleCoil(adres, deger);
            return true;
        });

    public void HoldingYaz(int adres, IReadOnlyList<ushort> degerler)
    {
        ArgumentNullException.ThrowIfNull(degerler);
        int[] ham = new int[degerler.Count];
        for (int i = 0; i < ham.Length; i++)
        {
            ham[i] = degerler[i];
        }
        Cagir(FcRegisterlerYaz, c =>
        {
            c.WriteMultipleRegisters(adres, ham);
            return true;
        });
    }

    private T Cagir<T>(byte fc, Func<ModbusClient, T> islem)
    {
        ModbusClient c = (bagli && (istemci is not null)) ? istemci : throw new BaglantiHatasi("Karta bağlı değil");
        sonGiden = null;
        sonGelen = null;

        T sonuc;
        try
        {
            sonuc = islem(c);
        }
        catch (Exception e) when (TasimaHatasi(e))
        {
            Kes();
            throw new BaglantiHatasi($"Bağlantı koptu: {e.Message}", e);
        }
        catch (ModbusException e)
        {
            // EasyModbus 01/02/03/04'u kendisi tanir; kod ham cevaptan alinir.
            CevabiDenetle(fc);
            Kes();
            throw new BaglantiHatasi($"Beklenmeyen Modbus hatası: {e.Message}", e);
        }

        CevabiDenetle(fc);
        return sonuc;
    }

    /// <summary>Son ham cevabi denetler; exception ise ModbusIstisnasi atar.</summary>
    private void CevabiDenetle(byte fc)
    {
        byte[]? tx = sonGiden;
        byte[]? rx = sonGelen;

        if ((tx is null) || (rx is null) || (rx.Length < 9) || (tx.Length < 8))
        {
            Kes();
            throw new BaglantiHatasi("Cevap gelmedi veya eksik (kart bağlantıyı kapatmış olabilir)");
        }
        if ((rx[0] != tx[0]) || (rx[1] != tx[1]) || (rx[2] != 0) || (rx[3] != 0))
        {
            Kes();
            throw new BaglantiHatasi("Cevabın transaction id'si isteğinkiyle uyuşmuyor");
        }
        int uzunluk = (rx[4] << 8) | rx[5];
        if ((rx.Length != 6 + uzunluk) || (rx[6] != tx[6]))
        {
            Kes();
            throw new BaglantiHatasi("Cevabın MBAP başlığı tutarsız");
        }
        if (rx[7] == (fc | 0x80))
        {
            throw new ModbusIstisnasi(fc, rx[8]);
        }
        if (rx[7] != fc)
        {
            Kes();
            throw new BaglantiHatasi($"Cevabın fonksiyon kodu yanlış (0x{rx[7]:X2})");
        }
    }

    private static bool TasimaHatasi(Exception e) =>
        e is IOException or SocketException or ObjectDisposedException
            or InvalidOperationException or ConnectionException;

    private static ushort[] Isaretsiz(int[] r, int adet)
    {
        if (r.Length != adet)
        {
            throw new BaglantiHatasi($"{adet} register beklenirken {r.Length} geldi");
        }
        ushort[] sonuc = new ushort[r.Length];
        for (int i = 0; i < r.Length; i++)
        {
            sonuc[i] = unchecked((ushort)r[i]);
        }
        return sonuc;
    }

    private static bool[] Uzunluk(bool[] r, int adet) =>
        r.Length >= adet ? r[..adet] : throw new BaglantiHatasi($"{adet} bit beklenirken {r.Length} geldi");

    private static void Kapat(ModbusClient c)
    {
        try
        {
            c.Disconnect();
        }
        catch (Exception e) when (TasimaHatasi(e))
        {
            // Zaten kapali; yapilacak bir sey yok.
        }
    }
}
