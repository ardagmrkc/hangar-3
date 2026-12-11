using System.Buffers.Binary;

namespace Hangar.Core;

/// <summary>Cozulmus HANGAR cercevesi (firmware/App/proto/frame.h).</summary>
public sealed record Cerceve(
    MesajTipi Tip,
    byte Kaynak,
    byte Hedef,
    byte Bayraklar,
    ushort Sira,
    byte[] Yuk);

public enum CerceveHatasi
{
    Yok,
    Kisa,
    Sync,
    Surum,
    Boy,
    Crc,
}

/// <summary>
/// HANGAR cercevesi:
/// SYNC A5 5A | VER 02 | TYPE | SRC | DST | FLAGS | RSV | SEQ (2) | LEN (2)
/// | PAYLOAD | CRC-16/CCITT-FALSE (VER..PAYLOAD) | TAG (16, AUTH ise).
/// Butun cok baytli alanlar big-endian.
/// </summary>
public static class CerceveCozucu
{
    private static readonly ushort[] Tablo = TabloKur();

    private static ushort[] TabloKur()
    {
        ushort[] t = new ushort[256];
        for (int i = 0; i < 256; i++)
        {
            int c = i << 8;
            for (int b = 0; b < 8; b++)
            {
                c = ((c & 0x8000) != 0) ? ((c << 1) ^ 0x1021) : (c << 1);
            }
            t[i] = (ushort)c;
        }
        return t;
    }

    /// <summary>CRC-16/CCITT-FALSE (poly 0x1021, baslangic 0xFFFF); "123456789" -> 0x29B1.</summary>
    public static ushort Crc16(ReadOnlySpan<byte> veri)
    {
        ushort crc = 0xFFFF;
        foreach (byte b in veri)
        {
            crc = (ushort)((crc << 8) ^ Tablo[(crc >> 8) ^ b]);
        }
        return crc;
    }

    public static CerceveHatasi Coz(ReadOnlySpan<byte> b, out Cerceve? cerceve)
    {
        cerceve = null;
        if (b.Length < Icd.BaslikBoyu + Icd.CrcBoyu)
        {
            return CerceveHatasi.Kisa;
        }
        if ((b[0] != Icd.Sync0) || (b[1] != Icd.Sync1))
        {
            return CerceveHatasi.Sync;
        }
        if (b[2] != Icd.CerceveSurumu)
        {
            return CerceveHatasi.Surum;
        }

        byte bayrak = b[6];
        int ln = BinaryPrimitives.ReadUInt16BigEndian(b[10..]);
        int beklenen = Icd.BaslikBoyu + ln + Icd.CrcBoyu + (((bayrak & Icd.BayrakAuth) != 0) ? Icd.EtiketBoyu : 0);
        if (b.Length != beklenen)
        {
            return CerceveHatasi.Boy;
        }
        ushort crc = BinaryPrimitives.ReadUInt16BigEndian(b[(Icd.BaslikBoyu + ln)..]);
        if (Crc16(b[2..(Icd.BaslikBoyu + ln)]) != crc)
        {
            return CerceveHatasi.Crc;
        }

        cerceve = new Cerceve(
            Tip: (MesajTipi)b[3],
            Kaynak: b[4],
            Hedef: b[5],
            Bayraklar: bayrak,
            Sira: BinaryPrimitives.ReadUInt16BigEndian(b[8..]),
            Yuk: b.Slice(Icd.BaslikBoyu, ln).ToArray());
        return CerceveHatasi.Yok;
    }

    /// <summary>Etiketsiz cerceve kodlar (testler ve PC'den enjeksiyon icin).</summary>
    public static byte[] Kodla(MesajTipi tip, byte kaynak, byte hedef, ushort sira, ReadOnlySpan<byte> yuk, byte bayraklar = 0)
    {
        byte[] c = new byte[Icd.BaslikBoyu + yuk.Length + Icd.CrcBoyu];
        c[0] = Icd.Sync0;
        c[1] = Icd.Sync1;
        c[2] = Icd.CerceveSurumu;
        c[3] = (byte)tip;
        c[4] = kaynak;
        c[5] = hedef;
        c[6] = (byte)(bayraklar & ~Icd.BayrakAuth);
        BinaryPrimitives.WriteUInt16BigEndian(c.AsSpan(8), sira);
        BinaryPrimitives.WriteUInt16BigEndian(c.AsSpan(10), (ushort)yuk.Length);
        yuk.CopyTo(c.AsSpan(Icd.BaslikBoyu));
        BinaryPrimitives.WriteUInt16BigEndian(c.AsSpan(Icd.BaslikBoyu + yuk.Length),
                                              Crc16(c.AsSpan(2, Icd.BaslikBoyu - 2 + yuk.Length)));
        return c;
    }
}

/// <summary>TELEMETRY yukundeki 26 baytlik robot kaydi (docs/icd.md).</summary>
public sealed record TelemetriKaydi(
    byte Id,
    RobotDurumu Durum,
    int XMm,
    int YMm,
    int ZMm,
    short VxMmS,
    short VyMmS,
    short VzMmS,
    byte BataryaYuzde,
    byte ArizaKodu,
    ushort IsKimligi,
    ushort IsDonemi);

public static class TelemetriCozucu
{
    /// <summary>TELEMETRY yukunu kayitlara ayirir; 26'nin kati degilse artan baytlar atilir.</summary>
    public static TelemetriKaydi[] Coz(ReadOnlySpan<byte> yuk)
    {
        int adet = yuk.Length / Icd.TelemetriKaydiBoyu;
        TelemetriKaydi[] sonuc = new TelemetriKaydi[adet];
        for (int k = 0; k < adet; k++)
        {
            ReadOnlySpan<byte> r = yuk.Slice(k * Icd.TelemetriKaydiBoyu, Icd.TelemetriKaydiBoyu);
            sonuc[k] = new TelemetriKaydi(
                Id: r[0],
                Durum: (RobotDurumu)r[1],
                XMm: BinaryPrimitives.ReadInt32BigEndian(r[2..]),
                YMm: BinaryPrimitives.ReadInt32BigEndian(r[6..]),
                ZMm: BinaryPrimitives.ReadInt32BigEndian(r[10..]),
                VxMmS: BinaryPrimitives.ReadInt16BigEndian(r[14..]),
                VyMmS: BinaryPrimitives.ReadInt16BigEndian(r[16..]),
                VzMmS: BinaryPrimitives.ReadInt16BigEndian(r[18..]),
                BataryaYuzde: r[20],
                ArizaKodu: r[21],
                IsKimligi: BinaryPrimitives.ReadUInt16BigEndian(r[22..]),
                IsDonemi: BinaryPrimitives.ReadUInt16BigEndian(r[24..]));
        }
        return sonuc;
    }
}
