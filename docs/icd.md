# HANGAR-3 ICD — Modbus TCP register haritası (F2), UDP akışları (F3) ve siparişler (F4)

Kaynak: sistem tasarım dokümanı, ICD bölümü (Modbus). Kod karşılıkları:
`firmware/App/net/regmap.h` (adresler), `firmware/App/proto/hangar_types.h` (durum kodları, çerçeve
tipleri), `firmware/App/net/telemetri.h` + `net_tx.h` (UDP), `firmware/App/net/bus.h` (F4 otobüs
yükleri), `firmware/App/dispatch/*.h` (F4 iş / sipariş / ürün kodları), `gui/Hangar.Core/Icd.cs` +
`Kodlar.cs` + `Harita.cs` (GUI). İkisinin aynı olduğunu `gui/Hangar.Tests/IcdUyumTestleri.cs` her test çalışmasında C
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
| 3 | `AUTO_RESTOCK` | **F4.** Açılışta **1**: bir ürün çeşidinin siparişe verilebilir stoğu bitince GİRİŞ kapısına o çeşitten 2 ürün gelir (en az 2 s arayla, kapıda bir çeşitten en fazla 2). 0 iken stoğu olmayan sipariş hemen `STOK_YOK` ile biter |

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
| 9 | `ACTIVE_JOBS` | iş tablosunda ASSIGNED / IN_PROGRESS iş sayısı (F4) |
| 10 | `PENDING_JOBS` | robot bekleyen (PENDING) iş sayısı (F4) |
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
| +6–7 | y | int32, mm (F4 haritası: bkz. "Dünya modeli") |
| +8–9 | z | int32, mm |
| +10 | batarya / arıza | üst bayt batarya %, alt bayt arıza kodu |
| +11 | job_id | 0 = iş yok |
| +12 | job_epoch | |
| +13 | heartbeat yaşı | ms, robotun son HEARTBEAT'inden beri (F3); 0xFFFF'te doyar, filoda olmayan robotta 0 |
| +14 | ürün | taşıdığı ürünün id'si, 0 = yok (F4) |
| +15 | hedef | gittiği hücrenin düğümü, 0xFFFF = yok (F4) |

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

**Filo (HNG-F-01, F4 kuralları):** açılışta 12–16 robot, tohumlu xorshift32 (tohum 0 → donanım RNG).
3 TASIYICI, 2 YUKLEYICI (TESLİM yerinin iki yuvasında), 1 KONTROL (kontrol istasyonunda), GEZGIN,
AGIR, HAZMAT ve SAYIM'dan birer tane; kalanlar rastgele hareketli tipte (TASIYICI iki kat olası).
Hareketli robotlar birbirinden farklı rastgele koridor hücrelerinin merkezinde (z = 0, batarya
%60–100); sabit robotlar (YUKLEYICI, KONTROL) %100. Depo, bulunulan hücreden gelir; durum IDLE.
F3'te robotlar devriye geziyordu; F4'te Dispatcher'ın verdiği işleri yapar, boşta park yerine,
bataryası %30'un altına düşünce şarja gider.

Örnek tohumlar: **73** → 16 robot; **12345** → 12 robot.

### Dünya modeli (F4)

Tasarım dokümanındaki 6 × 6 hücrelik (4 m) ayrı depolar ve y = −4000'deki transfer koridoru F4'te
şu haritayla değiştirildi (`firmware/App/fleet/harita.h`, GUI'de `Hangar.Core/Harita.cs`; ikisinin
aynı olduğunu `IcdUyumTestleri` denetler):

- Üç bitişik depo: A x 0–25 m, B 25–50 m, C 50–75 m; hepsi y 0–25 m. Hücre **2500 mm**, depo başına
  10 × 10 hücre. Depolar arasında duvar; A|B duvarında 3 geçit (satır 1, 4, 8), B|C'de 2 (satır 2, 7).
- **Düğüm** = (satır + 1) · 32 + (sütun + 1); sütun −1..30, satır −1..10 (dış halka dahil 384 düğüm).
  Hücre merkezi x = sütun · 2500 + 1250, y = satır · 2500 + 1250. 0xFFFF = düğüm yok.
