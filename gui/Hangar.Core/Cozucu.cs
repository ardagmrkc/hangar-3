namespace Hangar.Core;

/// <summary>Sistem blogu (input register 0-21).</summary>
public sealed record SistemBilgisi(
    ushort FwSurumu,
    SistemDurumu Durum,
    uint CalismaS,
    int RobotSayisi,
    DepoModu[] DepoModlari,
    ushort CpuYukuBinde,
    ushort AktifIs,
    ushort BekleyenIs,
    ushort LogKaybi,
    ushort PolisKaybi,
    ushort MinBosTampon,
    ulong OturumKimligi,
    ResetNedeni SonReset,
    uint SurumOzeti);

/// <summary>Bir robot blogu (16 register).</summary>
public sealed record RobotKaydi(
    byte Id,
    RobotTipi Tip,
    byte Depo,
    RobotDurumu Durum,
    Yetenek Yetenekler,
    Yetenek EtkinYetenekler,
    int XMm,
    int YMm,
    int ZMm,
    byte BataryaYuzde,
    byte ArizaKodu,
    ushort IsKimligi,
    ushort IsDonemi,
    ushort HbYasiMs,
    ushort Urun,
    ushort Hedef);

/// <summary>F4 Dispatcher ozeti (input register 600-647).</summary>
public sealed record DispatcherOzeti(
    int SiparisAlinan,
    int SiparisTeslim,
    int SiparisBasarisiz,
    int SiparisRed,
    int TeslimArda,
    int TeslimBaska,
    int AktifSiparis,
    int Atama,
    int Tekrar,
    int GonderimDusen,
    int Alarm,
    int GirisKomut,
    int GirisOto,
    int EnUzunBeklemeS,
    int KomutSayaci,
    int SonSiparis,
    KomutSonucu SonSonuc,
    bool OtomatikStok,
    int KomutDusen,
    int RampaBos,
    int[] SarjBos,
    int UrunAktif,
    int Rafta,
    int Tasinan,
    int Kontrolde,
    int Rampada,
    int Giriste,
    int KDolu,
    bool EnvanterTutarli,
    int UrunGelen,
    int UrunIade,
    int BozukBildirim,
    int KilitZamanAsimi,
    int KilitSiraIhlali,
    int KaynakRed,
    int FencingRed,
    int RezEngellenen,
    int[] Stok,
    int Askiya,
    int Yaslanma,
    int EnUzunHazmatBeklemeS);

/// <summary>Bir siparis (7 register).</summary>
public sealed record SiparisKaydi(
    ushort Id,
    byte Sku,
    SiparisDurumu Durum,
    SiparisAdimi Adim,
    SiparisNedeni Neden,
    ushort Km,
    ushort Urun,
    Kargo Kargo,
    byte BozukCikan,
    ushort SureS);

/// <summary>Bir urun (4 register). Dugum tasinirken 0xFFFF; Tutan tasiyan robotun id'si.</summary>
public sealed record UrunKaydi(
    ushort Id,
    byte Sku,
    UrunDurumu Durum,
    ushort Dugum,
    UrunBayragi Bayrak,
    byte Tutan);

/// <summary>
/// Bir is (6 register). Sahip robot id'si (0 yok). Oncelik etkin (bekledikce
/// yukselir, yaslanma), TemelOncelik isin kendi onceligi.
/// </summary>
public sealed record IsKaydi(
    ushort Id,
    IsTuru Tur,
    IsDurumu Durum,
    byte Sahip,
    IsOnceligi Oncelik,
    IsOnceligi TemelOncelik,
    ushort Siparis,
    ushort Urun,
    ushort YasS)
{
    /// <summary>Bekleyerek oncelik kazandi mi.</summary>
    public bool Yaslandi => Oncelik < TemelOncelik;
}

/// <summary>Register dizilerini kayitlara cevirir. Donanimdan ve EasyModbus'tan bagimsiz.</summary>
public static class Cozucu
{
    /// <summary>Iki register'dan 32 bit (ust kelime once).</summary>
    public static uint U32(ushort ust, ushort alt) => ((uint)ust << 16) | alt;

