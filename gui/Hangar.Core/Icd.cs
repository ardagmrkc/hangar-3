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

    // UDP portlari (F3, firmware/App/net/net_tx.h). Kart telemetriyi PC'ye
    // (192.168.10.1:5001), otobus aynasini yayina (192.168.10.255:5002) yollar.
    public const int UdpTelemetriPortu = 5001;
    public const int UdpBusPortu = 5002;
    public const int UdpLogPortu = 5003;

    // HANGAR cercevesi (firmware/App/proto/hangar_types.h, frame.h)
    public const byte Sync0 = 0xA5;
    public const byte Sync1 = 0x5A;
    public const byte CerceveSurumu = 0x02;
    public const int BaslikBoyu = 12;
    public const int CrcBoyu = 2;
    public const int EtiketBoyu = 16;
    public const int UdpAzami = 1472;
    public const byte BayrakAuth = 0x01;
    public const byte BayrakAckReq = 0x02;
    public const byte DugumPc = 0x00;
    public const byte DugumStm32 = 0x01;
    public const byte DugumRobotIlk = 0x10;
    public const byte DugumRobotSon = 0x1F;
    public const byte HedefDepoA = 0xFA;
    public const byte HedefDepoB = 0xFB;
    public const byte HedefDepoC = 0xFC;
    public const byte HedefHerkes = 0xFF;

    // TELEMETRY yuku: robot basina 26 bayt (firmware/App/net/telemetri.h)
    public const int TelemetriKaydiBoyu = 26;

    // Dunya (firmware/App/fleet/robot.h): mm, depo 6 x 6 hucre, A/B/C yan yana
    public const int IzgaraKenar = 6;
    public const int HucreMm = 4000;
    public const int DepoAraligiMm = 40000;
    public const int DepoSayisi = 3;
    public const int KoridorYMm = -4000;     // depolar arasi transfer koridoru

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