- Özel hücreler (sütun, satır): GİRİŞ kapısı (−1, 5), kontrol istasyonu K (15, 5), iade rafı (17, 2),
  rampalar (24, 0) ve (25, 0), TESLİM yuvaları (24, −1) ve (25, −1). Her depoda 2 şarj istasyonu;
  park ve şarj yerleri tek komşulu ceplerdir.
- Raf seviyeleri z = 0 / 1500 / 3000 / 4500 mm. Ağır (> 25 kg) ve tehlikeli ürün en fazla 3000 mm'ye konur.
- Yer robotları koridorlardan, drone raf üstünden (z 6000 mm) geçer.

### Dispatcher özeti 600–647 (F4)

Sayaçlar açılıştan (ya da filo yeniden üretiminden) beri, 16 bit, 0xFFFF'te doyar.

| Adres | Ad | Anlam |
|---|---|---|
| 600 | `ORDERS_RECEIVED` | kabul edilen sipariş |
| 601 | `ORDERS_DELIVERED` | teslim edilen |
| 602 | `ORDERS_FAILED` | başarısız biten |
| 603 | `ORDERS_REJECTED` | reddedilen (tablo dolu, geçersiz) |
| 604 / 605 | teslim ArdaKargo / diğer kargo | ≤ 50 km ArdaKargo |
| 606 | aktif sipariş | henüz bitmemiş |
| 607 / 608 | atama / yeniden gönderim | TASK_ASSIGN ilk gönderim; 500 ms'de ACK gelmeyince tekrar |
| 609 | gönderim düşen | BusQueue dolu |
| 610 | alarm | 30 s'den uzun PENDING / SUSPENDED kalan iş (dokuman) |
| 611 / 612 | ürün girişi: komutla / otomatik | |
| 613 | en uzun bekleme | s, bir işin PENDING / SUSPENDED'da en uzun kaldığı süre (oluşturulduğundan beri) |
| 614 | `KOMUT_SAYACI` | Dispatcher'ın işlediği komut; komutun işlendiğini anlamak için |
| 615 | son sipariş | son kabul edilen siparişin id'si |
| 616 | son sonuç | son komutun sonucu: YOK 0, TAMAM 1, DOLU 2, GECERSIZ 3 |
| 617 | otomatik stok | `AUTO_RESTOCK` |
| 618 | `CMD_QUEUE_DROPS` | CmdQueue dolu: komut atıldı |
| 619 | rampa boş | DockSem (en çok 2) |
| 620–622 | şarj boş A, B, C | ChargeSem (her biri en çok 2) |
| 623–628 | ürün: aktif, rafta, taşınan, kontrolde, rampada, girişte | |
| 629 | K dolu | kontrol tablası: duran + ayrılan (en çok 4) |
| 630 | `ENV_TUTARLI` | 1: envanter tutarlı (gelen = aktif + sevk + iade; raf / K / rampa / giriş tabloları ürünlerle bire bir) |
| 631 / 632 / 633 | gelen ürün / iade / bozuk bildirimi | gelen = başlangıç + giriş |
| 634 / 635 | kilit zaman aşımı / **kilit sırası ihlali** | 10 ms'de alınamayan kilit; sıra ihlali her zaman 0 olmalı |
| 636 | kaynak red | semafor boş: alınamadı (bloklamaz, sonra yeniden) |
| 637 | fencing red | epoch uyuşmadı: robotun eski işe yazması reddedildi |
| 638 | rezervasyon engellenen | başka robotun hücresine takılan deneme |
| 639 | askıya alınan | robotun preemption isteğini kabul edip SUSPENDED yaptığı iş |
| 640–645 | stok | çeşit başına siparişe verilebilir ürün (raf + kapı) |
| 646 | yaşlanma | bekleyen işlerin yaşlanmayla kazandığı öncelik kademesi (toplam) |
| 647 | en uzun HAZMAT bekleme | s, temel önceliği HAZMAT olan işin PENDING / SUSPENDED en uzun beklemesi |

