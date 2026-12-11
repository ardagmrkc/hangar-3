using System.Globalization;
using System.Text.RegularExpressions;

namespace Hangar.Tests;

/// <summary>
/// C# ICD sabitleri ile firmware basliklari ayni mi? Biri degisip digeri
/// unutulursa GUI yanlis adresi okur; bu test onu yakalar.
/// </summary>
[TestFixture]
public partial class IcdUyumTestleri
{
    private static readonly Dictionary<string, long> Beklenen = new()
    {
        ["REG_FW_SURUMU"] = Icd.FwSurumu,
        ["REG_COIL_ESTOP_ENGAGE"] = Icd.CoilEstopEngage,
        ["REG_COIL_TELEMETRY_ENABLE"] = Icd.CoilTelemetryEnable,
        ["REG_COIL_LOG_STREAM_ENABLE"] = Icd.CoilLogStreamEnable,
        ["REG_COIL_SAYISI"] = Icd.CoilSayisi,
        ["REG_DI_ESTOP_ACTIVE"] = Icd.DiEstopActive,
        ["REG_DI_ANY_FAULT"] = Icd.DiAnyFault,
        ["REG_DI_SECURE_SESSION_READY"] = Icd.DiSecureSessionReady,
        ["REG_DI_LAST_BOOT_WAS_FAULT"] = Icd.DiLastBootWasFault,
        ["REG_DI_SAYISI"] = Icd.DiSayisi,
        ["REG_IN_FW_VERSION"] = Icd.InFwVersion,
        ["REG_IN_SYSTEM_STATE"] = Icd.InSystemState,
        ["REG_IN_UPTIME_S"] = Icd.InUptimeS,
        ["REG_IN_ROBOT_COUNT"] = Icd.InRobotCount,
        ["REG_IN_DEPOT_MODE_A"] = Icd.InDepotModeA,
        ["REG_IN_CPU_LOAD_PERMILLE"] = Icd.InCpuLoadPermille,
        ["REG_IN_ACTIVE_JOBS"] = Icd.InActiveJobs,
        ["REG_IN_PENDING_JOBS"] = Icd.InPendingJobs,
        ["REG_IN_LOG_DROPS"] = Icd.InLogDrops,
        ["REG_IN_NET_POLICED_DROPS"] = Icd.InNetPolicedDrops,
        ["REG_IN_MIN_FREE_NET_BUFFERS"] = Icd.InMinFreeNetBuffers,
        ["REG_IN_SESSION_ID"] = Icd.InSessionId,
        ["REG_IN_LAST_RESET_CAUSE"] = Icd.InLastResetCause,
        ["REG_IN_BUILD_HASH"] = Icd.InBuildHash,
        ["REG_IN_SISTEM_BOYU"] = Icd.InSistemBoyu,
        ["REG_IN_ROBOT_TABAN"] = Icd.InRobotTaban,
        ["REG_ROBOT_BLOK_BOYU"] = Icd.RobotBlokBoyu,
        ["REG_IN_FAULT_RECORD"] = Icd.InFaultRecord,
        ["REG_IN_FAULT_RECORD_BOYU"] = Icd.InFaultRecordBoyu,
        ["REG_IN_TIMING_TABLE"] = Icd.InTimingTable,
        ["REG_IN_TIMING_TABLE_BOYU"] = Icd.InTimingTableBoyu,
        ["REG_IN_SECURE_RESP"] = Icd.InSecureResp,
        ["REG_IN_SECURE_RESP_BOYU"] = Icd.InSecureRespBoyu,
        ["REG_ROBOT_ID_TIP"] = Icd.RobotIdTip,
        ["REG_ROBOT_DEPO_DURUM"] = Icd.RobotDepoDurum,
        ["REG_ROBOT_CAPS"] = Icd.RobotCaps,
        ["REG_ROBOT_EFF_CAPS"] = Icd.RobotEffCaps,
        ["REG_ROBOT_X"] = Icd.RobotX,
        ["REG_ROBOT_Y"] = Icd.RobotY,
        ["REG_ROBOT_Z"] = Icd.RobotZ,
        ["REG_ROBOT_BATARYA_ARIZA"] = Icd.RobotBataryaAriza,
        ["REG_ROBOT_JOB_ID"] = Icd.RobotJobId,
        ["REG_ROBOT_JOB_EPOCH"] = Icd.RobotJobEpoch,
        ["REG_ROBOT_HB_YASI"] = Icd.RobotHbYasi,
        ["REG_HR_TELEM_PERIOD_MS"] = Icd.HrTelemPeriodMs,
        ["REG_HR_LOG_LEVEL"] = Icd.HrLogLevel,
        ["REG_HR_RNG_SEED"] = Icd.HrRngSeed,
        ["REG_HR_SAYISI"] = Icd.HrSayisi,
        ["REG_TELEM_PERIYOT_ASGARI"] = Icd.TelemPeriyotAsgari,
        ["REG_TELEM_PERIYOT_AZAMI"] = Icd.TelemPeriyotAzami,
        ["REG_TELEM_PERIYOT_VARSAYILAN"] = Icd.TelemPeriyotVarsayilan,
        ["MB_TCP_PORT"] = Icd.TcpPort,
        ["MB_UNIT_ID"] = Icd.UnitId,
        ["MB_REG_OKUMA_AZAMI"] = Icd.RegOkumaAzami,
        ["MB_REG_YAZMA_AZAMI"] = Icd.RegYazmaAzami,
        ["MB_HATA_FONKSIYON"] = Icd.HataFonksiyon,
        ["MB_HATA_ADRES"] = Icd.HataAdres,
        ["MB_HATA_DEGER"] = Icd.HataDeger,
        ["MB_HATA_MESGUL"] = Icd.HataMesgul,
        ["MB_HATA_HEDEF_YOK"] = Icd.HataHedefYok,
        ["HNG_AZAMI_ROBOT"] = Icd.AzamiRobot,
        // F3: cerceve, UDP ve dunya
        ["HNG_SYNC0"] = Icd.Sync0,
        ["HNG_SYNC1"] = Icd.Sync1,
        ["HNG_SURUM"] = Icd.CerceveSurumu,
        ["HNG_BASLIK_BOYU"] = Icd.BaslikBoyu,
        ["HNG_CRC_BOYU"] = Icd.CrcBoyu,
        ["HNG_ETIKET_BOYU"] = Icd.EtiketBoyu,
        ["HNG_UDP_AZAMI"] = Icd.UdpAzami,
        ["HNG_BAYRAK_AUTH"] = Icd.BayrakAuth,
        ["HNG_BAYRAK_ACK_REQ"] = Icd.BayrakAckReq,
        ["HNG_DUGUM_PC"] = Icd.DugumPc,
        ["HNG_DUGUM_STM32"] = Icd.DugumStm32,
        ["HNG_DUGUM_ROBOT_ILK"] = Icd.DugumRobotIlk,
        ["HNG_DUGUM_ROBOT_SON"] = Icd.DugumRobotSon,
        ["HNG_HEDEF_DEPO_A"] = Icd.HedefDepoA,
        ["HNG_HEDEF_DEPO_B"] = Icd.HedefDepoB,
        ["HNG_HEDEF_DEPO_C"] = Icd.HedefDepoC,
        ["HNG_HEDEF_HERKES"] = Icd.HedefHerkes,
        ["TLM_ROBOT_BOYU"] = Icd.TelemetriKaydiBoyu,
        ["NET_TX_PORT_TELEMETRI"] = Icd.UdpTelemetriPortu,
        ["NET_TX_PORT_BUS"] = Icd.UdpBusPortu,
        ["NET_TX_PORT_LOG"] = Icd.UdpLogPortu,
        ["HNG_IZGARA_KENAR"] = Icd.IzgaraKenar,
        ["HNG_HUCRE_MM"] = Icd.HucreMm,
        ["HNG_DEPO_ARALIGI_MM"] = Icd.DepoAraligiMm,
        ["HNG_DEPO_SAYISI"] = Icd.DepoSayisi,
    };

