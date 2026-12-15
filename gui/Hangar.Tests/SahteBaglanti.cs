namespace Hangar.Tests;

/// <summary>
/// Bellekte bir register haritasi tutan sahte Modbus baglantisi. Her istegi
/// "FC04 100 125" biciminde kaydeder; Hata ile istenen istekte hata atar.
/// F7: komut register'lari (HR 2-3, 10-12, 20-22) duz yazilamaz (02); posta
/// kutusu (HR 1000) kart gibi dogrular (etiket, replay), komutu uygular ve
/// muhurlu yaniti IN 2000'e, sayaclari IN 2080'e yazar.
/// </summary>
internal sealed class SahteBaglanti : IModbusBaglanti
{
    /// <summary>Testlerin PSK'si (00..0F); worker'a da bu verilir.</summary>
    public static OnPaylasimliAnahtar Anahtar { get; } =
        new([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15], "test", false);

    public ushort[] Input { get; } = new ushort[Icd.InKriptoOlcum + Icd.InKriptoOlcumBoyu];
    public ushort[] Holding { get; } = [100, 2, 0, 0];
    public bool[] Coil { get; } = new bool[Icd.CoilSayisi];
    public bool[] Di { get; } = new bool[Icd.DiSayisi];
    public List<string> Istekler { get; } = [];
    /// <summary>HR 10-12'ye (siparis komutu) yazilanlar; HR 0-3'ten ayri tutulur.</summary>
    public List<ushort[]> SiparisYazmalari { get; } = [];
    public List<ushort[]> SistemYazmalari { get; } = [];
    /// <summary>Posta kutusundan kabul edilen duz metinler.</summary>
    public List<byte[]> PostaMetinleri { get; } = [];
    public bool FiloUretimiIzinli { get; set; } = true;
    public bool SistemYanitsiz { get; set; }
    public int BaglanmaDenemesi { get; private set; }
    public int KesSayisi { get; private set; }
    public int BasarisizBaglanma { get; set; }
    public Func<string, Exception?>? Hata { get; set; }
    public bool Bagli { get; private set; }

    public SahteBaglanti(ulong oturum = 0x1122334455667788UL, int robotSayisi = 12)
    {
        Input[Icd.InFwVersion] = Icd.FwSurumu;
        Input[Icd.InSystemState] = (ushort)SistemDurumu.Run;
        Input[Icd.InRobotCount] = (ushort)robotSayisi;
        Oturum(oturum);
        for (int k = 0; k < robotSayisi; k++)
        {
            int t = Icd.InRobotTaban + (k * Icd.RobotBlokBoyu);
            Input[t + Icd.RobotIdTip] = (ushort)((0x10 + k) << 8 | (k % 7));
            Input[t + Icd.RobotBataryaAriza] = 50 << 8;
        }
    }

    public void Oturum(ulong o)
    {
        for (int i = 0; i < 4; i++)
        {
            Input[Icd.InSessionId + i] = (ushort)(o >> (48 - (16 * i)));
        }
    }

    public void Baglan(string ip, int port, int zamanAsimiMs)
    {
        BaglanmaDenemesi++;
        if (BasarisizBaglanma > 0)
        {
            BasarisizBaglanma--;
            throw new BaglantiHatasi("baglanti reddedildi");
        }
        Bagli = true;
    }

    public void Kes()
    {
        KesSayisi++;
        Bagli = false;
    }

    public void Dispose() => Kes();

    public ushort[] InputOku(int adres, int adet)
    {
        Gir($"FC04 {adres} {adet}");
        return Input[adres..(adres + adet)];
    }

    public ushort[] HoldingOku(int adres, int adet)
    {
        Gir($"FC03 {adres} {adet}");
        return Holding[adres..(adres + adet)];
    }

    public bool[] CoilOku(int adres, int adet)
    {
        Gir($"FC01 {adres} {adet}");
        return Coil[adres..(adres + adet)];
    }

    public bool[] DiscreteOku(int adres, int adet)
    {
        Gir($"FC02 {adres} {adet}");
        return Di[adres..(adres + adet)];
    }

    public void CoilYaz(int adres, bool deger)
    {
        Gir($"FC05 {adres} {deger}");
        if ((adres == Icd.CoilEstopEngage) && Coil[adres] && !deger)
        {
            throw new ModbusIstisnasi(0x05, Icd.HataDeger);   // E-STOP Modbus'tan kalkmaz
        }
        Coil[adres] = deger;
        if ((adres == Icd.CoilEstopEngage) && deger)
        {
            Input[Icd.InSystemState] = (ushort)SistemDurumu.Estop;
            Di[Icd.DiEstopActive] = true;
        }
    }

    public void HoldingYaz(int adres, IReadOnlyList<ushort> degerler)
    {
        Gir($"FC16 {adres} {degerler.Count}");
        if (adres == Icd.HrSecureReq)
        {
            PostaIsle(degerler);
            return;
        }
        if ((adres + degerler.Count > Icd.HrRngSeed) || (adres >= Holding.Length))
        {
            throw new ModbusIstisnasi(0x10, Icd.HataAdres);   // F7: komutlar yalnizca posta kutusundan
        }
        for (int i = 0; i < degerler.Count; i++)
        {
            Holding[adres + i] = degerler[i];
        }
    }

