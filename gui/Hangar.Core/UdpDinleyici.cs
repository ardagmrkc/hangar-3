using System.Diagnostics;
using System.Net;
using System.Net.Sockets;

namespace Hangar.Core;

/// <summary>UdpDinleyici'nin anlik goruntusu (UI thread'i periyodik okur).</summary>
public sealed record UdpAnlik(
    IReadOnlyList<TelemetriKaydi> Robotlar,
    long TelemetriSayisi,
    long BusSayisi,
    long HeartbeatSayisi,
    long CrcHatasi,
    long DigerHata,
    long SiraBoslugu,
    double TelemetriHz,
    double SonTelemetriYasiMs,
    int CanliRobotSayisi,
    long EstopSayisi,
    string? Hata,
    string? BeklenenKaynak,
    long YabanciPaket,
    string? SonYabanciKaynak,
    double SonYabanciYasiMs,
    bool GmacDenetimi = false,
    bool GmacOturumu = false,
    long GmacHatasi = 0,
    long EtiketsizTelemetri = 0,
    long OturumBekleyenTelemetri = 0,
    double SonReddedilenYasiMs = double.PositiveInfinity);

/// <summary>
/// UDP 5001 (telemetri) ve 5002 (otobus aynasi) alicisi. Her port kendi
/// arka plan dongusunde dinlenir; UI ve testler Anlik() ile kilit altinda
/// kopyalanan goruntuyu okur. Kart HEARTBEAT'leri yayinla (192.168.10.255)
/// gonderir; Windows'ta bu paketler icin ag profili Ozel olmali ve guvenlik
/// duvarinda UDP 5001-5003'e izin verilmeli (README, F3).
/// KaynakSec ile bir adres secilirse yalnizca o adresten gelen paketler
/// islenir; digerleri sayilip atilir. Boylece ayni PC'de calisan bir
/// modbus_sim'in (127.0.0.1'e yollar) robotlari kartinkilere karismaz.
/// F7: dogrulayici verilirse telemetri yalnizca GMAC etiketi tutarsa
/// gosterilir; tutmayan (GmacHatasi), etiketsiz ve oturum anahtari gelmeden
/// alinan cerceveler sayilip atilir (dokuman deney 12). Dogrulayicisiz
/// kullanim yalnizca cerceve / port testleri icindir.
/// </summary>
public sealed class UdpDinleyici : IDisposable
{
    public const double HzPenceresiMs = 2000;
    /// <summary>Soket alim tamponu: 500 Hz telemetride (446 B) ~2 s'lik paket; GC
    /// ya da UI duraklamasinda paket dusmesin.</summary>
    public const int AlimTamponu = 1 << 20;
    public const double CanliHbMs = 1000;

    private readonly IPAddress adres;
    private readonly int telemetriPortu;
    private readonly int busPortu;
    private readonly Lock kilit = new();
    private readonly Stopwatch saat = Stopwatch.StartNew();
    private readonly Queue<double> telemetriZamanlari = new();
    private readonly Dictionary<byte, double> sonHeartbeat = [];
    private readonly CancellationTokenSource iptal = new();
    private readonly List<UdpClient> soketler = [];
    private readonly List<Task> donguler = [];

    private TelemetriKaydi[] robotlar = [];
    private long telemetriSayisi;
    private long busSayisi;
    private long heartbeatSayisi;
    private long crcHatasi;
    private long digerHata;
    private long siraBoslugu;
    private long estopSayisi;
    private int sonSira = -1;
    private double sonTelemetri = double.NaN;
    private string? hata;
    private IPAddress? kaynak;
    private long yabanciPaket;
    private IPAddress? sonYabanci;
    private double sonYabanciZamani = double.NaN;
    private readonly TelemetriDogrulayici? dogrulayici;
    private long gmacHatasi;
    private long etiketsiz;
    private long oturumBekleyen;
    private double sonReddedilen = double.NaN;

    public UdpDinleyici(int telemetriPortu = Icd.UdpTelemetriPortu, int busPortu = Icd.UdpBusPortu,
                        IPAddress? adres = null, TelemetriDogrulayici? dogrulayici = null)
    {
        this.telemetriPortu = telemetriPortu;
        this.busPortu = busPortu;
        this.adres = adres ?? IPAddress.Any;
        this.dogrulayici = dogrulayici;
    }

