# HANGAR-3 ICD — Modbus TCP register haritası (F2) ve UDP akışları (F3)

Kaynak: sistem tasarım dokümanı, ICD bölümü (Modbus). Kod karşılıkları:
`firmware/App/net/regmap.h` (adresler), `firmware/App/proto/hangar_types.h` (durum kodları, çerçeve
tipleri), `firmware/App/net/telemetri.h` + `net_tx.h` (UDP), `gui/Hangar.Core/Icd.cs` + `Kodlar.cs`
(GUI). İkisinin aynı olduğunu `gui/Hangar.Tests/IcdUyumTestleri.cs` her test çalışmasında C
başlıklarını okuyarak denetler.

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
| 1 | `TELEMETRY_ENABLE` | UDP 5001 telemetri akışı (F3). Açılışta **1**: kart PC dinlemese de yayınlar (dokümandaki deney 5, ICMP port unreachable) |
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
| +13 | heartbeat yaşı | ms, robotun son HEARTBEAT'inden beri (F3); 0xFFFF'te doyar, filoda olmayan robotta 0 |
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
durum IDLE. F3'ten itibaren robotlar kendi depolarında devriye gezer (konum, durum, z ve batarya
değişir); bkz. "UDP akışları".

Örnek tohumlar: **73** → 16 robot (7 tipin hepsi, depolarda 5 / 6 / 5); **12345** → 12 robot.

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
| 2–3 | `RNG_SEED` | 32 bit; 0 = donanım RNG | açılışta kullanılan tohum (donanım RNG'nin seçtiği) |

- FC16 **atomiktir**: yazılacak değerlerden biri geçersizse hiçbiri yazılmaz (exception 03).
- **`RNG_SEED` (F3):** okununca filonun **kullanılan** tohumunu verir. Karttakinden farklı bir değer
  yazılırsa filo o tohumla **hemen yeniden üretilir** (aynı tohum → aynı filo); 0 yazılırsa tohumu
  donanım RNG seçer ve register seçilen değeri gösterir. Aynı değeri yazmak filoyu değiştirmez.
- `RNG_SEED`'i **FC16 ile tek istekte** yazın. FC06 ile yarımları ayrı yazılırsa ilk yazma
  (yeni üst + eski alt kelime) ara bir tohumla filoyu bir kez fazladan üretir.
- GUI'nin "Ayarları karta yaz" düğmesi yalnızca 0–1'i yazar; tohum ayrı düğmeyle (2–3) yazılır.
- Değerler RAM'dedir; kart resetlenince açılış değerlerine döner.
- 1000 `SECURE_REQ_LEN`, 1001–1070 `SECURE_REQ_DATA`: **F7**. F2'de bu adresler exception 02 verir.

## UDP akışları (F3)

| Port | Yön | İçerik |
|---|---|---|
| 5000 | PC → kart | UDP echo (yalnızca Debug derlemesi) |
| 5001 | kart → 192.168.10.1 | **TELEMETRY**: `TELEM_PERIOD_MS`'te bir (açılışta 100 ms → 10 Hz), `TELEMETRY_ENABLE` açıkken |
| 5002 | kart → 192.168.10.255 (yayın) | **otobüs aynası**: robotlar ve çekirdek arasındaki her otobüs mesajı |
| 5003 | kart → 192.168.10.1 | log (F5) |

Kart 5001–5003 akışlarını tek soketten (`NetTx` görevi, yerel port 5001) gönderir; kaynak port
her zaman 5001'dir (5000'deki debug echo'nun kendi soketi vardır). Windows'ta bu paketlerin uygulamaya ulaşması için ağ profili **Özel** olmalı ve
güvenlik duvarında UDP 5001–5003'e izin verilmeli (README, "PC kurulumu"). Wireshark ikisinden
bağımsız olarak paketleri görür (dokümandaki deney 9).

Çerçeve biçimi `hangar_types.h`'deki HANGAR çerçevesidir (SYNC `A5 5A`, VER `02`, …, CRC-16/CCITT-FALSE,
bütün alanlar big-endian). Wireshark'ta çözmek için: `wireshark/hangar.lua`.

### TELEMETRY (TYPE 02, SRC 01, DST 00)