    private void PostaIsle(IReadOnlyList<ushort> degerler)
    {
        int st = Icd.InSecureStat;
        ushort[] s = Input[Icd.InSessionId..(Icd.InSessionId + 4)];
        byte[] sid = Posta.OturumBaytlari(((ulong)Cozucu.U32(s[0], s[1]) << 32) | Cozucu.U32(s[2], s[3]));
        byte[] k = Posta.Anahtar(Anahtar.Psk, sid);
        byte[]? c = Posta.Coz(degerler);
        uint sayac = 0;
        byte[]? d = (c is null) ? null : Posta.Ac(k, sid, Posta.YonIstek, Icd.UnitId, c, out sayac);
        PostaSonucu red = (c is null) ? PostaSonucu.Bicim
                        : (d is null) ? PostaSonucu.Etiket
                        : (sayac <= Cozucu.U32(Input[st], Input[st + 1])) ? PostaSonucu.Replay
                        : PostaSonucu.Tamam;
        if (red != PostaSonucu.Tamam)
        {
            Input[st + Icd.GsSonSonuc] = (ushort)red;
            throw new ModbusIstisnasi(0x10, Icd.HataDeger);
        }
        Input[st] = (ushort)(sayac >> 16);
        Input[st + 1] = (ushort)sayac;
        PostaMetinleri.Add(d!);
        PostaSonucu sonuc = Uygula(d!);
        Input[st + Icd.GsSonSonuc] = (ushort)sonuc;
        ushort[] y = Posta.Paketle(Posta.Muhurle(k, sid, Posta.YonYanit, sayac, Icd.UnitId, [Posta.Ack, d![0], (byte)sonuc]));
        Array.Clear(Input, Icd.InSecureResp, Icd.InSecureRespBoyu);
        y.CopyTo(Input, Icd.InSecureResp);
    }

    private static ushort U16(byte[] d, int i) => (ushort)((d[i] << 8) | d[i + 1]);

    private PostaSonucu Uygula(byte[] d)
    {
        switch ((MesajTipi)d[0])
        {
            case MesajTipi.OrderNew when d.Length == 5:
                if ((d[2] >= Skular.Sayi) || (d[1] is < 1 or > 2))
                {
                    return PostaSonucu.Deger;
                }
                SiparisYaz([d[2], U16(d, 3), d[1]]);
                return PostaSonucu.Tamam;
            case MesajTipi.Estop when (d.Length == 2) && (d[1] == 0):
                SistemYaz([(ushort)SistemKomutTuru.EstopKaldir, 0, 0]);
                return PostaSonucu.Tamam;
            case MesajTipi.ModeSet when d.Length == 3:
                SistemYaz([(ushort)SistemKomutTuru.Mod, d[1], d[2]]);
                return PostaSonucu.Tamam;
            case MesajTipi.CapsOverride when d.Length == 4:
                SistemYaz([(ushort)SistemKomutTuru.Caps, d[1], U16(d, 2)]);
                return PostaSonucu.Tamam;
            case MesajTipi.Sistem when d.Length == 6:
                SistemYaz([d[1], U16(d, 2), U16(d, 4)]);
                return PostaSonucu.Tamam;
            case MesajTipi.FiloUret when d.Length == 5:
                if (!FiloUretimiIzinli)
                {
                    return PostaSonucu.Izin;
                }
                Holding[Icd.HrRngSeed] = U16(d, 1);
                Holding[Icd.HrRngSeed + 1] = U16(d, 3);
                return PostaSonucu.Tamam;
            default:
                return PostaSonucu.Tip;
        }
    }

    private void SistemYaz(ushort[] degerler)
    {
        if (SistemYanitsiz)
        {
            return;
        }
        // Safety gibi: gecersiz CAPS maskesi (MOVE'suz) RED, digerleri TAMAM.
        SistemYazmalari.Add(degerler);
        int g = Icd.InGuvenlikTaban;
        bool red = (degerler[0] == (ushort)SistemKomutTuru.Caps) && ((degerler[2] & (ushort)Yetenek.Move) == 0);
        Input[g + Icd.GvSonKomut] = degerler[0];
        Input[g + Icd.GvSonSonuc] = (ushort)(red ? SistemSonucu.Red : SistemSonucu.Tamam);
        Input[g + Icd.GvKomutSayaci]++;
        if (red)
        {
            Input[g + Icd.GvCapsRed]++;
        }
        else if (degerler[0] == (ushort)SistemKomutTuru.Caps)
        {
            Input[g + Icd.GvCapsOverride + degerler[1]] = degerler[2];
        }
    }

    private void SiparisYaz(ushort[] degerler)
    {
        SiparisYazmalari.Add(degerler);
        Input[Icd.InDspTaban + Icd.DspKomutSayaci]++;
        Input[Icd.InDspTaban + Icd.DspSonSonuc] = (ushort)KomutSonucu.Tamam;
    }

    private void Gir(string kayit)
    {
        if (!Bagli)
        {
            throw new BaglantiHatasi("bagli degil");
        }
        Istekler.Add(kayit);
        Exception? e = Hata?.Invoke(kayit);
        if (e is not null)
        {
            if (e is BaglantiHatasi)
            {
                Bagli = false;
            }
            throw e;
        }
    }
}

/// <summary>Yayinlanan goruntuleri ayni thread'de toplar (Progress gibi ertelemez).</summary>
internal sealed class Toplayici : IProgress<Anlik>
{
    private readonly Lock kilit = new();
    private Anlik? son;

    public Anlik? Son
    {
        get
        {
            lock (kilit)
            {
                return son;
            }
        }
    }

    /// <summary>Her goruntuyu ayrica iletir (AnaForm.Goster gibi; ornegin UdpDinleyici'ye oturum).</summary>
    public Action<Anlik>? Ilet { get; init; }

    public void Report(Anlik value)
    {
        lock (kilit)
        {
            son = value;
        }
        Ilet?.Invoke(value);
    }
}
