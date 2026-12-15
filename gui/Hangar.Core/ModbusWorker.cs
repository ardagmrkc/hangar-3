using System.Diagnostics;
using System.Threading.Channels;

namespace Hangar.Core;

public enum BaglantiDurumu
{
    Kesik,
    Baglaniyor,
    Bagli,
    Bekliyor,
}

/// <summary>Arayuze gonderilen anlik goruntu. Degismez; her turda yenisi uretilir.</summary>
public sealed record Anlik(
    BaglantiDurumu Durum,
    string Hedef,
    SistemBilgisi? Sistem,
    IReadOnlyList<RobotKaydi> Robotlar,
    IReadOnlyList<ushort>? Ayarlar,
    IReadOnlyList<bool>? Coiller,
    IReadOnlyList<bool>? DiscreteGirisler,
    IReadOnlyList<ushort>? ArizaKaydi,
    IReadOnlyList<ushort>? GuvenlikBlogu,
    IReadOnlyList<ushort>? ZamanlamaTablosu,
    DispatcherOzeti? Ozet,
    IReadOnlyList<SiparisKaydi> Siparisler,
    IReadOnlyList<UrunKaydi> Urunler,
    IReadOnlyList<IsKaydi> Isler,
    IReadOnlyList<ushort>? DevirBlogu,
    long IstekSayisi,
    long IstisnaSayisi,
    int YenidenBaglanmaSayisi,
    int OturumDegisimSayisi,
    double SonGecikmeMs,
    string? SonHata,
    long SonrakiDenemeMs,
    IReadOnlyList<ushort>? PostaSayaclari = null,
    TelemetriOturumu? TelemetriOturumu = null,
    IReadOnlyList<ushort>? KriptoOlcumu = null);

/// <summary>Arayuzden karta yazma istekleri.</summary>
public abstract record ModbusKomut
{
    /// <summary>E-STOP (coil 0 = 1). Sifresiz (HNG-S-02); Modbus'tan kaldirilamaz.</summary>
    public static ModbusKomut EstopKur { get; } = new CoilYazKomutu(Icd.CoilEstopEngage, true);
}

public sealed record CoilYazKomutu(int Adres, bool Deger) : ModbusKomut;

/// <summary>Duz holding yazmasi; F7'den beri yalnizca HR 0-1 (TELEM, LOG).</summary>
public sealed record HoldingYazKomutu(int Adres, IReadOnlyList<ushort> Degerler) : ModbusKomut;

/// <summary>
/// F4 siparis / urun getirme. F7: posta kutusundan ORDER_NEW (0x10: komut,
/// sku, km16); kart dogrulayip HR 10-12'ye yazar, Dispatcher kuyruguna koyar.
/// Sonucu ozet blogundaki KOMUT_SAYACI / SON_SONUC gosterir.
/// </summary>
public sealed record DispatcherKomutu(SiparisKomutu Tur, int Sku, int Km) : ModbusKomut
{
    public byte[] PostaMetni() => [(byte)MesajTipi.OrderNew, (byte)Tur, (byte)Sku, (byte)(Km >> 8), (byte)Km];
}

/// <summary>
/// F5 sistem komutu. F7: posta kutusundan (ESTOP 0x7F, MODE_SET 0x40,
/// CAPS 0x41, digerleri SISTEM 0xA0); kart dogrulayip HR 20-22'ye yazar ve
/// Safety gorevine verir; sonuc guvenlik blogunda (440-471) gorunur.
/// Worker gonderdikten sonra KOMUT_SAYACI degisene kadar (en fazla ~200 ms)
/// blogu okur ve sonucu dondurur (RED: NACK, DOLU: SafetyQueue dolu).
/// </summary>
public sealed record SistemKomutu(SistemKomutTuru Tur, ushort Arg1 = 0, ushort Arg2 = 0) : ModbusKomut
{
    public byte[] PostaMetni() => Tur switch
    {
        SistemKomutTuru.EstopKaldir => [(byte)MesajTipi.Estop, 0],
        SistemKomutTuru.Mod => [(byte)MesajTipi.ModeSet, (byte)Arg1, (byte)Arg2],
        SistemKomutTuru.Caps => [(byte)MesajTipi.CapsOverride, (byte)Arg1, (byte)(Arg2 >> 8), (byte)Arg2],
        _ => [(byte)MesajTipi.Sistem, (byte)Tur, (byte)(Arg1 >> 8), (byte)Arg1, (byte)(Arg2 >> 8), (byte)Arg2],
    };
}