    /// <summary>Iki register'dan isaretli 32 bit (koordinatlar; dis halka y < 0).</summary>
    public static int I32(ushort ust, ushort alt) => unchecked((int)U32(ust, alt));

    public static SistemBilgisi Sistem(ReadOnlySpan<ushort> r)
    {
        if (r.Length < Icd.InSistemBoyu)
        {
            throw new ArgumentException($"sistem blogu {Icd.InSistemBoyu} register olmali", nameof(r));
        }

        DepoModu[] modlar = new DepoModu[3];
        for (int i = 0; i < modlar.Length; i++)
        {
            modlar[i] = (DepoModu)r[Icd.InDepotModeA + i];
        }

        ulong oturum = ((ulong)U32(r[Icd.InSessionId], r[Icd.InSessionId + 1]) << 32)
                       | U32(r[Icd.InSessionId + 2], r[Icd.InSessionId + 3]);

        return new SistemBilgisi(
            FwSurumu: r[Icd.InFwVersion],
            Durum: (SistemDurumu)r[Icd.InSystemState],
            CalismaS: U32(r[Icd.InUptimeS], r[Icd.InUptimeS + 1]),
            RobotSayisi: r[Icd.InRobotCount],
            DepoModlari: modlar,
            CpuYukuBinde: r[Icd.InCpuLoadPermille],
            AktifIs: r[Icd.InActiveJobs],
            BekleyenIs: r[Icd.InPendingJobs],
            LogKaybi: r[Icd.InLogDrops],
            PolisKaybi: r[Icd.InNetPolicedDrops],
            MinBosTampon: r[Icd.InMinFreeNetBuffers],
            OturumKimligi: oturum,
            SonReset: (ResetNedeni)r[Icd.InLastResetCause],
            SurumOzeti: U32(r[Icd.InBuildHash], r[Icd.InBuildHash + 1]));
    }

    public static RobotKaydi Robot(ReadOnlySpan<ushort> b)
    {
        if (b.Length < Icd.RobotBlokBoyu)
        {
            throw new ArgumentException($"robot blogu {Icd.RobotBlokBoyu} register olmali", nameof(b));
        }

        return new RobotKaydi(
            Id: (byte)(b[Icd.RobotIdTip] >> 8),
            Tip: (RobotTipi)(b[Icd.RobotIdTip] & 0xFF),
            Depo: (byte)(b[Icd.RobotDepoDurum] >> 8),
            Durum: (RobotDurumu)(b[Icd.RobotDepoDurum] & 0xFF),
            Yetenekler: (Yetenek)b[Icd.RobotCaps],
            EtkinYetenekler: (Yetenek)b[Icd.RobotEffCaps],
            XMm: I32(b[Icd.RobotX], b[Icd.RobotX + 1]),
            YMm: I32(b[Icd.RobotY], b[Icd.RobotY + 1]),
            ZMm: I32(b[Icd.RobotZ], b[Icd.RobotZ + 1]),
            BataryaYuzde: (byte)(b[Icd.RobotBataryaAriza] >> 8),
            ArizaKodu: (byte)(b[Icd.RobotBataryaAriza] & 0xFF),
            IsKimligi: b[Icd.RobotJobId],
            IsDonemi: b[Icd.RobotJobEpoch],
            HbYasiMs: b[Icd.RobotHbYasi],
            Urun: b[Icd.RobotUrun],
            Hedef: b[Icd.RobotHedef]);
    }

    /// <summary>256 register'lik robot alanindan ilk 'adet' robotu cozer (en fazla 16).</summary>
    public static RobotKaydi[] Robotlar(ReadOnlySpan<ushort> alan, int adet)
    {
        int n = Math.Clamp(adet, 0, Math.Min(Icd.AzamiRobot, alan.Length / Icd.RobotBlokBoyu));
        RobotKaydi[] sonuc = new RobotKaydi[n];
        for (int k = 0; k < n; k++)
        {
            sonuc[k] = Robot(alan.Slice(k * Icd.RobotBlokBoyu, Icd.RobotBlokBoyu));
        }
        return sonuc;
    }

