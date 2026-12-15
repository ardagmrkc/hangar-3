using System.Buffers.Binary;
using System.Security.Cryptography;

namespace Hangar.Core;

/// <summary>
/// Telemetri GMAC icin oturum bilgisi: ModbusWorker SESSION_ID'den ve PSK'den
/// uretir, UdpDinleyici kullanir. SonrakiSayac karttaki "sonraki telemetri
/// sayaci"dir (IN 2091-2092); cercevedeki SEQ yalnizca alt 16 bitini tasir.
/// </summary>
public sealed record TelemetriOturumu(ulong Kimlik, byte[] Anahtar, uint SonrakiSayac);

/// <summary>Bir telemetri cercevesinin GMAC denetimi.</summary>
public enum TelemetriDogrulama
{
    Tamam,
    /// <summary>FLAGS.AUTH yok: etiketsiz telemetri kabul edilmez.</summary>
    Etiketsiz,
    /// <summary>Etiket tutmadi: cerceve degistirilmis, eski oturumdan ya da yanlis PSK.</summary>
    Etiket,
    /// <summary>Oturum anahtari henuz yok (Modbus baglantisi bekleniyor).</summary>
    OturumYok,
}

/// <summary>
/// F7 telemetri GMAC (firmware/App/sec/oturum.h madde 5): telemetri
/// sifrelenmez, yalnizca dogrulanir. Etiket = AES-128-GCM(oturum anahtari,
/// nonce = SESSION_ID[0..6] + 03 + sayac (BE32), duz metin bos, AAD =
/// cercevenin etiketten onceki butun baytlari). Sayac 32 bit ve oturumda hic
/// tekrar etmez; SEQ alt 16 bitidir. Dogrulayici bir sonraki sayaci izler,
/// SEQ'i ona en yakin sayaca tamamlar (+-32767 cerceve kayip / sira disi
/// tolere edilir); tutmazsa kartin bildirdigi sayactan bir kez daha dener
/// (uzun kesintiden sonra yeniden esitlenir). Thread-safe degildir:
/// UdpDinleyici kilit altinda cagirir.
/// </summary>
public sealed class TelemetriDogrulayici : IDisposable
{
    private ulong? kimlik;
    private byte[] sid = [];
    private AesGcm? aes;
    private uint beklenen;
    private uint ipucu;

    public bool OturumVar => aes is not null;

    /// <summary>Oturumu kurar ya da sayac ipucunu tazeler. null: degisiklik yok.</summary>
    public void OturumAyarla(TelemetriOturumu? o)
    {
        if (o is null)
        {
            return;
        }
        if (kimlik != o.Kimlik)
        {
            aes?.Dispose();
            aes = new AesGcm(o.Anahtar, Posta.EtiketBoyu);
            sid = Posta.OturumBaytlari(o.Kimlik);
            kimlik = o.Kimlik;
            beklenen = o.SonrakiSayac;
        }
        ipucu = o.SonrakiSayac;
    }

    /// <summary>Oturumu unutur (kaynak degisti).</summary>
    public void Sifirla()
    {
        aes?.Dispose();
        aes = null;
        kimlik = null;
    }

    /// <summary>SEQ'i referansa en yakin, alt 16 biti SEQ olan 32 bit sayaca tamamlar.</summary>
    public static uint Sayac(uint referans, ushort sira)
    {
        int fark = unchecked((short)(ushort)(sira - (ushort)referans));
        return unchecked((uint)(referans + fark));
    }

    /// <summary>Telemetri cercevesini (etiket dahil, ham UDP yuku) dogrular.</summary>
    public TelemetriDogrulama Dogrula(ReadOnlySpan<byte> cerceve, byte bayraklar, ushort sira)
    {
        if ((bayraklar & Icd.BayrakAuth) == 0)
        {
            return TelemetriDogrulama.Etiketsiz;
        }
        if (aes is null)
        {
            return TelemetriDogrulama.OturumYok;
        }
        uint sayac = Sayac(beklenen, sira);
        bool tutar = EtiketTutar(aes, sid, cerceve, sayac);
        if (!tutar)
        {
            uint ikinci = Sayac(ipucu, sira);
            if ((ikinci != sayac) && EtiketTutar(aes, sid, cerceve, ikinci))
            {
                tutar = true;
                sayac = ikinci;
                beklenen = ikinci;
            }
        }
        if (!tutar)
        {
            return TelemetriDogrulama.Etiket;
        }
        if (unchecked((int)(sayac + 1 - beklenen)) > 0)
        {
            beklenen = sayac + 1;
        }
        return TelemetriDogrulama.Tamam;
    }

    private static bool EtiketTutar(AesGcm aes, byte[] sid, ReadOnlySpan<byte> cerceve, uint sayac)
    {
        if (cerceve.Length <= Posta.EtiketBoyu)
        {
            return false;
        }
        int n = cerceve.Length - Posta.EtiketBoyu;
        try
        {
            aes.Decrypt(Posta.Nonce(sid, Posta.YonTelemetri, sayac), [], cerceve[n..], [], cerceve[..n]);
            return true;
        }
        catch (AuthenticationTagMismatchException)
        {
            return false;
        }
    }

    /// <summary>
    /// Etiketsiz cerceveye (CerceveCozucu.Kodla) AUTH bayragini ve GMAC
    /// etiketini ekler; kartin yaptigini yapar (testler ve sahte kart icin).
    /// </summary>
    public static byte[] Etiketle(byte[] anahtar, ulong kimlik, uint sayac, ReadOnlySpan<byte> etiketsiz)
    {
        byte[] c = new byte[etiketsiz.Length + Posta.EtiketBoyu];
        etiketsiz.CopyTo(c);
        c[6] |= Icd.BayrakAuth;
        int n = etiketsiz.Length;
        BinaryPrimitives.WriteUInt16BigEndian(c.AsSpan(n - Icd.CrcBoyu),
                                              CerceveCozucu.Crc16(c.AsSpan(2, n - Icd.CrcBoyu - 2)));
        using AesGcm aes = new(anahtar, Posta.EtiketBoyu);
        aes.Encrypt(Posta.Nonce(Posta.OturumBaytlari(kimlik), Posta.YonTelemetri, sayac), [], [],
                    c.AsSpan(n), c.AsSpan(0, n));
        return c;
    }

    public void Dispose() => aes?.Dispose();
}