Yük: filodaki her robot için 26 bayt, robot sırasıyla (16 robot → 416 bayt yük, 430 bayt çerçeve).
SEQ her periyotta bir artar (gönderme başarısız olsa da): PC'deki SEQ boşluğu kayıp paket sayısıdır.

| Ofset | Boy | Alan | Kodlama |
|---|---|---|---|
| 0 | 1 | id | 0x10 + *k* |
| 1 | 1 | durum | IDLE 0, MOVING 1, WORKING 2, CHARGING 3, FAULT 4, STOPPED 5 |
| 2 | 4 | x | int32, mm |
| 6 | 4 | y | int32, mm (koridor −4000) |
| 10 | 4 | z | int32, mm |
| 14 | 2 | vx | int16, mm/s |
| 16 | 2 | vy | int16, mm/s |
| 18 | 2 | vz | int16, mm/s |
| 20 | 1 | batarya | % |
| 21 | 1 | arıza | kod, 0 = yok |
| 22 | 2 | job_id | uint16 |
| 24 | 2 | job_epoch | uint16 |

Altın örnek (`tests/host/test_telemetri.c`, `gui/Hangar.Tests/CerceveTestleri.cs`):
`1A 01 0000A410 FFFFF060 000005DC FA24 0000 01F4 57 00 1234 0007` = robot 0x1A, MOVING,
x 42000, y −4000, z 1500, vx −1500, vy 0, vz 500, %87, arıza yok, iş 0x1234, epoch 7.

### Otobüs mesajları (UDP 5002'de aynalanır)

| Mesaj | TYPE | SRC → DST | Yük | Sıklık |
|---|---|---|---|---|
| HEARTBEAT | 01 | robot (10–1F) → 01 | 4 bayt: durum, batarya %, arıza, 0 | robot başına 100 ms'de bir |
| E-STOP | 7F | 01 → FF | 1 bayt: 00 = global | `ESTOP_ENGAGE` yazılınca bir kez |

Dokümandaki örnek E-STOP: `A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34` (SEQ 42).
HEARTBEAT'in SEQ'i robot başına ayrı sayaçtır. 16 robotla 5002'de ~160 çerçeve/s akar.

**Yönlendirme (DST):** FF → bütün robotlar; FA / FB / FC → A / B / C deposundaki robotlar;
10–1F → o robot; 00 (PC) ve 01 (STM32) → hiçbir robot. Her mesaj ayrıca 5002'ye aynalanır.
Doküman "her mesaj bütün inbox'lara" der; 16 robotun 10 Hz heartbeat'i (DST 01) her robotu
saniyede 160 kez uyandırıp 8'lik inbox'ları doldurmasın diye teslim DST'ye göre yapılır
(`firmware/App/net/bus_router.h`).

**E-STOP yolu:** `ESTOP_ENGAGE` yazılınca `SysEvents` olay grubundaki ESTOP biti kurulur ve FF
hedefli E-STOP mesajı otobüse konur. Robot mesajı alınca hemen, almasa bile bir sonraki 50 ms
adımında biti görüp durur (STOPPED, hız 0); E-STOP kalkana kadar yerinden kıpırdamaz, ama
heartbeat'i sürer.

## GUI'nin okuma planı (`gui/Hangar.Core/ModbusWorker.cs`)

| Sıklık | İstekler | İstek/s |
|---|---|---|
| 5 Hz | FC04 0–21 (1) + robot blokları (3) | 20 |
| 1 Hz | FC03 0–3, FC01 0–2, FC02 0–3, FC04 400–431, FC04 500–559 | 5 |
| yazmadan sonra | coil: sistem bloğu + coil + DI (3); ayar: FC03 0–3 (1) | — |

Toplam ~25 istek/s; kartın 100 istek/s sınırının dörtte biri. GUI ile `tools/modbus_test.py` aynı
anda çalışırsa ikisinin toplamı sınırı aşabilir ve exception 06 görülür (beklenen davranış).

Harita (F3) Modbus'a yük bindirmez: konumlar UDP 5001'den (10 Hz) gelir; Modbus'tan yalnızca robot
tipleri (drone simgesi için) kullanılır. UDP 5001'i aynı anda tek program dinleyebilir: GUI açıkken
`tools/telemetri_test.py` çalışmaz (ve tersi).
