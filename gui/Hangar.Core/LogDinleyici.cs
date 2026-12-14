using System.Diagnostics;
using System.Net;
using System.Net.Sockets;

namespace Hangar.Core;

/// <summary>Alinan bir log kaydi. OncekiKayip: bu kayittan once kaybolan kayit sayisi (SEQ boslugu).</summary>
public sealed record LogSatiri(LogKaydi Kayit, DateTime Alinma, int OncekiKayip, bool Replay)
{
    public string Aciklama { get; } = LogBicim.Aciklama(Kayit);
}

/// <summary>LogDinleyici'nin anlik goruntusu.</summary>
public sealed record LogAnlik(
    IReadOnlyList<LogSatiri> Canli,
    IReadOnlyList<LogSatiri> KaraKutu,
    long Surum,
    long CerceveSayisi,
    long KayitSayisi,
    long KayipKayit,
    long BoslukSayisi,
    string? SonBosluk,
    long CrcHatasi,
    long KayitCrcHatasi,
    long DigerHata,
    long OturumYenilenmesi,
    bool DokumSuruyor,
    bool DokumTamam,
    double SonCerceveYasiMs,
    string? Hata,
    string? VeritabaniYolu,
    long VeritabaniKayit,
    string? VeritabaniHatasi,
    long YabanciPaket);

/// <summary>
/// UDP 5003 (LOG_RECORD, 0x90) alicisi. Kart 100 ms'de bir, 40 kayitta bir
/// cerceve yollar. Canli kayitlarin SEQ'i ardisiktir; bosluk = kayip kayit
/// (kartta LogQueue doldu: LOG_DROPS, ya da UDP paketi kayboldu). SEQ geri
/// giderse (fark 32768'den buyukse) kart yeniden baslamistir, bosluk sayilmaz.
/// REPLAY bayrakli cerceveler kara kutu dokumudur (BLACKBOX_DUMP); SON
/// bayragi dokumun bittigini soyler. Kayitlar istenirse SQLite'a da yazilir.
/// </summary>
public sealed class LogDinleyici : IDisposable
{
    public const int CanliAzami = 5000;
    public const int KaraKutuAzami = 2 * Icd.BbKayit;

    private readonly IPAddress adres;
    private readonly int port;
    private readonly Lock kilit = new();
    private readonly Lock vtKilidi = new();
    private readonly Stopwatch saat = Stopwatch.StartNew();
    private readonly CancellationTokenSource iptal = new();
    private readonly LinkedList<LogSatiri> canli = new();
    private readonly List<LogSatiri> karaKutu = [];
    private UdpClient? soket;
    private Task? dongu;

    private long surum;
    private long cerceveSayisi;
    private long kayitSayisi;
    private long kayipKayit;
    private long boslukSayisi;
    private string? sonBosluk;
    private long crcHatasi;
    private long kayitCrcHatasi;
    private long digerHata;
    private long oturumYenilenmesi;
    private int sonSeq = -1;
    private bool dokumSuruyor;
    private bool dokumTamam;
    private double sonCerceve = double.NaN;
    private string? hata;
    private IPAddress? kaynak;
    private long yabanciPaket;

    private LogVeritabani? vt;
    private string? vtHatasi;

    public LogDinleyici(int port = Icd.UdpLogPortu, IPAddress? adres = null)
    {
        this.port = port;
        this.adres = adres ?? IPAddress.Any;
    }

    public void Baslat()
    {
        try
        {
            soket = new UdpClient(new IPEndPoint(adres, port));
            UdpClient u = soket;
            dongu = Task.Run(() => DinleAsync(u, iptal.Token));
        }
        catch (SocketException h)
        {
            lock (kilit)
            {
                hata = $"UDP {port} açılamadı: {h.Message}";
            }
        }
    }

    /// <summary>Yalnizca bu adresten gelen cerceveleri kabul et (null: hepsi).</summary>
    public void KaynakSec(IPAddress? yeni)
    {
        IPAddress? n = (yeni is not null) && yeni.IsIPv4MappedToIPv6 ? yeni.MapToIPv4() : yeni;
        lock (kilit)
        {
            if (!Equals(n, kaynak))
            {
                kaynak = n;
                sonSeq = -1;
                yabanciPaket = 0;
                surum++;
            }
        }
    }

    /// <summary>Ekrandaki canli kayitlari ve sayaclari temizler (veritabani etkilenmez).</summary>
    public void Temizle()
    {
        lock (kilit)
        {
            canli.Clear();
            cerceveSayisi = 0;
            kayitSayisi = 0;
            kayipKayit = 0;
            boslukSayisi = 0;
            sonBosluk = null;
            crcHatasi = 0;
            kayitCrcHatasi = 0;
            digerHata = 0;
            oturumYenilenmesi = 0;
            sonSeq = -1;
            surum++;
        }
    }

    /// <summary>
    /// Kayitlari bu SQLite dosyasina yazmaya basla (null: dur). Hata olursa
    /// false; nedeni Anlik().VeritabaniHatasi'nda.
    /// </summary>
    public bool VeritabaniAc(string? yol)
    {
        lock (vtKilidi)
        {
            vt?.Dispose();
            vt = null;
            vtHatasi = null;
            if (string.IsNullOrWhiteSpace(yol))
            {
                return true;
            }
            try
            {
                vt = new LogVeritabani(yol);
                return true;
            }
#pragma warning disable CA1031 // Dosya acilamazsa GUI calismaya devam eder; neden gosterilir.
            catch (Exception e)
#pragma warning restore CA1031
            {
                vtHatasi = e.Message;
                return false;
            }
        }
    }