    /// <summary>C enum onekleri ile C# enum'lari: HNG_ROBOT_GEZGIN = RobotTipi.Gezgin ...</summary>
    private static readonly (string Onek, Type Tur, string[] Haric)[] Enumlar =
    [
        ("HNG_ROBOT_", typeof(RobotTipi), ["HNG_ROBOT_TIP_SAYISI"]),
        ("HNG_CAP_", typeof(Yetenek), ["HNG_CAP_HEPSI"]),
        ("HNG_RDURUM_", typeof(RobotDurumu), []),
        ("HNG_SISTEM_", typeof(SistemDurumu), []),
        ("HNG_MOD_", typeof(DepoModu), []),
        ("HNG_RESET_", typeof(ResetNedeni), []),
        ("HNG_LOG_", typeof(LogSeviyesi), []),
        ("HNG_TIP_", typeof(MesajTipi), []),
    ];

    private static Dictionary<string, long> cTanimlari = [];

    [GeneratedRegex(@"^\s*#define\s+([A-Z0-9_]+)\s+\(?\s*(0x[0-9A-Fa-f]+|[0-9]+)U?\s*\)?\s*(?:/\*.*)?$")]
    private static partial Regex TanimDeseni();

    [OneTimeSetUp]
    public void BasliklariOku()
    {
        string kok = DepoKoku.Bul();
        string[] basliklar =
        [
            "firmware/App/net/regmap.h",
            "firmware/App/net/modbus_pdu.h",
            "firmware/App/proto/hangar_types.h",
            "firmware/App/fleet/robot.h",
            "firmware/App/net/telemetri.h",
            "firmware/App/net/net_tx.h",
        ];
        cTanimlari = [];
        foreach (string b in basliklar)
        {
            foreach (string satir in File.ReadLines(Path.Combine(kok, b)))
            {
                Match m = TanimDeseni().Match(satir);
                if (m.Success)
                {
                    string d = m.Groups[2].Value;
                    cTanimlari[m.Groups[1].Value] = d.StartsWith("0x", StringComparison.Ordinal)
                        ? long.Parse(d.AsSpan(2), NumberStyles.HexNumber, CultureInfo.InvariantCulture)
                        : long.Parse(d, CultureInfo.InvariantCulture);
                }
            }
        }
        Assert.That(cTanimlari, Has.Count.GreaterThan(100), "C basliklari okunamadi");
    }

