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
    public const int CoilAutoRestock = 3;
    public const int CoilSayisi = 4;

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
    public const int RobotUrun = 14;     // tasinan urun (0 yok), F4
    public const int RobotHedef = 15;    // gidilen dugum (0xFFFF yok), F4

    // F5 fault kaydi 400-431 (fault_kayit.h FREG_*): 32 bit degerler ust kelime once,
    // gorev adi 2 karakter / register (ilk karakter ust baytta)
    public const int InFaultRecord = 400;
    public const int InFaultRecordBoyu = 32;
    public const int FregTip = 0;
    public const int FregArdisik = 1;
    public const int FregPc = 2;
    public const int FregLr = 4;
    public const int FregCfsr = 6;
    public const int FregHfsr = 8;
    public const int FregMmfar = 10;
    public const int FregBfar = 12;
    public const int FregWdgMaske = 14;
    public const int FregTick = 16;
    public const int FregSatir = 18;
    public const int FregGorev = 20;
    public const int FregXpsr = 28;
    public const int FregExcReturn = 30;
    public const int FaultGorevAdi = 16;

    // F5 guvenlik blogu 440-471 (regmap.h REG_GV_*)
    public const int InGuvenlikTaban = 440;
    public const int InGuvenlikBoyu = 32;
    public const int GvSonKomut = 0;
    public const int GvSonSonuc = 1;
    public const int GvKomutSayaci = 2;
    public const int GvCapsRed = 3;
    public const int GvEstopKaynak = 4;
    public const int GvEstopSayisi = 5;
    public const int GvArdisik = 6;
    public const int GvGuvenliMod = 7;
    public const int GvKorunanKayit = 8;
    public const int GvLogSeq = 9;
    public const int GvLogKayit = 10;      // 10-11
    public const int GvLogDrops = 12;      // 12-13
    public const int GvLogCerceve = 14;
    public const int GvEnjeksiyon = 15;
    public const int GvCapsOverride = 16;  // 16-31: robot k

    // F6 ariza devri blogu 1600-1631 (regmap.h REG_DV_*)
    public const int InDevirTaban = 1600;
    public const int InDevirBoyu = 32;
    public const int DvRobotAriza = 0;
    public const int DvKiraDoldu = 1;
    public const int DvDevir = 2;
    public const int DvKurtarma = 3;
    public const int DvDevirTamam = 4;
    public const int DvDevirBasarisiz = 5;
    public const int DvRobotDonen = 6;
    public const int DvSonDevirMs = 7;
    public const int DvEnUzunDevirMs = 8;
    public const int DvArizaliMaske = 9;
    public const int DvStale = 10;
    public const int DvArizaIzinli = 11;
    public const int DvKendiToparlama = 12;
    public const int DvServisUstlenme = 13;
    public const int DvServisOnarim = 14;
    public const int DvEnUzunServisDs = 15;   // 0,1 s
    public const int ArizaKalici = 0x40;      // ROBOT_ARIZA arg2 bayragi (HNG_ARIZA_KALICI)
    public const int ServisRobotSayisi = 3;   // filonun son uc kimligi (robot.h)
    public const int DvRobot = 16;         // 16-31: robot k, ust bayt tespit, alt bayt kod

    // F8 zamanlama tablosu (regmap.h REG_ZT_*, wcet_cekirdek.h): 13 gorev sinifi
    // x 5 register (C_max us, R_max us u32, kacirma, asim) + ek blok + yol planlama.
    public const int InTimingTable = 1700;
    public const int InTimingTableBoyu = 120;
    public const int ZtSatirBoyu = 5;
    public const int ZtCMax = 0;
    public const int ZtRMax = 1;          // u32
    public const int ZtKacirma = 3;
    public const int ZtAsim = 4;
    public const int ZtIsSayisi = 65;     // 65 + 2s, u32
    public const int ZtYigin = 91;        // 91 + s, en az bos yigin (kelime; 0xFFFF olculmedi)
    public const int ZtSureS = 104;
    public const int ZtCpuMax = 105;      // binde
    public const int ZtSifirlama = 106;
    public const int ZtSoguk = 107;
    public const int ZtBfsMax = 108;      // us
    public const int ZtIsBfsMax = 109;
    public const int ZtBfsCagri = 110;    // u32
    public const int ZtPlanSunulan = 112; // u32
    public const int ZtPlanBeklemeMax = 114; // us
    public const int ZtPlanBirikmeMax = 115;
    public const int ZtPlanBayat = 116;
    public const int ZtPlanYolsuz = 117;
    public const int ZtPlanGec = 118;
    public const int ZtPlanParam = 119;   // ust bayt T ms, alt bayt b
    public const int WcetSinifSayisi = 13;

    // F7 guvenli posta kutusu (PostaKutusu.cs): istek HR 1000 (boy) + 1001-1070,
    // yanit IN 2000 (boy) + 2001-2070, sayaclar IN 2080-2095. Komut register'lari
    // (HR 2-3, 10-12, 20-22) duz Modbus'tan yazilamaz (exception 02).
    public const int InSecureResp = 2000;
    public const int InSecureRespBoyu = 72;
    public const int HrSecureReq = 1000;
    public const int HrSecureReqBoyu = 71;
    public const int InSecureStat = 2080;
    public const int InSecureStatBoyu = 16;
    public const int GsSonSayac = 0;      // u32
    public const int GsKabul = 2;         // u32
    public const int GsEtiketHatasi = 4;  // u32
    public const int GsReplay = 6;        // u32
    public const int GsBicim = 8;
    public const int GsSonSonuc = 9;      // PostaSonucu
    public const int GsSonTip = 10;
    public const int GsTlmSayac = 11;     // u32
    public const int GsArkaUc = 13;       // 0 yazilim, 1 CRYP

    // F7 kripto arka ucu ve acilis olcumu IN 2096-2127 (kripto.h KO_*): CRYP oz
    // testi ve iki arka ucun is basina dongu sureleri. Acilista bir kez
    // dolar; worker oturum basina bir kez okur.
    public const int InKriptoOlcum = 2096;
    public const int InKriptoOlcumBoyu = 32;
    public const int KoCrypDurum = 0;     // CrypDurumu
    public const int KoOzTest = 1;        // 0 gecti, k: k. denetim kaldi, 0xFFFF denenmedi
    public const int KoRevizyon = 2;      // DBGMCU REV_ID
    public const int KoTekrar = 3;        // 0: olcum yok
    public const int KoMhz = 4;
    public const int KoSure = 8;          // 8 + 4 * (2 * is + arka uc): soguk_max u32, sicak_min u32

    // F4 Dispatcher ozeti 600-647
    public const int InDspTaban = 600;
    public const int InDspBoyu = 48;
    public const int DspSipAlinan = 0;
    public const int DspSipTeslim = 1;
    public const int DspSipBasarisiz = 2;
    public const int DspSipRed = 3;
    public const int DspTeslimArda = 4;
    public const int DspTeslimBaska = 5;
    public const int DspAktifSiparis = 6;
    public const int DspAtama = 7;
    public const int DspTekrar = 8;
    public const int DspGonderimDusen = 9;
    public const int DspAlarm = 10;
    public const int DspGirisKomut = 11;
    public const int DspGirisOto = 12;
    public const int DspEnUzunBeklemeS = 13;
    public const int DspKomutSayaci = 14;
    public const int DspSonSiparis = 15;
    public const int DspSonSonuc = 16;
    public const int DspOtomatikStok = 17;
    public const int DspKomutDusen = 18;
    public const int DspRampaBos = 19;
    public const int DspSarjBosA = 20;   // 20-22: A, B, C
    public const int DspUrunAktif = 23;
    public const int DspUrunRafta = 24;
    public const int DspUrunTasinan = 25;
    public const int DspUrunKontrolde = 26;
    public const int DspUrunRampada = 27;
    public const int DspUrunGiriste = 28;
    public const int DspKDolu = 29;
    public const int DspEnvTutarli = 30;
    public const int DspUrunGelen = 31;
    public const int DspUrunIade = 32;
    public const int DspBozukBildirim = 33;
    public const int DspKilitZamanAsimi = 34;
    public const int DspKilitSiraIhlali = 35;
    public const int DspKaynakRed = 36;
    public const int DspFencingRed = 37;
    public const int DspRezEngellenen = 38;
    public const int DspAskiya = 39;     // preemption: askiya alinan is
    public const int DspStok = 40;       // 40-45: cesit basina verilebilir urun
    public const int DspYaslanma = 46;   // yaslanmayla kazanilan oncelik kademesi
    public const int DspEnUzunHazmatS = 47;

    // F4 siparis tablosu 650-761 (16 x 7)
    public const int InSiparisTaban = 650;
    public const int SiparisBlokBoyu = 7;
    public const int SiparisAzami = 16;
    public const int InSiparisBoyu = SiparisBlokBoyu * SiparisAzami;
    public const int SiparisId = 0;
    public const int SiparisSkuDurum = 1;
    public const int SiparisAdimNeden = 2;
    public const int SiparisKm = 3;
    public const int SiparisUrun = 4;
    public const int SiparisKargoHasar = 5;
    public const int SiparisSureS = 6;

    // F4 urun tablosu 800-1199 (100 x 4)
    public const int InUrunTaban = 800;
    public const int UrunBlokBoyu = 4;
    public const int UrunAzami = 100;
    public const int InUrunBoyu = UrunBlokBoyu * UrunAzami;
    public const int UrunId = 0;
    public const int UrunSkuDurum = 1;
    public const int UrunDugum = 2;
    public const int UrunBayrakTutan = 3;

    // F4 is tablosu 1200-1584: sayi + 64 x 6 (dolu isler basta, sikistirilmis)
    public const int InIsTaban = 1200;
    public const int IsBlokBoyu = 6;
    public const int IsAzami = 64;
    public const int InIsBoyu = 1 + (IsBlokBoyu * IsAzami);
    public const int IsId = 0;
    public const int IsTurDurum = 1;
    public const int IsSahipOncelik = 2;  // alt bayt: ust 4 bit temel, alt 4 bit etkin oncelik
    public const int IsOncelikKayma = 4;
    public const int IsOncelikMaske = 0x0F;
    public const int IsSiparis = 3;
    public const int IsUrun = 4;
    public const int IsYasS = 5;

    // Holding register'lar (FC03 / FC06 / FC16)
    public const int HrTelemPeriodMs = 0;
    public const int HrLogLevel = 1;
    public const int HrRngSeed = 2;
    public const int HrSayisi = 4;
    public const int TelemPeriyotAsgari = 2;
    public const int TelemPeriyotAzami = 1000;
    public const int TelemPeriyotVarsayilan = 2;     // 500 Hz (dokuman 10 Hz der)

    // F4 siparis komutu: SKU, km, COMMAND tek FC16 ile yazilir (COMMAND hep 0 okunur)
    public const int HrOrderSku = 10;
    public const int HrOrderKm = 11;
    public const int HrCommand = 12;
    public const int HrSiparisSayisi = 3;
    public const int KmVarsayilan = 10;
    public const int KmAzami = 2000;
    public const int ArdaKargoKmAzami = 50;

    // F5 sistem komutu: SYS_COMMAND, ARG1, ARG2 tek FC16 ile (HR 20-22).
    // Sonuc guvenlik blogunda (GvSonSonuc, GvKomutSayaci).
    public const int HrSysKomut = 20;
    public const int HrSysArg1 = 21;
    public const int HrSysArg2 = 22;
    public const int HrSysSayisi = 3;

    // F5 LOG_RECORD (0x90) yuku ve kara kutu (log_kayit.h)
    public const int LogKayitBoyu = 32;
    public const int LogArgBoyu = 20;
    public const int LogCerceveKayit = 40;
    public const int LogYukBaslik = 2;
    public const byte LogBayrakReplay = 0x01;
    public const byte LogBayrakSon = 0x02;
    public const int BbKayit = 256;
    public const int ModSayisi = 4;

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

    // Dunya: uc bitisik depo (A/B/C); harita ayrintisi Harita.cs'de
    public const int DepoSayisi = 3;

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

    /// <summary>
    /// F4 urun tablosunun dort okumasi (4 x 100; istek basina en fazla 125).
    /// Ozet (48) ve siparisler (112) birer istekte; is tablosu once sayi + ilk
    /// 124 register, sonra yalnizca dolu islerin kalani (IsOkumalari). Toplam
    /// 2 Hz'de 7-10 istek.
    /// </summary>
    public static readonly (int Adres, int Adet)[] UrunOkumalari =
    [
        (InUrunTaban, InUrunBoyu / 4),
        (InUrunTaban + (InUrunBoyu / 4), InUrunBoyu / 4),
        (InUrunTaban + (2 * InUrunBoyu / 4), InUrunBoyu / 4),
        (InUrunTaban + (3 * InUrunBoyu / 4), InUrunBoyu / 4),
    ];

    /// <summary>
    /// 'adet' dolu isin tamamini okumak icin ilk istekten (InIsTaban, 125)
    /// SONRA gereken istekler; 20 ise kadar ek istek gerekmez.
    /// </summary>
    public static IEnumerable<(int Adres, int Adet)> IsOkumalari(int adet)
    {
        int gereken = 1 + (Math.Clamp(adet, 0, IsAzami) * IsBlokBoyu);
        for (int ofset = RegOkumaAzami; ofset < gereken; ofset += RegOkumaAzami)
        {
            yield return (InIsTaban + ofset, Math.Min(RegOkumaAzami, gereken - ofset));
        }
    }
}