/// <summary>F3 filo tohumu (RNG_SEED). F7: posta kutusundan FILO_URET (0xA1);
/// yalnizca Debug derlemesi ve simulatorde izinli.</summary>
public sealed record FiloUretKomutu(uint Tohum) : ModbusKomut
{
    public byte[] PostaMetni() =>
        [(byte)MesajTipi.FiloUret, (byte)(Tohum >> 24), (byte)(Tohum >> 16), (byte)(Tohum >> 8), (byte)Tohum];
}

/// <summary>
/// Karta tek erisim noktasi. EasyModbus ModbusClient thread-safe olmadigi icin
/// baglantiyi yalnizca bu sinifin gorevi kullanir:
///  - 5 Hz: sistem blogu (1 istek) + robot bloklari (3 istek)
///  - 1 Hz: holding 0-3, coil'ler, discrete input'lar, ariza kaydi, zamanlama
///    tablosu, guvenlik blogu (6 istek)
///  - 2 Hz (F4): Dispatcher ozeti, siparisler, urunler (4), is tablosu
///    (1-4 istek), F6 ariza devri blogu; toplam ~43-49 istek/s (kartin
///    siniri 100/s)
///  - yazma komutlari Channel uzerinden gelir, okumalardan once islenir;
///    ardindan yalnizca etkiledigi register'lar okunur (coil: 3, ayar: 1,
///    siparis: 1 istek), boylece art arda komutlar kartin 20 isteklik
///    patlama payini asmaz
///  - yavas okumalar hizli okumalardan 100 ms, F4 okumalari 150 ms
///    kaydirilir (istekler yigilmasin)
///  - baglanti koparsa ustel geri cekilmeyle (0,5-1-2-4-8 s) yeniden baglanir
///    ve SESSION_ID'yi yeniden okur; degistiyse kart yeniden baslamistir.
///  - F7: komutlar AES-128-GCM ile muhurlenip posta kutusuna (HR 1000) yazilir;
///    sayac karttaki SON_SAYAC'tan (IN 2080) devam eder, yanit (IN 2000)
///    dogrulanir. Oturum anahtari SESSION_ID degisince yeniden turetilir.
/// Arayuz guncellemesi IProgress ile (WinForms'ta Progress UI thread'ine tasir).
/// </summary>
public sealed class ModbusWorker : IAsyncDisposable
{
    public const int HizliPeriyotMs = 200;
    public const int YavasPeriyotMs = 1000;
    public const int YavasKaymaMs = 100;
    public const int F4PeriyotMs = 500;
    public const int F4KaymaMs = 150;
    public const int IlkBeklemeMs = 500;
    public const int AzamiBeklemeMs = 8000;
    public const int ZamanAsimiMs = 1000;
    public const int KuyrukBoyu = 16;
    public const int SonucDenemesi = 10;
    public const int SonucAraligiMs = 20;

    private readonly IModbusBaglanti baglanti;
    private readonly string ip;
    private readonly int port;
    private readonly IProgress<Anlik> ilerleme;
    private readonly OnPaylasimliAnahtar anahtar;
    private readonly PostaIstemcisi posta;
    private readonly Channel<(ModbusKomut Komut, TaskCompletionSource<string?> Sonuc)> kanal =
        Channel.CreateBounded<(ModbusKomut, TaskCompletionSource<string?>)>(
            new BoundedChannelOptions(KuyrukBoyu) { SingleReader = true });

    private readonly CancellationTokenSource iptal = new();
    private readonly ushort[] robotAlani = new ushort[Icd.InRobotBoyu];
    private Task? gorev;
    private bool kapandi;

