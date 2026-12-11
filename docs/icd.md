# HANGAR-3 ICD — Modbus TCP register haritası (F2)

Kaynak: sistem tasarım dokümanı, ICD bölümü (Modbus). Kod karşılıkları:
`firmware/App/net/regmap.h` (adresler), `firmware/App/proto/hangar_types.h` (durum kodları),
`gui/Hangar.Core/Icd.cs` + `Kodlar.cs` (GUI). İkisinin aynı olduğunu
`gui/Hangar.Tests/IcdUyumTestleri.cs` her test çalışmasında C başlıklarını okuyarak denetler.

Dokümanda yalnızca adı verilen kodların sayısal değerleri (robot tipi, durum, mod, reset nedeni…)
F2'de bu belgede sabitlendi; aşağıda **(F2)** ile işaretli.

## Bağlantı

| Konu | Değer |
|---|---|
| Taşıma | Modbus TCP, kart sunucu, port **502** |
| Unit ID | **1** (başka değer → exception **0B**) |
| Eşzamanlı istemci | en fazla **2** (GUI + test betiği). Üçüncü bağlantının SYN'ine RST döner (Plus-TCP backlog 2) |
| Adresleme | 0 tabanlı (Wireshark'taki "Reference Number" ile aynı) |
| 32 bit değerler | iki register, **üst kelime önce** (EasyModbus `ConvertRegistersToInt(..., RegisterOrder.HighLow)`) |
| Okuma sınırı | FC03/FC04 en fazla **125** register, FC01/FC02 en fazla 2000 bit |
| Yazma sınırı | FC16 en fazla **123** register |
| Hız sınırı | toplam **100 istek/s** (token kovası, 20 isteklik patlama payı); fazlası → exception **06**, `NET_POLICED_DROPS` artar (HNG-T-04) |
| Boşta kalan bağlantı | 20 s sessizlikten sonra TCP keep-alive; cevap yoksa kart bağlantıyı kapatır |

Desteklenen fonksiyonlar: **01, 02, 03, 04, 05, 06, 16**. Diğerleri (ör. 15, 43) → exception **01**.

## Exception kodları

| Kod | Ad | Ne zaman |
|---|---|---|
| 01 | ILLEGAL FUNCTION | desteklenmeyen fonksiyon kodu |
| 02 | ILLEGAL DATA ADDRESS | adres aralığı tanımlı bir bloğun dışına taşıyor (bloklar arası boşluk dahil) |
| 03 | ILLEGAL DATA VALUE | adet 0 / sınır üstü, bayt sayısı tutarsız, değer aralık dışı, FC05 değeri 0xFF00/0x0000 değil, E-STOP'u Modbus'tan kaldırma denemesi |
| 06 | SLAVE DEVICE BUSY | 100 istek/s sınırı aşıldı |
| 0B | GATEWAY TARGET FAILED TO RESPOND | Unit ID ≠ 1 |

Denetim sırası: hız sınırı (06) → Unit ID (0B) → fonksiyon (01) → uzunluk / adet (03) → adres (02) →
değer (03). Bozuk MBAP (protocol id ≠ 0, uzunluk 2..254 dışında) cevapsız kalır ve bağlantı kapatılır.

## Coil'ler (FC01 oku, FC05 yaz)

| Adres | Ad | Anlam |
|---|---|---|
| 0 | `ESTOP_ENGAGE` | 1 yazmak E-STOP'u kurar (şifresiz, HNG-S-02). **0 yazmak E-STOP'u kaldırmaz**: kuruluyken 0 → exception 03. F2'de yalnızca kart resetiyle, F7'de kimliği doğrulanmış güvenli komutla kalkar |
| 1 | `TELEMETRY_ENABLE` | telemetri akışı (F3) |
| 2 | `LOG_STREAM_ENABLE` | log akışı (F5) |

## Discrete input'lar (FC02)

| Adres | Ad | Kaynak |
|---|---|---|
| 0 | `ESTOP_ACTIVE` | `SYSTEM_STATE == ESTOP` |
| 1 | `ANY_FAULT` | filodaki (ilk `ROBOT_COUNT`) herhangi bir robotun durumu FAULT |
| 2 | `SECURE_SESSION_READY` | F7 (şimdilik 0) |
| 3 | `LAST_BOOT_WAS_FAULT` | F5, `.noinit` arıza kaydı (şimdilik 0) |

## Input register'lar (FC04)

### Sistem bloğu 0–21 (GUI tek istekte okur)

| Adres | Ad | Not |
|---|---|---|
| 0 | `FW_VERSION` | `0x0200` |
| 1 | `SYSTEM_STATE` | INIT 0, RUN 1, ESTOP 2, SAFE 3 **(F2)**. Açılışta INIT, Modbus sunucusu dinlemeye başlayınca RUN, E-STOP'ta ESTOP |
| 2–3 | `UPTIME_S` | 32 bit, saniye |
| 4 | `ROBOT_COUNT` | 12–16 (HNG-F-01) |
| 5–7 | `DEPOT_MODE` A, B, C | NORMAL 0, YANGIN 1, SIZINTI 2, BAKIM 3 **(F2)** |
| 8 | `CPU_LOAD_PERMILLE` | binde; F5'te ölçülecek (şimdilik 0) |
| 9 | `ACTIVE_JOBS` | F4 |
| 10 | `PENDING_JOBS` | F4 |
| 11 | `LOG_DROPS` | F5 |
| 12 | `NET_POLICED_DROPS` | hız sınırı yüzünden reddedilen istek (16 bit, taşar) |
| 13 | `MIN_FREE_NET_BUFFERS` | açılıştan beri en az boş ağ tamponu (24 tampon var) |
| 14–17 | `SESSION_ID` | 64 bit, her açılışta donanım RNG'den yeni; değişmesi kartın yeniden başladığını gösterir |
| 18 | `LAST_RESET_CAUSE` | POR 0, PIN 1, IWDG 2, SW 3, FAULT 4 **(F2)**. `RCC_RSR`'den; öncelik IWDG/WWDG > SW > POR/BOR > PIN. FAULT F5'te |
| 19 | — | ayrılmış, 0 |
| 20–21 | `BUILD_HASH` | 32 bit; F5'te (şimdilik 0) |

### Robot blokları 100–355 (robot *k*: 100 + 16·*k*, *k* = 0..15)

GUI üç istekte okur: 100–224 (125), 225–349 (125), 350–355 (6). Filoda olmayan robotların blokları 0'dır.

| Ofset | İçerik | Kodlama |
|---|---|---|
| +0 | id / tip | üst bayt id (0x10 + *k*), alt bayt tip |
| +1 | depo / durum | üst bayt depo (A 0, B 1, C 2), alt bayt durum |
| +2 | caps | yetenek bitleri |
| +3 | eff_caps | etkin yetenekler = caps & caps_override (F5'te depo modu maskesi de) |
| +4–5 | x | int32, mm (üst kelime önce) |
| +6–7 | y | int32, mm; transfer koridoru y = −4000 |
| +8–9 | z | int32, mm |
| +10 | batarya / arıza | üst bayt batarya %, alt bayt arıza kodu |
| +11 | job_id | 0 = iş yok |
| +12 | job_epoch | |
| +13 | heartbeat yaşı | ms (F3'te; şimdilik 0) |
| +14–15 | — | ayrılmış, 0 |

**Robot tipleri (F2):** GEZGIN 0, TASIYICI 1, AGIR 2, HAZMAT 3, SAYIM 4, KONTROL 5, YUKLEYICI 6.

**Yetenek bitleri (F2):** MOVE 0x001, SCAN 0x002, DETECT 0x004, CARRY 0x008, HEAVY 0x010,
HAZMAT 0x020, COUNT 0x040, INSPECT 0x080, LOAD 0x100.

| Tip | caps |
|---|---|
| GEZGIN | MOVE \| SCAN \| DETECT (0x0007) |
| TASIYICI | MOVE \| SCAN \| CARRY (0x000B) |
| AGIR | MOVE \| CARRY \| HEAVY (0x0019) |
| HAZMAT | MOVE \| SCAN \| DETECT \| CARRY \| HAZMAT (0x002F) |
| SAYIM | MOVE \| SCAN \| COUNT (0x0043) |
| KONTROL | SCAN \| INSPECT (0x0082) |
| YUKLEYICI | CARRY \| LOAD (0x0108) |

> Doküman tutarsızlığı: dokümanın tip tablosunda YUKLEYICI'nin yetenekleri CARRY | LOAD
> (MOVE yok, v_max 500 mm/s), ama aynı doküman "CARRY, MOVE gerektirir" kuralını koyuyor. Tablo
> dokümandaki gibi bırakıldı; F5'te (yetenek kuralları) karara bağlanmalı.

**Robot durumları (F2):** IDLE 0, MOVING 1, WORKING 2, CHARGING 3, FAULT 4, STOPPED 5.

**Filo (HNG-F-01):** açılışta 12–16 robot, tohumlu xorshift32 (tohum 0 → donanım RNG). İlk altı
robot her depoya bir TASIYICI + bir YUKLEYICI; sonraki beşi GEZGIN, AGIR, HAZMAT, SAYIM, KONTROL
(rastgele depolarda); kalanlar rastgele. Her robot kendi deposunun 6×6 ızgarasında (hücre 4000 mm,
depo başlangıçları A 0, B 40000, C 80000 mm) ayrı bir hücrenin merkezinde, z = 0, batarya %60–100,
durum IDLE.

### Sonraki fazların blokları (F2'de okunabilir, hepsi 0)

| Adres | Ad | Faz |
|---|---|---|
| 400–431 | `FAULT_RECORD` | F5 |
| 500–559 | `TIMING_TABLE` | F6 |
| 2000–2071 | `SECURE_RESP` | F7 |

## Holding register'lar (FC03 oku, FC06 / FC16 yaz)

| Adres | Ad | Geçerli değer | Açılış değeri |
|---|---|---|---|
| 0 | `TELEM_PERIOD_MS` | 50–1000 | 100 |
| 1 | `LOG_LEVEL` | ERROR 0, WARN 1, INFO 2, DEBUG 3 **(F2)** | 2 |
| 2–3 | `RNG_SEED` | 32 bit; 0 = donanım RNG | 0 |

- FC16 **atomiktir**: yazılacak değerlerden biri geçersizse hiçbiri yazılmaz (exception 03).
- `RNG_SEED`'in iki yarısı ayrı ayrı da yazılabilir (FC06). F2'de değer yalnızca saklanır; filo
  açılışta üretilir.
- Değerler RAM'dedir; kart resetlenince açılış değerlerine döner.
- 1000 `SECURE_REQ_LEN`, 1001–1070 `SECURE_REQ_DATA`: **F7**. F2'de bu adresler exception 02 verir.

## GUI'nin okuma planı (`gui/Hangar.Core/ModbusWorker.cs`)

| Sıklık | İstekler | İstek/s |
|---|---|---|
| 5 Hz | FC04 0–21 (1) + robot blokları (3) | 20 |
| 1 Hz | FC03 0–3, FC01 0–2, FC02 0–3, FC04 400–431, FC04 500–559 | 5 |
| yazmadan sonra | coil: sistem bloğu + coil + DI (3); ayar: FC03 0–3 (1) | — |

Toplam ~25 istek/s; kartın 100 istek/s sınırının dörtte biri. GUI ile `tools/modbus_test.py` aynı
anda çalışırsa ikisinin toplamı sınırı aşabilir ve exception 06 görülür (beklenen davranış).