    private static byte Ust(ushort r) => (byte)(r >> 8);

    private static byte Alt(ushort r) => (byte)(r & 0xFF);

    private static void BoyDenetle(ReadOnlySpan<ushort> r, int boy, string ad)
    {
        if (r.Length < boy)
        {
            throw new ArgumentException($"{ad} {boy} register olmali", nameof(r));
        }
    }

    public static DispatcherOzeti Ozet(ReadOnlySpan<ushort> d)
    {
        BoyDenetle(d, Icd.InDspBoyu, "dispatcher ozeti");
        int[] sarj = new int[Icd.DepoSayisi];
        for (int i = 0; i < sarj.Length; i++)
        {
            sarj[i] = d[Icd.DspSarjBosA + i];
        }
        int[] stok = new int[Skular.Sayi];
        for (int i = 0; i < stok.Length; i++)
        {
            stok[i] = d[Icd.DspStok + i];
        }

        return new DispatcherOzeti(
            SiparisAlinan: d[Icd.DspSipAlinan],
            SiparisTeslim: d[Icd.DspSipTeslim],
            SiparisBasarisiz: d[Icd.DspSipBasarisiz],
            SiparisRed: d[Icd.DspSipRed],
            TeslimArda: d[Icd.DspTeslimArda],
            TeslimBaska: d[Icd.DspTeslimBaska],
            AktifSiparis: d[Icd.DspAktifSiparis],
            Atama: d[Icd.DspAtama],
            Tekrar: d[Icd.DspTekrar],
            GonderimDusen: d[Icd.DspGonderimDusen],
            Alarm: d[Icd.DspAlarm],
            GirisKomut: d[Icd.DspGirisKomut],
            GirisOto: d[Icd.DspGirisOto],
            EnUzunBeklemeS: d[Icd.DspEnUzunBeklemeS],
            KomutSayaci: d[Icd.DspKomutSayaci],
            SonSiparis: d[Icd.DspSonSiparis],
            SonSonuc: (KomutSonucu)d[Icd.DspSonSonuc],
            OtomatikStok: d[Icd.DspOtomatikStok] != 0,
            KomutDusen: d[Icd.DspKomutDusen],
            RampaBos: d[Icd.DspRampaBos],
            SarjBos: sarj,
            UrunAktif: d[Icd.DspUrunAktif],
            Rafta: d[Icd.DspUrunRafta],
            Tasinan: d[Icd.DspUrunTasinan],
            Kontrolde: d[Icd.DspUrunKontrolde],
            Rampada: d[Icd.DspUrunRampada],
            Giriste: d[Icd.DspUrunGiriste],
            KDolu: d[Icd.DspKDolu],
            EnvanterTutarli: d[Icd.DspEnvTutarli] != 0,
            UrunGelen: d[Icd.DspUrunGelen],
            UrunIade: d[Icd.DspUrunIade],
            BozukBildirim: d[Icd.DspBozukBildirim],
            KilitZamanAsimi: d[Icd.DspKilitZamanAsimi],
            KilitSiraIhlali: d[Icd.DspKilitSiraIhlali],
            KaynakRed: d[Icd.DspKaynakRed],
            FencingRed: d[Icd.DspFencingRed],
            RezEngellenen: d[Icd.DspRezEngellenen],
            Stok: stok,
            Askiya: d[Icd.DspAskiya],
            Yaslanma: d[Icd.DspYaslanma],
            EnUzunHazmatBeklemeS: d[Icd.DspEnUzunHazmatS]);
    }