    private BaglantiDurumu durum = BaglantiDurumu.Kesik;
    private SistemBilgisi? sistem;
    private RobotKaydi[] robotlar = [];
    private ushort[]? ayarlar;
    private bool[]? coiller;
    private bool[]? girisler;
    private ushort[]? arizaKaydi;
    private ushort[]? guvenlik;
    private ushort[]? zamanlama;
    private DispatcherOzeti? ozet;
    private SiparisKaydi[] siparisler = [];
    private UrunKaydi[] urunler = [];
    private IsKaydi[] isler = [];
    private ushort[]? devir;
    private ushort[]? postaSayaclari;
    private ushort[]? kriptoOlcumu;
    private ulong? kriptoOlcumOturumu;
    private (ulong Kimlik, byte[] Anahtar)? tlmAnahtari;
    private ulong? oturum;
    private long istekSayisi;
    private long istisnaSayisi;
    private int baglantiSayisi;
    private int oturumDegisimi;
    private double sonGecikmeMs;
    private string? sonHata;

    private long bekleme = IlkBeklemeMs;
    private long sonrakiDeneme;
    private long sonrakiHizli;
    private long sonrakiYavas;
    private long sonrakiF4;
    private long simdikiZaman;

    public ModbusWorker(IModbusBaglanti baglanti, string ip, int port, IProgress<Anlik> ilerleme,
                        OnPaylasimliAnahtar? anahtar = null)
    {
        this.baglanti = baglanti ?? throw new ArgumentNullException(nameof(baglanti));
        this.ip = ip ?? throw new ArgumentNullException(nameof(ip));
        this.port = port;
        this.ilerleme = ilerleme ?? throw new ArgumentNullException(nameof(ilerleme));
        this.anahtar = anahtar ?? OnPaylasimliAnahtar.Yukle();
        posta = new PostaIstemcisi(this.anahtar);
    }

    public string Hedef => $"{ip}:{port}";

    /// <summary>Posta kutusunun PSK'si (kaynagi ve ornek anahtar mi).</summary>
    public OnPaylasimliAnahtar Anahtar => anahtar;

    /// <summary>Arka plan gorevini baslatir (bir kez).</summary>
    public void Baslat()
    {
        gorev ??= Task.Run(() => DonguAsync(iptal.Token));
    }

    /// <summary>
    /// Yazma komutunu kuyruga koyar. Sonuc: null = kart kabul etti, aksi halde
    /// hata metni (ornek: exception 03, baglanti yok).
    /// </summary>
    public Task<string?> Calistir(ModbusKomut komut)
    {
        ArgumentNullException.ThrowIfNull(komut);
        TaskCompletionSource<string?> sonuc = new(TaskCreationOptions.RunContinuationsAsynchronously);
        if (!kanal.Writer.TryWrite((komut, sonuc)))
        {
            sonuc.SetResult("Komut kuyruğu dolu");
        }
        return sonuc.Task;
    }

    public async ValueTask DisposeAsync()
    {
        if (kapandi)
        {
            return;
        }
        kapandi = true;
        await iptal.CancelAsync().ConfigureAwait(false);
        if (gorev is not null)
        {
            await gorev.ConfigureAwait(false);
        }
        baglanti.Kes();
        durum = BaglantiDurumu.Kesik;
        KomutlariReddet("Bağlantı kapatıldı");
        Yayinla();
        iptal.Dispose();
    }

    /// <summary>Bir sonraki isin zamani (ms); dongu o ana kadar uyur.</summary>
    internal long SonrakiIs =>
        durum == BaglantiDurumu.Bagli ? Math.Min(Math.Min(sonrakiHizli, sonrakiYavas), sonrakiF4) : sonrakiDeneme;

