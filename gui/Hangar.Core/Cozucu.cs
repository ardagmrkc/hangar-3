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
    ushort HbYasiMs);

/// <summary>Register dizilerini kayitlara cevirir. Donanimdan ve EasyModbus'tan bagimsiz.</summary>
public static class Cozucu
{
    /// <summary>Iki register'dan 32 bit (ust kelime once).</summary>
    public static uint U32(ushort ust, ushort alt) => ((uint)ust << 16) | alt;

    /// <summary>Iki register'dan isaretli 32 bit (koordinatlar; koridor y = -4000).</summary>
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
            HbYasiMs: b[Icd.RobotHbYasi]);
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
}