    /// <summary>Siparis tablosunun dolu slotlari (id != 0), tablo sirasiyla.</summary>
    public static SiparisKaydi[] Siparisler(ReadOnlySpan<ushort> alan)
    {
        BoyDenetle(alan, Icd.InSiparisBoyu, "siparis tablosu");
        List<SiparisKaydi> sonuc = [];
        for (int i = 0; i < Icd.SiparisAzami; i++)
        {
            ReadOnlySpan<ushort> b = alan.Slice(i * Icd.SiparisBlokBoyu, Icd.SiparisBlokBoyu);
            if (b[Icd.SiparisId] == 0)
            {
                continue;
            }
            sonuc.Add(new SiparisKaydi(
                Id: b[Icd.SiparisId],
                Sku: Ust(b[Icd.SiparisSkuDurum]),
                Durum: (SiparisDurumu)Alt(b[Icd.SiparisSkuDurum]),
                Adim: (SiparisAdimi)Ust(b[Icd.SiparisAdimNeden]),
                Neden: (SiparisNedeni)Alt(b[Icd.SiparisAdimNeden]),
                Km: b[Icd.SiparisKm],
                Urun: b[Icd.SiparisUrun],
                Kargo: (Kargo)Ust(b[Icd.SiparisKargoHasar]),
                BozukCikan: Alt(b[Icd.SiparisKargoHasar]),
                SureS: b[Icd.SiparisSureS]));
        }
        return [.. sonuc];
    }

    /// <summary>Urun tablosunun dolu slotlari (id != 0).</summary>
    public static UrunKaydi[] Urunler(ReadOnlySpan<ushort> alan)
    {
        BoyDenetle(alan, Icd.InUrunBoyu, "urun tablosu");
        List<UrunKaydi> sonuc = [];
        for (int i = 0; i < Icd.UrunAzami; i++)
        {
            ReadOnlySpan<ushort> b = alan.Slice(i * Icd.UrunBlokBoyu, Icd.UrunBlokBoyu);
            if (b[Icd.UrunId] == 0)
            {
                continue;
            }
            sonuc.Add(new UrunKaydi(
                Id: b[Icd.UrunId],
                Sku: Ust(b[Icd.UrunSkuDurum]),
                Durum: (UrunDurumu)Alt(b[Icd.UrunSkuDurum]),
                Dugum: b[Icd.UrunDugum],
                Bayrak: (UrunBayragi)Ust(b[Icd.UrunBayrakTutan]),
                Tutan: Alt(b[Icd.UrunBayrakTutan])));
        }
        return [.. sonuc];
    }

    /// <summary>
    /// Is tablosu: alan[0] dolu is sayisi, ardindan sikistirilmis bloklar.
    /// Alan kisa okunduysa (yalnizca ilk istek) sigan kadari cozulur.
    /// </summary>
    public static IsKaydi[] Isler(ReadOnlySpan<ushort> alan)
    {
        if (alan.Length < 1)
        {
            return [];
        }
        int n = Math.Min(Math.Min((int)alan[0], Icd.IsAzami), (alan.Length - 1) / Icd.IsBlokBoyu);
        IsKaydi[] sonuc = new IsKaydi[n];
        for (int i = 0; i < n; i++)
        {
            ReadOnlySpan<ushort> b = alan.Slice(1 + (i * Icd.IsBlokBoyu), Icd.IsBlokBoyu);
            sonuc[i] = new IsKaydi(
                Id: b[Icd.IsId],
                Tur: (IsTuru)Ust(b[Icd.IsTurDurum]),
                Durum: (IsDurumu)Alt(b[Icd.IsTurDurum]),
                Sahip: Ust(b[Icd.IsSahipOncelik]),
                Oncelik: (IsOnceligi)(Alt(b[Icd.IsSahipOncelik]) & Icd.IsOncelikMaske),
                TemelOncelik: (IsOnceligi)((Alt(b[Icd.IsSahipOncelik]) >> Icd.IsOncelikKayma) & Icd.IsOncelikMaske),
                Siparis: b[Icd.IsSiparis],
                Urun: b[Icd.IsUrun],
                YasS: b[Icd.IsYasS]);
        }
        return sonuc;
    }
}