**Yaşlanma ve preemption (F4):** PENDING / SUSPENDED iş oluşturulduğundan beri her 30 s'de bir
öncelik kademesi kazanır, en çok HAZMAT (1) kademesine kadar (TAHLIYE 0 güvenliğe ayrılmış).
Atama sırası: etkin öncelik, eşitse temel öncelik (yaşlanan normal iş HAZMAT işinin önüne geçmez),
nadir yetenek, siparişe bağlı iş (ikisi de yaşlıysa atlanır), en eski. Uygun robot yoksa ve işin
temel önceliği süren bir işinkinden yüksekse Dispatcher o işin robotuna task notification ile
"işini bırak" der; ürünü henüz almamış robot bir sonraki güvenli noktada (hücre merkezi, çatal
aşağıda) işi bırakır (TASK_DONE sonucu ASKIYA 7), iş SUSPENDED olur ve yeniden atanır. Ürün
robottaysa istek reddedilir; robot 15 s'de kabul etmezse ya da bekleyen iş başka robot bulursa
istek geri alınır. Sabit istasyon işleri (INSPECT, LOAD) ve iki kez askıya alınmış iş kesilmez.

### Sipariş tablosu 650–761 (F4)

16 yuva (aktif + son bitenler), yuva *i* = 650 + 7·*i*; tek istekte okunur (112 register).

| Ofset | İçerik | Kodlama |
|---|---|---|
| +0 | id | 0 = boş yuva |
| +1 | sku / durum | üst bayt sku, alt bayt durum |
| +2 | adım / neden | üst bayt adım, alt bayt başarısızlık nedeni |
| +3 | km | |
| +4 | ürün | ayrılan ürün, 0 = yok |
| +5 | kargo / hasar | üst bayt kargo (YOK 0, ArdaKargo 1, diğer 2), alt bayt bozuk çıkan ürün sayısı |
| +6 | süre | s; alındığından beri, bittiyse toplam |

**Sipariş durumu:** BOS 0, ALINDI 1, STOK_BEKLIYOR 2, HAZIRLANIYOR 3, TESLIM_EDILDI 4, BASARISIZ 5.
**Adım:** SEC 0, PICK 1, INSPECT 2, TRANSFER 3, LOAD 4, BITTI 5.
**Neden:** YOK 0, STOK_YOK 1 (stok yok ya da 5 dk'da gelmedi), ZAMAN_ASIMI 2 (ayrılmış, F4'te
kullanılmıyor), DENEME 3 (adımın işi 5 kez başarısız).

**SKU (F4):** Elektronik 0 (5 kg), Gıda 1 (12 kg), Kimyasal 2 (15 kg, tehlikeli: HAZMAT taşır),
Makine parçası 3 (40 kg, ağır: HEAVY taşır), Tekstil 4 (3 kg), Yedek parça 5 (20 kg).

### Ürün tablosu 800–927 (F4)

32 yuva, yuva *i* = 800 + 4·*i*; iki istekte okunur (800–924, 925–927).

| Ofset | İçerik | Kodlama |
|---|---|---|
| +0 | id | 0 = boş yuva |
| +1 | sku / durum | üst bayt sku, alt bayt durum: YOK 0, RAFTA 1, TASINIYOR 2, KONTROLDE 3, RAMPADA 4, GIRISTE 5 |
| +2 | düğüm | bulunduğu hücre; taşınırken 0xFFFF |
| +3 | bayrak / tutan | üst bayt görünür bayraklar (0x02 bozuk olduğu biliniyor, 0x04 paketli), alt bayt taşıyan robot |

Ürünün gerçek bozukluğu arayüze gitmez; yalnızca tarayan robotun bildirdiği ya da kontrol
istasyonunun bulduğu bozukluk (0x02) görünür.

### İş tablosu 1200–1584 (F4)

1200 = listelenen iş sayısı *n*; ardından boş olmayan işler tablodaki sırayla, iş *j* = 1201 + 6·*j*
(*j* = 0..63). GUI önce 1200–1324'ü okur, *n* > 20 ise kalanını (en çok 4 istek).