    /// <summary>
    /// Bir tur: gerekiyorsa baglan, bekleyen komutlari isle, zamani gelen
    /// okumalari yap, goruntuyu yayinla. Testler zamani kendisi verir.
    /// </summary>
    internal void Tur(long simdi)
    {
        simdikiZaman = simdi;
        if (durum != BaglantiDurumu.Bagli)
        {
            KomutlariReddet("Karta bağlı değil");
            if (simdi < sonrakiDeneme)
            {
                return;
            }
            BaglanmayiDene(simdi);
            if (durum != BaglantiDurumu.Bagli)
            {
                Yayinla();
                return;
            }
        }

        try
        {
            KomutlariIsle();
            if (simdi >= sonrakiHizli)
            {
                sonrakiHizli = Sonraki(sonrakiHizli, HizliPeriyotMs, simdi);
                HizliOku();
            }
            if (simdi >= sonrakiYavas)
            {
                sonrakiYavas = Sonraki(sonrakiYavas, YavasPeriyotMs, simdi);
                YavasOku();
            }
            if (simdi >= sonrakiF4)
            {
                sonrakiF4 = Sonraki(sonrakiF4, F4PeriyotMs, simdi);
                F4Oku();
            }
        }
#pragma warning disable CA1031 // Gorev hicbir hatada olmemeli: her hata baglanti kopmasi sayilir.
        catch (Exception e)
#pragma warning restore CA1031
        {
            BaglantiKoptu(simdi, e.Message);
        }
        Yayinla();
    }