    public LogAnlik Anlik()
    {
        string? vtYolu;
        long vtKayit;
        string? vtH;
        lock (vtKilidi)
        {
            vtYolu = vt?.Yol;
            vtKayit = vt?.YazilanKayit ?? 0;
            vtH = vtHatasi;
        }
        lock (kilit)
        {
            return new LogAnlik(
                Canli: [.. canli],
                KaraKutu: [.. karaKutu],
                Surum: surum,
                CerceveSayisi: cerceveSayisi,
                KayitSayisi: kayitSayisi,
                KayipKayit: kayipKayit,
                BoslukSayisi: boslukSayisi,
                SonBosluk: sonBosluk,
                CrcHatasi: crcHatasi,
                KayitCrcHatasi: kayitCrcHatasi,
                DigerHata: digerHata,
                OturumYenilenmesi: oturumYenilenmesi,
                DokumSuruyor: dokumSuruyor,
                DokumTamam: dokumTamam,
                SonCerceveYasiMs: double.IsNaN(sonCerceve) ? double.PositiveInfinity
                    : saat.Elapsed.TotalMilliseconds - sonCerceve,
                Hata: hata,
                VeritabaniYolu: vtYolu,
                VeritabaniKayit: vtKayit,
                VeritabaniHatasi: vtH,
                YabanciPaket: yabanciPaket);
        }
    }

    /// <summary>Surum degismediyse null (UI her turda listeyi kopyalamasin).</summary>
    public LogAnlik? DegistiyseAnlik(long bilinenSurum)
    {
        lock (kilit)
        {
            if (surum == bilinenSurum)
            {
                return null;
            }
        }
        return Anlik();
    }

    private async Task DinleAsync(UdpClient u, CancellationToken ct)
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
                continue;       // Windows: ICMP port unreachable (WSAECONNRESET)
            }
            Isle(r.Buffer, r.RemoteEndPoint.Address);
        }
    }

    /// <summary>Bir UDP yukunu isler (testlerde dogrudan cagrilir).</summary>
    internal void Isle(byte[] veri, IPAddress? gonderen = null)
    {
        CerceveHatasi h = CerceveCozucu.Coz(veri, out Cerceve? c);
        IPAddress? g = (gonderen is not null) && gonderen.IsIPv4MappedToIPv6 ? gonderen.MapToIPv4() : gonderen;
        DateTime simdi = DateTime.UtcNow;
        List<LogSatiri> yeni = [];
        lock (kilit)
        {
            if ((kaynak is not null) && (g is not null) && !kaynak.Equals(g))
            {
                yabanciPaket++;
                return;
            }
            if (h == CerceveHatasi.Crc)
            {
                crcHatasi++;
                surum++;
                return;
            }
            LogYuku? y = ((c is not null) && (c.Tip == MesajTipi.LogRecord)) ? LogYuku.Coz(c.Yuk) : null;
            if (y is null)
            {
                digerHata++;
                surum++;
                return;
            }

            cerceveSayisi++;
            sonCerceve = saat.Elapsed.TotalMilliseconds;
            if (y.Replay && !dokumSuruyor)
            {
                karaKutu.Clear();       // yeni dokum
                dokumSuruyor = true;
                dokumTamam = false;
            }
            foreach (LogKaydi k in y.Kayitlar)
            {
                if (!k.CrcGecerli)
                {
                    kayitCrcHatasi++;
                    continue;
                }
                LogSatiri s;
                if (y.Replay)
                {
                    s = new LogSatiri(k, simdi, 0, true);
                    if (karaKutu.Count < KaraKutuAzami)
                    {
                        karaKutu.Add(s);
                    }
                }
                else
                {
                    s = new LogSatiri(k, simdi, SiraDenetle(k.Seq), false);
                    canli.AddLast(s);
                    if (canli.Count > CanliAzami)
                    {
                        canli.RemoveFirst();
                    }
                    kayitSayisi++;
                }
                yeni.Add(s);
            }
            if (y.Replay && y.Son)
            {
                dokumSuruyor = false;
                dokumTamam = true;
            }
            surum++;
        }

        if (yeni.Count > 0)
        {
            lock (vtKilidi)
            {
                if (vt is not null)
                {
                    try
                    {
                        vt.Yaz(yeni);
                    }
#pragma warning disable CA1031 // Disk dolu vb.: kayit durur, neden gosterilir, alim surer.
                    catch (Exception e)
#pragma warning restore CA1031
                    {
                        vtHatasi = e.Message;
                        vt.Dispose();
                        vt = null;
                    }
                }
            }
        }
    }

    /// <summary>Kilit altinda: SEQ'i denetler, onceki kayip sayisini dondurur.</summary>
    private int SiraDenetle(ushort seq)
    {
        int kayip = 0;
        if (sonSeq >= 0)
        {
            int fark = (seq - sonSeq - 1) & 0xFFFF;
            if (fark >= 0x8000)
            {
                oturumYenilenmesi++;    // SEQ geri gitti: kart yeniden basladi
            }
            else if (fark > 0)
            {
                kayip = fark;
                kayipKayit += fark;
                boslukSayisi++;
                sonBosluk = $"{sonSeq} → {seq} ({fark} kayıt)";
            }
        }
        sonSeq = seq;
        return kayip;
    }

    public void Dispose()
    {
        iptal.Cancel();
        soket?.Dispose();
        try
        {
            dongu?.Wait(TimeSpan.FromSeconds(2));
        }
        catch (AggregateException)
        {
            // kapanirken gelen hatalar onemsiz
        }
        lock (vtKilidi)
        {
            vt?.Dispose();
            vt = null;
        }
        iptal.Dispose();
    }
}