    [Test]
    public void Register_adresleri_ve_sinirlar_C_ile_ayni()
    {
        foreach ((string ad, long deger) in Beklenen)
        {
            Assert.That(cTanimlari.ContainsKey(ad), Is.True, $"{ad} C basliklarinda yok");
            Assert.That(deger, Is.EqualTo(cTanimlari[ad]), ad);
        }
    }

    [Test]
    public void Durum_kodlari_C_ile_ayni()
    {
        foreach ((string onek, Type tur, string[] haric) in Enumlar)
        {
            List<string> cAdlari = [.. cTanimlari.Keys.Where(k => k.StartsWith(onek, StringComparison.Ordinal) && !haric.Contains(k))];
            string[] csAdlari = [.. Enum.GetNames(tur).Where(n => n != "Yok")];
            Assert.That(cAdlari, Has.Count.EqualTo(csAdlari.Length), $"{onek}* sayisi");
            foreach (string cAdi in cAdlari)
            {
                string kisa = cAdi[onek.Length..].Replace("_", "", StringComparison.Ordinal);   // ORDER_NEW -> OrderNew
                string? csAdi = csAdlari.FirstOrDefault(n => string.Equals(n, kisa, StringComparison.OrdinalIgnoreCase));
                Assert.That(csAdi, Is.Not.Null, $"{cAdi} icin {tur.Name} uyesi yok");
                long csDeger = Convert.ToInt64(Enum.Parse(tur, csAdi!), CultureInfo.InvariantCulture);
                Assert.That(csDeger, Is.EqualTo(cTanimlari[cAdi]), cAdi);
            }
        }
    }
}

/// <summary>Depo kokunu (firmware/ klasorunun oldugu yer) bulur.</summary>
internal static class DepoKoku
{
    public static string Bul()
    {
        DirectoryInfo? d = new(TestContext.CurrentContext.TestDirectory);
        while (d is not null)
        {
            if (File.Exists(Path.Combine(d.FullName, "firmware", "App", "net", "regmap.h")))
            {
                return d.FullName;
            }
            d = d.Parent;
        }
        Assert.Fail("Depo koku bulunamadi (firmware/App/net/regmap.h)");
        return string.Empty;
    }
}
