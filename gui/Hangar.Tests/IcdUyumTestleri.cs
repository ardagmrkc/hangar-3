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
        ["REG_COIL_AUTO_RESTOCK"] = Icd.CoilAutoRestock,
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
        ["REG_IN_TIMING_TABLE"] = Icd.InTimingTable,
        ["REG_IN_TIMING_TABLE_BOYU"] = Icd.InTimingTableBoyu,
        // F8 zamanlama tablosu
        ["REG_ZT_SATIR_BOYU"] = Icd.ZtSatirBoyu,
        ["REG_ZT_C_MAX"] = Icd.ZtCMax,
        ["REG_ZT_R_MAX"] = Icd.ZtRMax,
        ["REG_ZT_KACIRMA"] = Icd.ZtKacirma,
        ["REG_ZT_ASIM"] = Icd.ZtAsim,
        ["REG_ZT_IS_SAYISI"] = Icd.ZtIsSayisi,
        ["REG_ZT_YIGIN"] = Icd.ZtYigin,
        ["REG_ZT_SURE_S"] = Icd.ZtSureS,
        ["REG_ZT_CPU_MAX"] = Icd.ZtCpuMax,
        ["REG_ZT_SIFIRLAMA"] = Icd.ZtSifirlama,
        ["REG_ZT_SOGUK"] = Icd.ZtSoguk,
        ["REG_ZT_BFS_MAX"] = Icd.ZtBfsMax,
        ["REG_ZT_IS_BFS_MAX"] = Icd.ZtIsBfsMax,
        ["REG_ZT_BFS_CAGRI"] = Icd.ZtBfsCagri,
        ["REG_ZT_PLAN_SUNULAN"] = Icd.ZtPlanSunulan,
        ["REG_ZT_PLAN_BEKLEME_MAX"] = Icd.ZtPlanBeklemeMax,
        ["REG_ZT_PLAN_BIRIKME_MAX"] = Icd.ZtPlanBirikmeMax,
        ["REG_ZT_PLAN_BAYAT"] = Icd.ZtPlanBayat,
        ["REG_ZT_PLAN_YOLSUZ"] = Icd.ZtPlanYolsuz,
        ["REG_ZT_PLAN_GEC"] = Icd.ZtPlanGec,
        ["REG_ZT_PLAN_PARAM"] = Icd.ZtPlanParam,
        ["WCET_SINIF_SAYISI"] = Icd.WcetSinifSayisi,
        ["WCET_SLOT_ROBOT0"] = 8,
        ["YIGIN_SAFETY"] = ZamanlamaSiniflari.Tablo[0].YiginKelime,
        ["YIGIN_IP"] = ZamanlamaSiniflari.Tablo[2].YiginKelime,
        ["YIGIN_MODBUS"] = ZamanlamaSiniflari.Tablo[4].YiginKelime,
        ["YIGIN_BUSROUTER"] = ZamanlamaSiniflari.Tablo[5].YiginKelime,
        ["YIGIN_NETTX"] = ZamanlamaSiniflari.Tablo[6].YiginKelime,
        ["YIGIN_DISPATCHER"] = ZamanlamaSiniflari.Tablo[7].YiginKelime,
        ["YIGIN_ROBOT"] = ZamanlamaSiniflari.Tablo[8].YiginKelime,
        ["YIGIN_WDGMGR"] = ZamanlamaSiniflari.Tablo[9].YiginKelime,
        ["YIGIN_LOGGER"] = ZamanlamaSiniflari.Tablo[10].YiginKelime,
        ["YIGIN_MONITOR"] = ZamanlamaSiniflari.Tablo[11].YiginKelime,
        ["YIGIN_PLANLAYICI"] = ZamanlamaSiniflari.Tablo[12].YiginKelime,
        ["REG_IN_SECURE_RESP"] = Icd.InSecureResp,
        ["REG_IN_SECURE_RESP_BOYU"] = Icd.InSecureRespBoyu,
        // F7: guvenli posta kutusu
        ["REG_IN_SECURE_STAT"] = Icd.InSecureStat,
        ["REG_IN_SECURE_STAT_BOYU"] = Icd.InSecureStatBoyu,
        ["REG_HR_SECURE_REQ"] = Icd.HrSecureReq,
        ["REG_HR_SECURE_REQ_BOYU"] = Icd.HrSecureReqBoyu,
        ["REG_GS_SON_SAYAC"] = Icd.GsSonSayac,
        ["REG_GS_KABUL"] = Icd.GsKabul,
        ["REG_GS_ETIKET_HATASI"] = Icd.GsEtiketHatasi,
        ["REG_GS_REPLAY"] = Icd.GsReplay,
        ["REG_GS_BICIM"] = Icd.GsBicim,
        ["REG_GS_SON_SONUC"] = Icd.GsSonSonuc,
        ["REG_GS_SON_TIP"] = Icd.GsSonTip,
        ["REG_GS_TLM_SAYAC"] = Icd.GsTlmSayac,
        ["REG_GS_ARKA_UC"] = Icd.GsArkaUc,
        // F6: ariza devri blogu
        ["REG_IN_DEVIR_TABAN"] = Icd.InDevirTaban,
        ["REG_IN_DEVIR_BOYU"] = Icd.InDevirBoyu,
        ["REG_DV_ROBOT_ARIZA"] = Icd.DvRobotAriza,
        ["REG_DV_KIRA_DOLDU"] = Icd.DvKiraDoldu,
        ["REG_DV_DEVIR"] = Icd.DvDevir,
        ["REG_DV_KURTARMA"] = Icd.DvKurtarma,
        ["REG_DV_DEVIR_TAMAM"] = Icd.DvDevirTamam,
        ["REG_DV_DEVIR_BASARISIZ"] = Icd.DvDevirBasarisiz,
        ["REG_DV_ROBOT_DONEN"] = Icd.DvRobotDonen,
        ["REG_DV_SON_DEVIR_MS"] = Icd.DvSonDevirMs,
        ["REG_DV_EN_UZUN_DEVIR_MS"] = Icd.DvEnUzunDevirMs,
        ["REG_DV_ARIZALI_MASKE"] = Icd.DvArizaliMaske,
        ["REG_DV_STALE"] = Icd.DvStale,
        ["REG_DV_ARIZA_IZINLI"] = Icd.DvArizaIzinli,
        ["REG_DV_KENDI_TOPARLAMA"] = Icd.DvKendiToparlama,
        ["REG_DV_SERVIS_USTLENME"] = Icd.DvServisUstlenme,
        ["REG_DV_SERVIS_ONARIM"] = Icd.DvServisOnarim,
        ["REG_DV_EN_UZUN_SERVIS_DS"] = Icd.DvEnUzunServisDs,
        ["HNG_ARIZA_KALICI"] = Icd.ArizaKalici,
        ["HNG_SERVIS_ROBOT_SAYISI"] = Icd.ServisRobotSayisi,
        ["REG_DV_ROBOT"] = Icd.DvRobot,
        // F5: fault kaydi, guvenlik blogu, sistem komutu, log
        ["FREG_TIP"] = Icd.FregTip,
        ["FREG_ARDISIK"] = Icd.FregArdisik,
        ["FREG_PC"] = Icd.FregPc,
        ["FREG_LR"] = Icd.FregLr,
        ["FREG_CFSR"] = Icd.FregCfsr,
        ["FREG_HFSR"] = Icd.FregHfsr,
        ["FREG_MMFAR"] = Icd.FregMmfar,
        ["FREG_BFAR"] = Icd.FregBfar,
        ["FREG_WDG_MASKE"] = Icd.FregWdgMaske,
        ["FREG_TICK"] = Icd.FregTick,
        ["FREG_SATIR"] = Icd.FregSatir,
        ["FREG_GOREV"] = Icd.FregGorev,
        ["FREG_XPSR"] = Icd.FregXpsr,
        ["FREG_EXC_RETURN"] = Icd.FregExcReturn,
        ["FREG_BOYU"] = Icd.InFaultRecordBoyu,
        ["FAULT_GOREV_ADI"] = Icd.FaultGorevAdi,
        ["REG_IN_GUVENLIK_TABAN"] = Icd.InGuvenlikTaban,
        ["REG_IN_GUVENLIK_BOYU"] = Icd.InGuvenlikBoyu,
        ["REG_GV_SON_KOMUT"] = Icd.GvSonKomut,
        ["REG_GV_SON_SONUC"] = Icd.GvSonSonuc,
        ["REG_GV_KOMUT_SAYACI"] = Icd.GvKomutSayaci,
        ["REG_GV_CAPS_RED"] = Icd.GvCapsRed,
        ["REG_GV_ESTOP_KAYNAK"] = Icd.GvEstopKaynak,
        ["REG_GV_ESTOP_SAYISI"] = Icd.GvEstopSayisi,
        ["REG_GV_ARDISIK"] = Icd.GvArdisik,
        ["REG_GV_GUVENLI_MOD"] = Icd.GvGuvenliMod,
        ["REG_GV_KORUNAN_KAYIT"] = Icd.GvKorunanKayit,
        ["REG_GV_LOG_SEQ"] = Icd.GvLogSeq,
        ["REG_GV_LOG_KAYIT"] = Icd.GvLogKayit,
        ["REG_GV_LOG_DROPS"] = Icd.GvLogDrops,
        ["REG_GV_LOG_CERCEVE"] = Icd.GvLogCerceve,
        ["REG_GV_ENJEKSIYON"] = Icd.GvEnjeksiyon,
        ["REG_GV_CAPS_OVERRIDE"] = Icd.GvCapsOverride,
        ["REG_HR_SYS_KOMUT"] = Icd.HrSysKomut,
        ["REG_HR_SYS_ARG1"] = Icd.HrSysArg1,
        ["REG_HR_SYS_ARG2"] = Icd.HrSysArg2,
        ["REG_HR_SYS_SAYISI"] = Icd.HrSysSayisi,
        ["LOG_ARG_BOYU"] = Icd.LogArgBoyu,
        ["LOG_CERCEVE_KAYIT"] = Icd.LogCerceveKayit,
        ["LOG_YUK_BASLIK"] = Icd.LogYukBaslik,
        ["LOG_BAYRAK_REPLAY"] = Icd.LogBayrakReplay,
        ["LOG_BAYRAK_SON"] = Icd.LogBayrakSon,
        ["BB_KAYIT"] = Icd.BbKayit,
        ["MOD_SAYISI"] = Icd.ModSayisi,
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
        ["REG_ROBOT_URUN"] = Icd.RobotUrun,
        ["REG_ROBOT_HEDEF"] = Icd.RobotHedef,
        ["REG_HR_TELEM_PERIOD_MS"] = Icd.HrTelemPeriodMs,
        ["REG_HR_LOG_LEVEL"] = Icd.HrLogLevel,
        ["REG_HR_RNG_SEED"] = Icd.HrRngSeed,
        ["REG_HR_SAYISI"] = Icd.HrSayisi,
        ["REG_TELEM_PERIYOT_ASGARI"] = Icd.TelemPeriyotAsgari,
        ["REG_TELEM_PERIYOT_AZAMI"] = Icd.TelemPeriyotAzami,
        ["REG_TELEM_PERIYOT_VARSAYILAN"] = Icd.TelemPeriyotVarsayilan,
        // F4: siparis komutu, Dispatcher ozeti, siparis / urun / is tablolari
        ["REG_HR_ORDER_SKU"] = Icd.HrOrderSku,
        ["REG_HR_ORDER_KM"] = Icd.HrOrderKm,
        ["REG_HR_COMMAND"] = Icd.HrCommand,
        ["REG_HR_SIPARIS_SAYISI"] = Icd.HrSiparisSayisi,
        ["REG_KM_VARSAYILAN"] = Icd.KmVarsayilan,
        ["DSP_KM_AZAMI"] = Icd.KmAzami,
        ["ENV_ARDA_KM_AZAMI"] = Icd.ArdaKargoKmAzami,
        ["REG_IN_DSP_TABAN"] = Icd.InDspTaban,
        ["REG_IN_DSP_BOYU"] = Icd.InDspBoyu,
        ["REG_DSP_SIP_ALINAN"] = Icd.DspSipAlinan,
        ["REG_DSP_SIP_TESLIM"] = Icd.DspSipTeslim,
        ["REG_DSP_SIP_BASARISIZ"] = Icd.DspSipBasarisiz,
        ["REG_DSP_SIP_RED"] = Icd.DspSipRed,
        ["REG_DSP_TESLIM_ARDA"] = Icd.DspTeslimArda,
        ["REG_DSP_TESLIM_BASKA"] = Icd.DspTeslimBaska,
        ["REG_DSP_AKTIF_SIPARIS"] = Icd.DspAktifSiparis,
        ["REG_DSP_ATAMA"] = Icd.DspAtama,
        ["REG_DSP_TEKRAR"] = Icd.DspTekrar,
        ["REG_DSP_GONDERIM_DUSEN"] = Icd.DspGonderimDusen,
        ["REG_DSP_ALARM"] = Icd.DspAlarm,
        ["REG_DSP_GIRIS_KOMUT"] = Icd.DspGirisKomut,
        ["REG_DSP_GIRIS_OTO"] = Icd.DspGirisOto,
        ["REG_DSP_EN_UZUN_BEKLEME_S"] = Icd.DspEnUzunBeklemeS,
        ["REG_DSP_KOMUT_SAYACI"] = Icd.DspKomutSayaci,
        ["REG_DSP_SON_SIPARIS"] = Icd.DspSonSiparis,
        ["REG_DSP_SON_SONUC"] = Icd.DspSonSonuc,
        ["REG_DSP_OTOMATIK_STOK"] = Icd.DspOtomatikStok,
        ["REG_DSP_KOMUT_DUSEN"] = Icd.DspKomutDusen,
        ["REG_DSP_RAMPA_BOS"] = Icd.DspRampaBos,
        ["REG_DSP_SARJ_BOS_A"] = Icd.DspSarjBosA,
        ["REG_DSP_URUN_AKTIF"] = Icd.DspUrunAktif,
        ["REG_DSP_URUN_RAFTA"] = Icd.DspUrunRafta,
        ["REG_DSP_URUN_TASINAN"] = Icd.DspUrunTasinan,
        ["REG_DSP_URUN_KONTROLDE"] = Icd.DspUrunKontrolde,
        ["REG_DSP_URUN_RAMPADA"] = Icd.DspUrunRampada,
        ["REG_DSP_URUN_GIRISTE"] = Icd.DspUrunGiriste,
        ["REG_DSP_K_DOLU"] = Icd.DspKDolu,
        ["REG_DSP_ENV_TUTARLI"] = Icd.DspEnvTutarli,
        ["REG_DSP_URUN_GELEN"] = Icd.DspUrunGelen,
        ["REG_DSP_URUN_IADE"] = Icd.DspUrunIade,
        ["REG_DSP_BOZUK_BILDIRIM"] = Icd.DspBozukBildirim,
        ["REG_DSP_KILIT_ZAMAN_ASIMI"] = Icd.DspKilitZamanAsimi,
        ["REG_DSP_KILIT_SIRA_IHLALI"] = Icd.DspKilitSiraIhlali,
        ["REG_DSP_KAYNAK_RED"] = Icd.DspKaynakRed,
        ["REG_DSP_FENCING_RED"] = Icd.DspFencingRed,
        ["REG_DSP_REZ_ENGELLENEN"] = Icd.DspRezEngellenen,
        ["REG_DSP_ASKIYA"] = Icd.DspAskiya,
        ["REG_DSP_STOK"] = Icd.DspStok,
        ["REG_DSP_YASLANMA"] = Icd.DspYaslanma,
        ["REG_DSP_EN_UZUN_HAZMAT_S"] = Icd.DspEnUzunHazmatS,
        ["REG_IN_SIPARIS_TABAN"] = Icd.InSiparisTaban,
        ["REG_SIPARIS_BLOK_BOYU"] = Icd.SiparisBlokBoyu,
        ["SIP_AZAMI"] = Icd.SiparisAzami,
        ["REG_SIPARIS_ID"] = Icd.SiparisId,
        ["REG_SIPARIS_SKU_DURUM"] = Icd.SiparisSkuDurum,
        ["REG_SIPARIS_ADIM_NEDEN"] = Icd.SiparisAdimNeden,
        ["REG_SIPARIS_KM"] = Icd.SiparisKm,
        ["REG_SIPARIS_URUN"] = Icd.SiparisUrun,
        ["REG_SIPARIS_KARGO_HASAR"] = Icd.SiparisKargoHasar,
        ["REG_SIPARIS_SURE_S"] = Icd.SiparisSureS,
        ["REG_IN_URUN_TABAN"] = Icd.InUrunTaban,
        ["REG_URUN_BLOK_BOYU"] = Icd.UrunBlokBoyu,
        ["ENV_URUN_AZAMI"] = Icd.UrunAzami,
        ["REG_URUN_ID"] = Icd.UrunId,
        ["REG_URUN_SKU_DURUM"] = Icd.UrunSkuDurum,
        ["REG_URUN_DUGUM"] = Icd.UrunDugum,
        ["REG_URUN_BAYRAK_TUTAN"] = Icd.UrunBayrakTutan,
        ["REG_IN_IS_TABAN"] = Icd.InIsTaban,
        ["REG_IS_BLOK_BOYU"] = Icd.IsBlokBoyu,
        ["IS_AZAMI"] = Icd.IsAzami,
        ["REG_IS_ID"] = Icd.IsId,
        ["REG_IS_TUR_DURUM"] = Icd.IsTurDurum,
        ["REG_IS_SAHIP_ONCELIK"] = Icd.IsSahipOncelik,
        ["REG_IS_ONCELIK_KAYMA"] = Icd.IsOncelikKayma,
        ["REG_IS_ONCELIK_MASKE"] = Icd.IsOncelikMaske,
        ["REG_IS_SIPARIS"] = Icd.IsSiparis,
        ["REG_IS_URUN"] = Icd.IsUrun,
        ["REG_IS_YAS_S"] = Icd.IsYasS,
        ["ENV_SKU_SAYISI"] = Skular.Sayi,
        ["ENV_AGIR_KG"] = Skular.AgirKg,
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
        ["HNG_DEPO_SAYISI"] = Icd.DepoSayisi,
        // F4 haritasi (harita.h); metnin kendisi HaritaTestleri'nde
        ["HRT_HUCRE_MM"] = Harita.HucreMm,
        ["HRT_DEPO_KENAR"] = Harita.DepoKenar,
        ["HRT_SUTUN"] = Harita.Sutun,
        ["HRT_SATIR"] = Harita.Satir,
        ["HRT_GSUTUN"] = Harita.GSutun,
        ["HRT_GSATIR"] = Harita.GSatir,
        ["HRT_YOK"] = Harita.Yok,
        ["HRT_GECIT_AB_SAYISI"] = Harita.GecitAB.Length,
        ["HRT_GECIT_BC_SAYISI"] = Harita.GecitBC.Length,
        ["HRT_DIS"] = (long)HucreTuru.Dis,
        ["HRT_KORIDOR"] = (long)HucreTuru.Koridor,
        ["HRT_RAF"] = (long)HucreTuru.Raf,
        ["HRT_SARJ"] = (long)HucreTuru.Sarj,
        ["HRT_PARK"] = (long)HucreTuru.Park,
        ["HRT_KONTROL"] = (long)HucreTuru.Kontrol,
        ["HRT_IADE"] = (long)HucreTuru.Iade,
        ["HRT_RAMPA"] = (long)HucreTuru.Rampa,
        ["HRT_GIRIS"] = (long)HucreTuru.Giris,
        ["HRT_TESLIM"] = (long)HucreTuru.Teslim,
        ["HRT_BLOK"] = (long)HucreTuru.Blok,
    };

    /// <summary>
    /// C enum onekleri ile C# enum'lari: HNG_ROBOT_GEZGIN = RobotTipi.Gezgin ...
    /// Haric: tam ad, ya da '_' ile bitiyorsa o onekle baslayan her ad.
    /// </summary>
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
        // F4
        ("SIP_", typeof(SiparisDurumu), ["SIP_ADIM_", "SIP_NEDEN_", "SIP_AZAMI"]),
        ("SIP_ADIM_", typeof(SiparisAdimi), []),
        ("SIP_NEDEN_", typeof(SiparisNedeni), []),
        ("URUN_", typeof(UrunDurumu), []),
        ("ENV_B_", typeof(UrunBayragi), ["ENV_B_BOZUK"]),
        ("IS_", typeof(IsDurumu), ["IS_TUR_", "IS_ONC_", "IS_SONUC_", "IS_YAZ_", "IS_YOK_ROBOT", "IS_AZAMI"]),
        ("IS_SONUC_", typeof(IsSonucu), []),
        ("IS_TUR_", typeof(IsTuru), []),
        ("IS_ONC_", typeof(IsOnceligi), []),
        ("KARGO_", typeof(Kargo), []),
        ("DSP_KOMUT_", typeof(SiparisKomutu), []),
        ("DSP_SONUC_", typeof(KomutSonucu), []),
        // F5
        ("FAULT_", typeof(FaultTipi), ["FAULT_TIP_SAYISI", "FAULT_GOREV_ADI"]),
        ("SYS_KOMUT_", typeof(SistemKomutTuru), ["SYS_KOMUT_SAYISI"]),
        ("SYS_SONUC_", typeof(SistemSonucu), []),
        ("ENJ_", typeof(EnjeksiyonTuru), ["ENJ_SAYISI", "ENJ_HEDEF_"]),
        ("ESTOP_SRC_", typeof(EstopKaynagi), []),
        ("LOG_SRC_", typeof(LogKaynagi), []),
        ("EVT_", typeof(OlayKodu), []),
        // F6
        ("HNG_ARIZA_", typeof(ArizaKodu), ["HNG_ARIZA_SAYISI", "HNG_ARIZA_KALICI"]),
        ("DSP_TESPIT_", typeof(ArizaTespiti), []),
        ("HNG_SERVIS_", typeof(ServisIslemi), ["HNG_SERVIS_ROBOT_SAYISI"]),
        ("HNG_ONARIM_", typeof(Onaran), []),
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
            "firmware/App/fleet/harita.h",
            "firmware/App/dispatch/dispatcher.h",
            "firmware/App/dispatch/envanter.h",
            "firmware/App/dispatch/is_tablosu.h",
            "firmware/App/diag/fault_kayit.h",
            "firmware/App/diag/log_kayit.h",
            "firmware/App/diag/enjeksiyon.h",
            "firmware/App/safety/modlar.h",
            "firmware/App/diag/wcet_cekirdek.h",
            "firmware/Core/Inc/gorev_tablosu.h",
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
            List<string> cAdlari = [.. cTanimlari.Keys.Where(k => k.StartsWith(onek, StringComparison.Ordinal) && !Haric(k, haric))];
            // "Yok" C'de karsiligi yoksa (HNG_CAP_ gibi) sayilmaz.
            bool cdeYokVar = cAdlari.Contains(onek + "YOK");
            string[] csAdlari = [.. Enum.GetNames(tur).Where(n => cdeYokVar || (n != "Yok"))];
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

    [Test]
    public void WDG_slot_adlari_wdg_c_ile_ayni()
    {
        string c = File.ReadAllText(Path.Combine(DepoKoku.Bul(), "firmware/App/diag/wdg.c"));
        int bas = c.IndexOf("\"Safety\"", StringComparison.Ordinal);
        Assert.That(bas, Is.GreaterThan(0), "wdg.c ad tablosu");
        string[] adlar = [.. AdDeseni().Matches(c[bas..]).Select(m => m.Groups[1].Value).Take(TaniAdlari.WdgSlotlari.Length)];
        Assert.That(adlar, Is.EqualTo(TaniAdlari.WdgSlotlari));
    }

    [GeneratedRegex("\"([A-Za-z0-9]+)\"")]
    private static partial Regex AdDeseni();

    private static bool Haric(string ad, string[] haric) =>
        haric.Any(h => h.EndsWith('_') ? ad.StartsWith(h, StringComparison.Ordinal) : ad == h);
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