| Ofset | İçerik | Kodlama |
|---|---|---|
| +0 | id | |
| +1 | tür / durum | üst bayt tür, alt bayt durum |
| +2 | sahip / öncelik | üst bayt sahip robot (0 = yok); alt bayt: üst 4 bit temel öncelik, alt 4 bit etkin (yaşlanmış) öncelik |
| +3 | sipariş | 0 = siparişsiz (yerleştirme, iade, devriye) |
| +4 | ürün | |
| +5 | yaş | s, oluşturulduğundan beri |

**İş türü:** PICK 1, INSPECT 2, TRANSFER 3, LOAD 4, COUNT 5, RESCUE 6 (F6), CHARGE 7, EVAC 8 (F5),
IADE 9, YERLESTIR 10. **Durum (doküman):** BOS 0, PENDING 1, ASSIGNED 2, IN_PROGRESS 3,
SUSPENDED 4, DONE 5, FAILED 6. **Öncelik:** TAHLIYE 0, HAZMAT 1, NORMAL 2, SAYIM 3.

### Sonraki fazların blokları (okunabilir, hepsi 0)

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
| 10 | `ORDER_SKU` | 0–5 (F4) | 0 |
| 11 | `ORDER_KM` | 1–2000 (F4) | 10 |
| 12 | `COMMAND` | SIPARIS 1, URUN_GETIR 2 (F4); her zaman 0 okunur | 0 |

- FC16 **atomiktir**: yazılacak değerlerden biri geçersizse hiçbiri yazılmaz (exception 03).
- **`RNG_SEED` (F3):** okununca filonun **kullanılan** tohumunu verir. Karttakinden farklı bir değer
  yazılırsa filo o tohumla **hemen yeniden üretilir** (aynı tohum → aynı filo); 0 yazılırsa tohumu
  donanım RNG seçer ve register seçilen değeri gösterir. Aynı değeri yazmak filoyu değiştirmez.
- `RNG_SEED`'i **FC16 ile tek istekte** yazın. FC06 ile yarımları ayrı yazılırsa ilk yazma
  (yeni üst + eski alt kelime) ara bir tohumla filoyu bir kez fazladan üretir.
- GUI'nin "Ayarları karta yaz" düğmesi yalnızca 0–1'i yazar; tohum ayrı düğmeyle (2–3) yazılır.
- **Sipariş komutu (F4):** 10–12 **FC16 ile tek istekte** yazılır: `[sku, km, 1]` sipariş verir,
  `[sku, km, 2]` GİRİŞ kapısına o çeşitten bir ürün getirir (km yok sayılır). ModbusSrv komutu
  CmdQueue'ya (16 × 64 B) koyar; Dispatcher en geç 50 ms sonra işler. Sonuç özet bloğunda:
  `KOMUT_SAYACI` (614) artar, `son sonuç` (616) TAMAM / DOLU / GECERSIZ olur, kabul edilen
  siparişin id'si `son sipariş`te (615). Kuyruk doluysa komut atılır ve `CMD_QUEUE_DROPS` (618)
  artar. Sipariş tablosu doluyken (16 yuvanın hepsi aktif) sonuç DOLU'dur; sonra yeniden denenir.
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
| 6 | 4 | y | int32, mm |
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
| TASK_ASSIGN | 20 | 01 → robot | 22 bayt, aşağıda | atamada; ACK 500 ms'de gelmezse tekrar (en çok 4 gönderim) |
| TASK_ACK | 21 | robot → 01 | 6 bayt: iş, epoch, kabul (1 / 0), neden (iş sonucu kodu) | her TASK_ASSIGN'a |
| PROGRESS | 23 | robot → 01 | 9 bayt: iş, epoch, tamamlanan adım, işlem, düğüm, batarya % | işin her adımı bitince |
| MOVE_PKG | 30 | robot → 01 | 7 bayt: ürün, eylem (AL 1, BIRAK 2), düğüm, z (int16) | ürün alınıp bırakılınca |
| TASK_DONE | 22 | robot → 01 | 7 bayt: iş, epoch, sonuç, ürün | iş bitince ya da başarısız olunca |
| INVENTORY | 60 | robot → 01 | 5 bayt: ürün, olay, düğüm | tarayan robot bozuk ürün görünce (olay 1) |
| ORDER_STATUS | 11 | 01 → 00 | 11 bayt: sipariş, durum, adım, neden, kargo, ürün, iş, sku | siparişin durumu / adımı değişince |

