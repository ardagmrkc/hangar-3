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
    string? Hata);

/// <summary>
/// UDP 5001 (telemetri) ve 5002 (otobus aynasi) alicisi. Her port kendi
/// arka plan dongusunde dinlenir; UI ve testler Anlik() ile kilit altinda
/// kopyalanan goruntuyu okur. Kart HEARTBEAT'leri yayinla (192.168.10.255)
/// gonderir; Windows'ta bu paketler icin ag profili Ozel olmali ve guvenlik
/// duvarinda UDP 5001-5003'e izin verilmeli (README, F3).
/// </summary>
public sealed class UdpDinleyici : IDisposable
{
    public const double HzPenceresiMs = 2000;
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

    public UdpDinleyici(int telemetriPortu = Icd.UdpTelemetriPortu, int busPortu = Icd.UdpBusPortu,
                        IPAddress? adres = null)
    {
        this.telemetriPortu = telemetriPortu;
        this.busPortu = busPortu;
        this.adres = adres ?? IPAddress.Any;
    }

    /// <summary>Soketleri acar ve dinlemeye baslar. Port tutuluysa hata Anlik().Hata'da gorunur.</summary>
    public void Baslat()
    {
        foreach ((int port, bool telemetri) in new[] { (telemetriPortu, true), (busPortu, false) })
        {
            try
            {
                UdpClient u = new(new IPEndPoint(adres, port));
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
                Hata: hata);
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
            Isle(r.Buffer, telemetri);
        }
    }

    /// <summary>Bir UDP yukunu isler (testlerde dogrudan cagrilabilir).</summary>
    internal void Isle(byte[] veri, bool telemetriPortundan)
    {
        CerceveHatasi h = CerceveCozucu.Coz(veri, out Cerceve? c);
        double simdi = saat.Elapsed.TotalMilliseconds;
        lock (kilit)
        {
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
    }
}
