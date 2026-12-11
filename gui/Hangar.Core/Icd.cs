namespace Hangar.Core;

/// <summary>
/// Modbus register haritasi (ICD). Kaynak: firmware/App/net/regmap.h ve
/// firmware/App/proto/hangar_types.h. Adresler 0 tabanli; 32 bit degerler
/// iki register'da, ust kelime once (EasyModbus RegisterOrder.HighLow).
/// Hangar.Tests/IcdUyumTestleri bu degerleri C basliklariyla karsilastirir.
/// </summary>
public static class Icd
{
    public const int TcpPort = 502;
    public const byte UnitId = 1;
    public const ushort FwSurumu = 0x0200;
    public const int RegOkumaAzami = 125;
    public const int RegYazmaAzami = 123;

    // Coil'ler (FC01 / FC05)
    public const int CoilEstopEngage = 0;
    public const int CoilTelemetryEnable = 1;
    public const int CoilLogStreamEnable = 2;
    public const int CoilSayisi = 3;

    // Discrete input'lar (FC02)
    public const int DiEstopActive = 0;
    public const int DiAnyFault = 1;
    public const int DiSecureSessionReady = 2;
    public const int DiLastBootWasFault = 3;
    public const int DiSayisi = 4;

    // Input register'lar (FC04): sistem blogu 0-21
    public const int InFwVersion = 0;
    public const int InSystemState = 1;
    public const int InUptimeS = 2;
    public const int InRobotCount = 4;
    public const int InDepotModeA = 5;
    public const int InCpuLoadPermille = 8;
    public const int InActiveJobs = 9;
    public const int InPendingJobs = 10;
    public const int InLogDrops = 11;
    public const int InNetPolicedDrops = 12;
    public const int InMinFreeNetBuffers = 13;
    public const int InSessionId = 14;
    public const int InLastResetCause = 18;
    public const int InBuildHash = 20;
    public const int InSistemBoyu = 22;

    // Robot bloklari: robot k = 100 + 16k
    public const int InRobotTaban = 100;
    public const int RobotBlokBoyu = 16;
    public const int AzamiRobot = 16;
    public const int InRobotBoyu = RobotBlokBoyu * AzamiRobot;

    public const int RobotIdTip = 0;
    public const int RobotDepoDurum = 1;
    public const int RobotCaps = 2;
    public const int RobotEffCaps = 3;
    public const int RobotX = 4;
    public const int RobotY = 6;
    public const int RobotZ = 8;
    public const int RobotBataryaAriza = 10;
    public const int RobotJobId = 11;
    public const int RobotJobEpoch = 12;
    public const int RobotHbYasi = 13;

    // Sonraki fazlarin bloklari (F2'de sifir okunur)
    public const int InFaultRecord = 400;
    public const int InFaultRecordBoyu = 32;
    public const int InTimingTable = 500;
    public const int InTimingTableBoyu = 60;
    public const int InSecureResp = 2000;
    public const int InSecureRespBoyu = 72;

    // Holding register'lar (FC03 / FC06 / FC16)
    public const int HrTelemPeriodMs = 0;
    public const int HrLogLevel = 1;
    public const int HrRngSeed = 2;
    public const int HrSayisi = 4;
    public const int TelemPeriyotAsgari = 50;
    public const int TelemPeriyotAzami = 1000;
    public const int TelemPeriyotVarsayilan = 100;

    // Modbus exception kodlari
    public const byte HataFonksiyon = 0x01;
    public const byte HataAdres = 0x02;
    public const byte HataDeger = 0x03;
    public const byte HataCihaz = 0x04;
    public const byte HataMesgul = 0x06;
    public const byte HataHedefYok = 0x0B;

    /// <summary>
    /// GUI'nin robot bloklarini okudugu uc istek (125 + 125 + 6 = 256 register).
    /// </summary>
    public static readonly (int Adres, int Adet)[] RobotOkumalari =
    [
        (InRobotTaban, RegOkumaAzami),
        (InRobotTaban + RegOkumaAzami, RegOkumaAzami),
        (InRobotTaban + (2 * RegOkumaAzami), InRobotBoyu - (2 * RegOkumaAzami)),
    ];
}
