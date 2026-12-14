using System.Globalization;
using Microsoft.Data.Sqlite;

namespace Hangar.Core;

/// <summary>
/// Log kayitlarinin SQLite dosyasi (dokuman: "UDP 5003 -> PC'deki SQLite").
/// Tek tablo; her UDP cercevesinin kayitlari tek islemde (transaction)
/// yazilir. Ham alanlar (ts_us, seq, src, level, event, args) saklanir,
/// boylece metin bicimi degisse de kayit yeniden yorumlanabilir; metin
/// sutunu sorgu kolayligi icindir. onceki_kayip > 0 olan satirlar SEQ
/// boslugunun hemen arkasindaki kayitlardir.
/// Ornek sorgu: SELECT * FROM log WHERE olay = 10 ORDER BY id;  -- FAULT_RECORD
/// </summary>
public sealed class LogVeritabani : IDisposable
{
    public const int SemaSurumu = 1;

    private const string Sema = """
        CREATE TABLE IF NOT EXISTS log (
            id           INTEGER PRIMARY KEY AUTOINCREMENT,
            alinma_utc   TEXT    NOT NULL,
            ts_us        INTEGER NOT NULL,
            seq          INTEGER NOT NULL,
            kaynak       INTEGER NOT NULL,
            seviye       INTEGER NOT NULL,
            olay         INTEGER NOT NULL,
            args         BLOB    NOT NULL,
            replay       INTEGER NOT NULL,
            onceki_kayip INTEGER NOT NULL,
            metin        TEXT    NOT NULL
        );
        CREATE INDEX IF NOT EXISTS log_olay ON log (olay);
        CREATE INDEX IF NOT EXISTS log_bosluk ON log (onceki_kayip) WHERE onceki_kayip > 0;
        PRAGMA user_version = 1;
        """;

    private readonly SqliteConnection baglanti;
    private readonly SqliteCommand ekle;

    public LogVeritabani(string yol)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(yol);
        Yol = Path.GetFullPath(yol);
        string? klasor = Path.GetDirectoryName(Yol);
        if (!string.IsNullOrEmpty(klasor))
        {
            Directory.CreateDirectory(klasor);
        }
        baglanti = new SqliteConnection(new SqliteConnectionStringBuilder
        {
            DataSource = Yol,
            Mode = SqliteOpenMode.ReadWriteCreate,
            Pooling = false,
        }.ToString());
        baglanti.Open();
        using (SqliteCommand k = baglanti.CreateCommand())
        {
            k.CommandText = "PRAGMA journal_mode = WAL; PRAGMA synchronous = NORMAL;" + Sema;
            k.ExecuteNonQuery();
        }

        ekle = baglanti.CreateCommand();
        ekle.CommandText = """
            INSERT INTO log (alinma_utc, ts_us, seq, kaynak, seviye, olay, args, replay, onceki_kayip, metin)
            VALUES ($alinma, $ts, $seq, $kaynak, $seviye, $olay, $args, $replay, $kayip, $metin)
            """;
        foreach (string p in new[] { "$alinma", "$ts", "$seq", "$kaynak", "$seviye", "$olay", "$args", "$replay", "$kayip", "$metin" })
        {
            ekle.Parameters.Add(new SqliteParameter { ParameterName = p });
        }
    }

    public string Yol { get; }

    public long YazilanKayit { get; private set; }

    public void Yaz(IReadOnlyList<LogSatiri> satirlar)
    {
        ArgumentNullException.ThrowIfNull(satirlar);
        using SqliteTransaction t = baglanti.BeginTransaction();
        ekle.Transaction = t;
        foreach (LogSatiri s in satirlar)
        {
            LogKaydi k = s.Kayit;
            ekle.Parameters["$alinma"].Value = s.Alinma.ToString("O", CultureInfo.InvariantCulture);
            ekle.Parameters["$ts"].Value = (long)k.TsUs;
            ekle.Parameters["$seq"].Value = (int)k.Seq;
            ekle.Parameters["$kaynak"].Value = (int)k.Kaynak;
            ekle.Parameters["$seviye"].Value = (int)k.Seviye;
            ekle.Parameters["$olay"].Value = (int)k.Olay;
            ekle.Parameters["$args"].Value = k.Args;
            ekle.Parameters["$replay"].Value = s.Replay ? 1 : 0;
            ekle.Parameters["$kayip"].Value = s.OncekiKayip;
            ekle.Parameters["$metin"].Value = $"{LogBicim.Kaynak(k.Kaynak)} {LogBicim.Olay(k.Olay)}: {s.Aciklama}";
            ekle.ExecuteNonQuery();
        }
        t.Commit();
        ekle.Transaction = null;
        YazilanKayit += satirlar.Count;
    }

    /// <summary>Tablodaki satir sayisi (testler ve durum cubugu icin).</summary>
    public long SatirSayisi()
    {
        using SqliteCommand k = baglanti.CreateCommand();
        k.CommandText = "SELECT COUNT(*) FROM log";
        return (long)k.ExecuteScalar()!;
    }

    public void Dispose()
    {
        ekle.Dispose();
        baglanti.Dispose();
    }
}