Dokümandaki örnek E-STOP: `A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34` (SEQ 42).
HEARTBEAT'in SEQ'i robot başına ayrı sayaçtır. 16 robotla 5002'de ~160 çerçeve/s akar; F4 iş
mesajları buna saniyede birkaç çerçeve ekler.

**F4 yükleri** (`firmware/App/net/bus.h`; 16 bit alanlar big-endian; "iş" ve "epoch" uint16):

| TASK_ASSIGN ofset | Boy | Alan |
|---|---|---|
| 0 / 2 | 2 / 2 | iş, epoch |
| 4 / 5 | 1 / 1 | tür (iş türü kodu), öncelik |
| 6 | 2 | ürün |
| 8 / 10 | 2 / 2 | kaynak düğüm, hedef düğüm |
| 12 / 14 | 2 / 2 | kaynak z, hedef z (int16, mm) |
| 16 / 18 / 20 | 2 / 2 / 2 | sipariş, req_caps, km |

- **İş sonucu (TASK_DONE sonucu, TASK_ACK nedeni):** TAMAM 0, HASARLI 1 (INSPECT: ürün bozuk),
  YOL_YOK 2, URUN_YOK 3, KAYNAK_YOK 4 (DockSem / rampa yuvası yok), MESGUL 5, YETENEK 6,
  ASKIYA 7 (Dispatcher isteğiyle bırakıldı, iş SUSPENDED; yalnızca TASK_DONE).
- **PROGRESS işlemi:** GIT 1, Z 2, BEKLE 3, AL 4, BIRAK 5, KONTROL 6, SEVK 7, SARJ 8, KALK 9, IN 10.
- **INVENTORY olayı:** BOZUK_BILDIRIM 1, GIRIS 2, SEVK_ARDA 3, SEVK_BASKA 4, IADE 5, KONTROL_BOZUK 6.
  F4'te kabloya yalnızca robotların bozuk bildirimi (1) çıkar; diğerleri ayrılmıştır.
- **Fencing:** robot yalnızca kendi işine, TASK_ASSIGN'daki epoch'la yazar. İş başka robota
  devredilince epoch artar ve eski sahibin geç kalan ACK / PROGRESS / DONE'u reddedilir
  (`fencing red`, 637).
- ORDER_NEW (10) kabloya çıkmaz: ModbusSrv → Dispatcher komutu CmdQueue'dan geçer.
- Wireshark: `wireshark/hangar.lua` bu yüklerin hepsini alanlarına ayırır (ör. `hangar.is.id == 233`,
  `hangar.sip.durum == 4`).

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
| 1 Hz | FC03 0–3, FC01 0–3, FC02 0–3, FC04 400–431, FC04 500–559 | 5 |
| 2 Hz (F4) | FC04 600–647, 650–761, ürünler 800–924 + 925–927, iş tablosu 1200–1324 (+ en çok 3) | 10–14 |
| yazmadan sonra | coil: sistem bloğu + coil + DI (3); ayar: FC03 0–3 (1); sipariş: 600–647 (1) | — |

Toplam ~35–40 istek/s; kartın 100 istek/s sınırının yarısından az. GUI ile bir test betiği aynı
anda çalışırsa ikisinin toplamı sınırı aşabilir ve exception 06 görülür (beklenen davranış;
`tools/siparis_test.py` ~12 istek/s okur, GUI ile birlikte çalışabilir).

Harita (F3) Modbus'a yük bindirmez: konumlar UDP 5001'den (10 Hz) gelir; Modbus'tan yalnızca robot
tipleri (drone simgesi için) kullanılır. UDP 5001'i aynı anda tek program dinleyebilir: GUI açıkken
`tools/telemetri_test.py` çalışmaz (ve tersi).
