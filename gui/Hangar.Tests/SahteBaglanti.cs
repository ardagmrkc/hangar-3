namespace Hangar.Tests;

/// <summary>
/// Bellekte bir register haritasi tutan sahte Modbus baglantisi. Her istegi
/// "FC04 100 125" biciminde kaydeder; Hata ile istenen istekte hata atar.
/// </summary>
internal sealed class SahteBaglanti : IModbusBaglanti
{
    public ushort[] Input { get; } = new ushort[2100];
    public ushort[] Holding { get; } = [100, 2, 0, 0];
    public bool[] Coil { get; } = new bool[Icd.CoilSayisi];
    public bool[] Di { get; } = new bool[Icd.DiSayisi];
    public List<string> Istekler { get; } = [];
    /// <summary>HR 10-12'ye (siparis komutu) yazilanlar; HR 0-3'ten ayri tutulur.</summary>
    public List<ushort[]> SiparisYazmalari { get; } = [];
    public List<ushort[]> SistemYazmalari { get; } = [];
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
        if ((adres == Icd.HrSysKomut) && SistemYanitsiz)
        {
            return;
        }
        if (adres == Icd.HrSysKomut)
        {
            // Safety gibi: gecersiz CAPS maskesi (MOVE'suz) RED, digerleri TAMAM.
            SistemYazmalari.Add([.. degerler]);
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
            return;
        }
        if (adres == Icd.HrOrderSku)
        {
            SiparisYazmalari.Add([.. degerler]);
            Input[Icd.InDspTaban + Icd.DspKomutSayaci]++;
            Input[Icd.InDspTaban + Icd.DspSonSonuc] = (ushort)KomutSonucu.Tamam;
            return;
        }
        for (int i = 0; i < degerler.Count; i++)
        {
            Holding[adres + i] = degerler[i];
        }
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

    public void Report(Anlik value)
    {
        lock (kilit)
        {
            son = value;
        }
    }
}