    /// <summary>F7: ModbusWorker'in telemetri oturumu (anahtar ve sayac ipucu).</summary>
    public void OturumAyarla(TelemetriOturumu? o)
    {
        lock (kilit)
        {
            dogrulayici?.OturumAyarla(o);
        }
    }

    /// <summary>Soketleri acar ve dinlemeye baslar. Port tutuluysa hata Anlik().Hata'da gorunur.</summary>
    public void Baslat()
    {
        foreach ((int port, bool telemetri) in new[] { (telemetriPortu, true), (busPortu, false) })
        {
            try
            {
                UdpClient u = new(new IPEndPoint(adres, port));
                u.Client.ReceiveBufferSize = AlimTamponu;
                soketler.Add(u);
                donguler.Add(Task.Run(() => DinleAsync(u, telemetri, iptal.Token)));
            }
            catch (SocketException h)
            {
                lock (kilit)
                {
                    string satir = $"UDP {port} açılamadı: {h.Message}";
                    hata = (hata is null) ? satir : (hata + "\n" + satir);
                }
            }
        }
    }

    /// <summary>
    /// Yalnizca bu adresten gelen paketleri kabul et (null: hepsi). Adres
    /// degisince robot listesi, sira takibi ve canli robotlar sifirlanir
    /// (eski kaynagin robotlari ekranda kalmasin).
    /// </summary>
    public void KaynakSec(IPAddress? yeni)
    {
        IPAddress? n = Normal(yeni);
        lock (kilit)
        {
            if (Equals(n, kaynak))
            {
                return;
            }
            kaynak = n;
            robotlar = [];
            sonSira = -1;
            sonTelemetri = double.NaN;
            telemetriZamanlari.Clear();
            sonHeartbeat.Clear();
            yabanciPaket = 0;
            sonYabanci = null;
            sonYabanciZamani = double.NaN;
            dogrulayici?.Sifirla();
            gmacHatasi = 0;
            etiketsiz = 0;
            oturumBekleyen = 0;
            sonReddedilen = double.NaN;
        }
    }

    private static IPAddress? Normal(IPAddress? a) =>
        (a is not null) && a.IsIPv4MappedToIPv6 ? a.MapToIPv4() : a;

    /// <summary>Son telemetrinin robot kayitlari (harita her karede okur; Anlik'tan hafif).</summary>
    public IReadOnlyList<TelemetriKaydi> TelemetriRobotlari()
    {
        lock (kilit)
        {
            return robotlar;
        }
    }

    public UdpAnlik Anlik()
    {
        lock (kilit)
        {
            double simdi = saat.Elapsed.TotalMilliseconds;
            while ((telemetriZamanlari.Count > 0) && (simdi - telemetriZamanlari.Peek() > HzPenceresiMs))
            {
                telemetriZamanlari.Dequeue();
            }
            double hz = 0;
            if (telemetriZamanlari.Count >= 2)
            {
                double ilk = telemetriZamanlari.Peek();
                double son = sonTelemetri;          // kuyruga en son giren
                hz = (son > ilk) ? (telemetriZamanlari.Count - 1) * 1000.0 / (son - ilk) : 0;
            }
            int canli = sonHeartbeat.Values.Count(t => simdi - t <= CanliHbMs);
            return new UdpAnlik(
                Robotlar: robotlar,
                TelemetriSayisi: telemetriSayisi,
                BusSayisi: busSayisi,
                HeartbeatSayisi: heartbeatSayisi,
                CrcHatasi: crcHatasi,
                DigerHata: digerHata,
                SiraBoslugu: siraBoslugu,
                TelemetriHz: hz,
                SonTelemetriYasiMs: double.IsNaN(sonTelemetri) ? double.PositiveInfinity : simdi - sonTelemetri,
                CanliRobotSayisi: canli,
                EstopSayisi: estopSayisi,
                Hata: hata,
                BeklenenKaynak: kaynak?.ToString(),
                YabanciPaket: yabanciPaket,
                SonYabanciKaynak: sonYabanci?.ToString(),
                SonYabanciYasiMs: double.IsNaN(sonYabanciZamani) ? double.PositiveInfinity : simdi - sonYabanciZamani,
                GmacDenetimi: dogrulayici is not null,
                GmacOturumu: dogrulayici?.OturumVar ?? false,
                GmacHatasi: gmacHatasi,
                EtiketsizTelemetri: etiketsiz,
                OturumBekleyenTelemetri: oturumBekleyen,
                SonReddedilenYasiMs: double.IsNaN(sonReddedilen) ? double.PositiveInfinity : simdi - sonReddedilen);
        }
    }