    private async Task DonguAsync(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested)
        {
            Tur(Environment.TickCount64);
            long bekle = Math.Clamp(SonrakiIs - Environment.TickCount64, 0, HizliPeriyotMs);
            if (bekle > 0)
            {
                await BekleAsync(bekle, ct).ConfigureAwait(false);
            }
        }
    }

    /// <summary>Sure dolana veya komut gelene kadar bekler (E-STOP beklemesin).</summary>
    private async Task BekleAsync(long ms, CancellationToken ct)
    {
        using CancellationTokenSource cts = CancellationTokenSource.CreateLinkedTokenSource(ct);
        Task komut = kanal.Reader.WaitToReadAsync(cts.Token).AsTask();
        Task sure = Task.Delay(TimeSpan.FromMilliseconds(ms), cts.Token);
        await Task.WhenAny(komut, sure).ConfigureAwait(false);
        await cts.CancelAsync().ConfigureAwait(false);
    }

    private static long Sonraki(long planli, long periyot, long simdi)
    {
        long n = planli + periyot;
        return n <= simdi ? simdi + periyot : n;
    }

    private void BaglanmayiDene(long simdi)
    {
        durum = BaglantiDurumu.Baglaniyor;
        Yayinla();
        try
        {
            baglanti.Baglan(ip, port, ZamanAsimiMs);
            durum = BaglantiDurumu.Bagli;
            bekleme = IlkBeklemeMs;
            sonHata = null;
            baglantiSayisi++;
            sonrakiHizli = simdi;
            sonrakiYavas = simdi + YavasKaymaMs;
            sonrakiF4 = simdi + F4KaymaMs;
            // Dokuman: yeniden baglaninca once SESSION_ID okunur.
            SistemOku();
        }
#pragma warning disable CA1031 // Baglanamamak normal bir durum: bekleyip yeniden denenir.
        catch (Exception e)
#pragma warning restore CA1031
        {
            BaglantiKoptu(simdi, e.Message);
        }
    }

    private void BaglantiKoptu(long simdi, string neden)
    {
        baglanti.Kes();
        durum = BaglantiDurumu.Bekliyor;
        sonHata = neden;
        sonrakiDeneme = simdi + bekleme;
        bekleme = Math.Min(bekleme * 2, AzamiBeklemeMs);
    }

    private void KomutlariIsle()
    {
        while (kanal.Reader.TryRead(out (ModbusKomut Komut, TaskCompletionSource<string?> Sonuc) is_))
        {
            istekSayisi++;
            try
            {
                switch (is_.Komut)
                {
                    case CoilYazKomutu c:
                        baglanti.CoilYaz(c.Adres, c.Deger);
                        is_.Sonuc.TrySetResult(null);
                        // E-STOP'un etkisi (SYSTEM_STATE, ESTOP_ACTIVE) hemen gorunsun.
                        SistemOku();
                        coiller = Istek(b => b.CoilOku(0, Icd.CoilSayisi)) ?? coiller;
                        girisler = Istek(b => b.DiscreteOku(0, Icd.DiSayisi)) ?? girisler;
                        break;
                    case HoldingYazKomutu h:
                        baglanti.HoldingYaz(h.Adres, h.Degerler);
                        is_.Sonuc.TrySetResult(null);
                        ayarlar = Istek(b => b.HoldingOku(0, Icd.HrSayisi)) ?? ayarlar;
                        break;
                    case DispatcherKomutu d:
                        is_.Sonuc.TrySetResult(PostaGonder(d.PostaMetni()));
                        OzetOku();
                        break;
                    case SistemKomutu k:
                        {
                            ushort[]? once = GuvenlikOku();
                            string? hata = PostaGonder(k.PostaMetni());
                            is_.Sonuc.TrySetResult(hata ?? SistemSonucuBekle(once?[Icd.GvKomutSayaci]));
                            SistemOku();
                            break;
                        }
                    case FiloUretKomutu f:
                        is_.Sonuc.TrySetResult(PostaGonder(f.PostaMetni()));
                        ayarlar = Istek(b => b.HoldingOku(0, Icd.HrSayisi)) ?? ayarlar;
                        break;
                    default:
                        throw new NotSupportedException(is_.Komut.GetType().Name);
                }
            }
            catch (ModbusIstisnasi e)
            {
                istisnaSayisi++;
                sonHata = e.Message;
                is_.Sonuc.TrySetResult(e.Message);
            }
            catch (Exception e)
            {
                is_.Sonuc.TrySetResult(GonderilemediOneki + e.Message);
                throw;
            }
        }
    }

    /// <summary>Komut sirasinda baglanti koptu (yazma gitmis olabilir); sonuc metni bununla baslar.</summary>
    public const string GonderilemediOneki = "Gönderilemedi: ";

    /// <summary>
    /// F7: duz metni oturum anahtariyla muhurler, HR 1000'e tek FC16 ile yazar
    /// ve IN 2000'deki yaniti dogrular. null: kart kabul etti; aksi halde hata
    /// metni. Etiket tutmazsa SESSION_ID yeniden okunur; kart yeniden baslamissa
    /// yeni anahtarla bir kez daha denenir.
    /// </summary>
    private string? PostaGonder(byte[] duz)
    {
        string? hata = null;
        for (int deneme = 0; deneme < 2; deneme++)
        {
            ulong onceki = oturum ?? 0;
            hata = PostaDene(duz, out bool oturumSorunu);
            if (!oturumSorunu)
            {
                break;
            }
            SistemOku();
            if ((oturum ?? 0) == onceki)
            {
                break;
            }
        }
        return hata;
    }

    private string? PostaDene(byte[] duz, out bool oturumSorunu)
    {
        oturumSorunu = false;
        if (oturum is null)
        {
            SistemOku();
        }
        istekSayisi += PostaIstemcisi.IstekSayisi;
        try
        {
            PostaSonucu p = posta.Gonder(baglanti, oturum ?? 0, duz);
            return (p == PostaSonucu.Tamam) ? null : $"Kart reddetti: {Posta.Ad(p)}";
        }
        catch (PostaHatasi e)
        {
            istisnaSayisi++;
            oturumSorunu = e.Neden is PostaSonucu.Etiket or PostaSonucu.OturumYok;
            sonHata = e.Message;
            return sonHata;
        }
        catch (ModbusIstisnasi e)
        {
            istisnaSayisi++;
            sonHata = (e.Kod == Icd.HataAdres) ? "Kart güvenli posta kutusunu tanımıyor (F7 öncesi yazılım?)" : e.Message;
            return sonHata;
        }
    }

    private ushort[]? GuvenlikOku()
    {
        ushort[]? g = Istek(b => b.InputOku(Icd.InGuvenlikTaban, Icd.InGuvenlikBoyu));
        if (g is not null)
        {
            guvenlik = g;
        }
        return g;
    }

    /// <summary>KOMUT_SAYACI degisene kadar guvenlik blogunu okur; sonucu metne cevirir (null: kabul).</summary>
    private string? SistemSonucuBekle(ushort? onceki)
    {
        for (int i = 0; i < SonucDenemesi; i++)
        {
            ushort[]? g = GuvenlikOku();
            if ((g is not null) && ((onceki is null) || (g[Icd.GvKomutSayaci] != onceki)))
            {
                return (SistemSonucu)g[Icd.GvSonSonuc] switch
                {
                    SistemSonucu.Red => "Kart reddetti (NACK)",
                    SistemSonucu.Dolu => "Kart meşgul: SafetyQueue dolu, tekrar deneyin",
                    _ => null,
                };
            }
            Thread.Sleep(SonucAraligiMs);
        }
        return "Kart komutun sonucunu bildirmedi (zaman aşımı)";
    }

    private void KomutlariReddet(string neden)
    {
        while (kanal.Reader.TryRead(out (ModbusKomut Komut, TaskCompletionSource<string?> Sonuc) is_))
        {
            is_.Sonuc.TrySetResult(neden);
        }
    }

    private T? Istek<T>(Func<IModbusBaglanti, T> islem) where T : class
    {
        istekSayisi++;
        try
        {
            return islem(baglanti);
        }
        catch (ModbusIstisnasi e)
        {
            istisnaSayisi++;
            sonHata = e.Message;
            return null;
        }
    }

    private void HizliOku()
    {
        SistemOku();

        // Uc parca da gelirse tablo guncellenir (yarim tablo gosterilmez).
        ushort[] yeni = new ushort[Icd.InRobotBoyu];
        bool tamam = true;
        foreach ((int adres, int adet) in Icd.RobotOkumalari)
        {
            ushort[]? parca = Istek(b => b.InputOku(adres, adet));
            if (parca is null)
            {
                tamam = false;
                break;
            }
            Array.Copy(parca, 0, yeni, adres - Icd.InRobotTaban, adet);
        }
        if (tamam)
        {
            Array.Copy(yeni, robotAlani, robotAlani.Length);
        }
        robotlar = Cozucu.Robotlar(robotAlani, sistem?.RobotSayisi ?? 0);
    }

    private void YavasOku()
    {
        ayarlar = Istek(b => b.HoldingOku(0, Icd.HrSayisi)) ?? ayarlar;
        coiller = Istek(b => b.CoilOku(0, Icd.CoilSayisi)) ?? coiller;
        girisler = Istek(b => b.DiscreteOku(0, Icd.DiSayisi)) ?? girisler;
        arizaKaydi = Istek(b => b.InputOku(Icd.InFaultRecord, Icd.InFaultRecordBoyu)) ?? arizaKaydi;
        zamanlama = Istek(b => b.InputOku(Icd.InTimingTable, Icd.InTimingTableBoyu)) ?? zamanlama;
        GuvenlikOku();
        PostaSayaclariniOku();
    }

    /// <summary>
    /// F7 guvenlik sayaclari (IN 2080-2095): posta kutusu ve telemetri GMAC
    /// sayaci. F7 oncesi kart exception 02 verir; o zaman sessizce atlanir
    /// (her saniye hata gostermesin), posta komutu zaten anlamli hata verir.
    /// Kripto olcum blogu (IN 2096-2127) acilista bir kez dolar: oturum
    /// (SESSION_ID) basina bir kez okunur; okunamazsa o oturumda yeniden
    /// denenmez. Kart bir okumanin tek blokta kalmasini ister, iki blok ayri
    /// okunur.
    /// </summary>
    private void PostaSayaclariniOku()
    {
        istekSayisi++;
        try
        {
            postaSayaclari = baglanti.InputOku(Icd.InSecureStat, Icd.InSecureStatBoyu);
        }
        catch (ModbusIstisnasi)
        {
            istisnaSayisi++;
            postaSayaclari = null;
        }
        if ((oturum is ulong kimlik) && (kriptoOlcumOturumu != kimlik))
        {
            kriptoOlcumOturumu = kimlik;
            istekSayisi++;
            try
            {
                kriptoOlcumu = baglanti.InputOku(Icd.InKriptoOlcum, Icd.InKriptoOlcumBoyu);
            }
            catch (ModbusIstisnasi)
            {
                istisnaSayisi++;
                kriptoOlcumu = null;
            }
        }
    }

    /// <summary>UdpDinleyici icin: oturum anahtari (SESSION_ID degisince yeniden) ve sayac.</summary>
    private TelemetriOturumu? TelemetriOturumuUret()
    {
        if ((oturum is not ulong kimlik) || (postaSayaclari is null))
        {
            return null;
        }
        if (tlmAnahtari?.Kimlik != kimlik)
        {
            tlmAnahtari = (kimlik, Posta.Anahtar(anahtar.Psk, Posta.OturumBaytlari(kimlik)));
        }
        uint sayac = ((uint)postaSayaclari[Icd.GsTlmSayac] << 16) | postaSayaclari[Icd.GsTlmSayac + 1];
        return new TelemetriOturumu(kimlik, tlmAnahtari.Value.Anahtar, sayac);
    }

    /// <summary>F4 bloklari. Bir parca gelmezse o tablonun eski hali kalir.</summary>
    private void F4Oku()
    {
        OzetOku();
        devir = Istek(b => b.InputOku(Icd.InDevirTaban, Icd.InDevirBoyu)) ?? devir;
        ushort[]? s = Istek(b => b.InputOku(Icd.InSiparisTaban, Icd.InSiparisBoyu));
        if (s is not null)
        {
            siparisler = Cozucu.Siparisler(s);
        }

        ushort[] u = new ushort[Icd.InUrunBoyu];
        bool tamam = true;
        foreach ((int adres, int adet) in Icd.UrunOkumalari)
        {
            ushort[]? parca = Istek(b => b.InputOku(adres, adet));
            if (parca is null)
            {
                tamam = false;
                break;
            }
            Array.Copy(parca, 0, u, adres - Icd.InUrunTaban, adet);
        }
        if (tamam)
        {
            urunler = Cozucu.Urunler(u);
        }

        // Is tablosu: ilk istek sayiyi verir; kalan yalnizca dolu isler kadar.
        ushort[]? ilk = Istek(b => b.InputOku(Icd.InIsTaban, Icd.RegOkumaAzami));
        if (ilk is null)
        {
            return;
        }
        List<ushort> alan = [.. ilk];
        foreach ((int adres, int adet) in Icd.IsOkumalari(ilk[0]))
        {
            ushort[]? parca = Istek(b => b.InputOku(adres, adet));
            if (parca is null)
            {
                return;
            }
            alan.AddRange(parca);
        }
        isler = Cozucu.Isler(alan.ToArray());
    }

    private void OzetOku()
    {
        ushort[]? o = Istek(b => b.InputOku(Icd.InDspTaban, Icd.InDspBoyu));
        if (o is not null)
        {
            ozet = Cozucu.Ozet(o);
        }
    }

    /// <summary>Sistem blogu (0-21, tek istek); SESSION_ID degisimini de denetler.</summary>
    private void SistemOku()
    {
        long t0 = Stopwatch.GetTimestamp();
        ushort[]? s = Istek(b => b.InputOku(0, Icd.InSistemBoyu));
        if (s is null)
        {
            return;
        }
        sonGecikmeMs = Stopwatch.GetElapsedTime(t0).TotalMilliseconds;
        sistem = Cozucu.Sistem(s);
        if (oturum.HasValue && (oturum.Value != sistem.OturumKimligi))
        {
            oturumDegisimi++;
            sonHata = "Kart yeniden başlamış: SESSION_ID değişti";
        }
        oturum = sistem.OturumKimligi;
    }

    private void Yayinla()
    {
        ilerleme.Report(new Anlik(
            Durum: durum,
            Hedef: Hedef,
            Sistem: sistem,
            Robotlar: robotlar,
            Ayarlar: ayarlar,
            Coiller: coiller,
            DiscreteGirisler: girisler,
            ArizaKaydi: arizaKaydi,
            GuvenlikBlogu: guvenlik,
            ZamanlamaTablosu: zamanlama,
            Ozet: ozet,
            Siparisler: siparisler,
            Urunler: urunler,
            Isler: isler,
            DevirBlogu: devir,
            IstekSayisi: istekSayisi,
            IstisnaSayisi: istisnaSayisi,
            YenidenBaglanmaSayisi: Math.Max(0, baglantiSayisi - 1),
            OturumDegisimSayisi: oturumDegisimi,
            SonGecikmeMs: sonGecikmeMs,
            SonHata: sonHata,
            SonrakiDenemeMs: durum == BaglantiDurumu.Bekliyor ? Math.Max(0, sonrakiDeneme - simdikiZaman) : 0,
            PostaSayaclari: postaSayaclari,
            TelemetriOturumu: TelemetriOturumuUret(),
            KriptoOlcumu: kriptoOlcumu));
    }
}