    private async Task DinleAsync(UdpClient u, bool telemetri, CancellationToken ct)
    {
        while (!ct.IsCancellationRequested)
        {
            UdpReceiveResult r;
            try
            {
                r = await u.ReceiveAsync(ct).ConfigureAwait(false);
            }
            catch (OperationCanceledException)
            {
                break;
            }
            catch (ObjectDisposedException)
            {
                break;
            }
            catch (SocketException)
            {
                // Windows: onceki gonderimin ICMP port unreachable'i (WSAECONNRESET); devam.
                continue;
            }
            Isle(r.Buffer, telemetri, r.RemoteEndPoint.Address);
        }
    }

    /// <summary>
    /// Bir UDP yukunu isler (testlerde dogrudan cagrilabilir). Gonderen
    /// verilmezse kaynak denetimi yapilmaz.
    /// </summary>
    internal void Isle(byte[] veri, bool telemetriPortundan, IPAddress? gonderen = null)
    {
        CerceveHatasi h = CerceveCozucu.Coz(veri, out Cerceve? c);
        double simdi = saat.Elapsed.TotalMilliseconds;
        IPAddress? g = Normal(gonderen);
        lock (kilit)
        {
            if ((kaynak is not null) && (g is not null) && !kaynak.Equals(g))
            {
                yabanciPaket++;
                sonYabanci = g;
                sonYabanciZamani = simdi;
                return;
            }
            if (h == CerceveHatasi.Crc)
            {
                crcHatasi++;
                return;
            }
            if (c is null)
            {
                digerHata++;
                return;
            }

            if (telemetriPortundan && (c.Tip == MesajTipi.Telemetry))
            {
                TelemetriDogrulama d = dogrulayici?.Dogrula(veri, c.Bayraklar, c.Sira) ?? TelemetriDogrulama.Tamam;
                if (d != TelemetriDogrulama.Tamam)
                {
                    sonReddedilen = simdi;
                    switch (d)
                    {
                        case TelemetriDogrulama.Etiket:
                            gmacHatasi++;
                            break;
                        case TelemetriDogrulama.Etiketsiz:
                            etiketsiz++;
                            break;
                        default:
                            oturumBekleyen++;
                            break;
                    }
                    return;
                }
                telemetriSayisi++;
                if ((sonSira >= 0) && (c.Sira != ((sonSira + 1) & 0xFFFF)))
                {
                    siraBoslugu += (c.Sira - sonSira - 1) & 0xFFFF;
                }
                sonSira = c.Sira;
                sonTelemetri = simdi;
                telemetriZamanlari.Enqueue(simdi);
                robotlar = TelemetriCozucu.Coz(c.Yuk);
            }
            else if (!telemetriPortundan)
            {
                busSayisi++;
                if (c.Tip == MesajTipi.Heartbeat)
                {
                    heartbeatSayisi++;
                    sonHeartbeat[c.Kaynak] = simdi;
                }
                else if (c.Tip == MesajTipi.Estop)
                {
                    estopSayisi++;
                }
            }
            else
            {
                digerHata++;
            }
        }
    }

    public void Dispose()
    {
        iptal.Cancel();
        foreach (UdpClient u in soketler)
        {
            u.Dispose();
        }
        try
        {
            Task.WaitAll([.. donguler], TimeSpan.FromSeconds(2));
        }
        catch (AggregateException)
        {
            // kapanirken gelen hatalar onemsiz
        }
        iptal.Dispose();
        dogrulayici?.Dispose();
    }
}
