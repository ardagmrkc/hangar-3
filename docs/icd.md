# HANGAR-3 ICD — Modbus TCP register haritası (F2), UDP akışları (F3), siparişler (F4), fault / log / modlar (F5), arıza devri (F6), güvenli posta kutusu ve GMAC (F7)

Kaynak: sistem tasarım dokümanı, ICD bölümü (Modbus). Kod karşılıkları:
`firmware/App/net/regmap.h` (adresler), `firmware/App/proto/hangar_types.h` (durum kodları, çerçeve
tipleri), `firmware/App/net/telemetri.h` + `net_tx.h` (UDP), `firmware/App/net/bus.h` (F4 otobüs
yükleri), `firmware/App/dispatch/*.h` (F4 iş / sipariş / ürün kodları), `firmware/App/diag/fault_kayit.h`,
`log_kayit.h`, `enjeksiyon.h`, `firmware/App/safety/modlar.h` (F5), `firmware/App/sec/oturum.h`,
`posta_kutusu.h`, `kripto.h` (F7), `gui/Hangar.Core/Icd.cs` + `Kodlar.cs` + `Harita.cs` + `Tani.cs` +
`Log.cs` + `PostaKutusu.cs` + `TelemetriDogrulayici.cs` (GUI). İkisinin aynı olduğunu `gui/Hangar.Tests/IcdUyumTestleri.cs` her test çalışmasında C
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
| 02 | ILLEGAL DATA ADDRESS | adres aralığı tanımlı bir bloğun dışına taşıyor (bloklar arası boşluk dahil; bitişik iki blok da tek istekte okunamaz). **F7:** komut register'larını (HR 2–3, 10–12, 20–22) düz Modbus'tan yazma |
| 03 | ILLEGAL DATA VALUE | adet 0 / sınır üstü, bayt sayısı tutarsız, değer aralık dışı, FC05 değeri 0xFF00/0x0000 değil, E-STOP'u Modbus'tan kaldırma denemesi. **F7:** posta kutusu isteği biçimsiz, etiketi tutmuyor ya da tekrar (replay) |
| 06 | SLAVE DEVICE BUSY | 100 istek/s sınırı aşıldı |
| 0B | GATEWAY TARGET FAILED TO RESPOND | Unit ID ≠ 1 |

Denetim sırası: hız sınırı (06) → Unit ID (0B) → fonksiyon (01) → uzunluk / adet (03) → adres (02) →
değer (03). Bozuk MBAP (protocol id ≠ 0, uzunluk 2..254 dışında) cevapsız kalır ve bağlantı kapatılır.

## Coil'ler (FC01 oku, FC05 yaz)

| Adres | Ad | Anlam |
|---|---|---|
| 0 | `ESTOP_ENGAGE` | 1 yazmak E-STOP'u kurar (şifresiz, HNG-S-02). **0 yazmak E-STOP'u kaldırmaz**: kuruluyken 0 → exception 03. **F7:** yalnızca posta kutusundan, kimliği doğrulanmış `ESTOP` (7F) işlem 0 ile ya da kart resetiyle kalkar |
| 1 | `TELEMETRY_ENABLE` | UDP 5001 telemetri akışı (F3). Açılışta **1**: kart PC dinlemese de yayınlar (dokümandaki deney 5, ICMP port unreachable) |
| 2 | `LOG_STREAM_ENABLE` | **F5.** UDP 5003 log akışı (LOG_RECORD). Açılışta **1**. 0 iken kayıtlar yine kara kutuya yazılır, yalnızca ağa çıkmaz |
| 3 | `AUTO_RESTOCK` | **F4.** Açılışta **1**: bir ürün çeşidinin siparişe verilebilir stoğu bitince en boş GİRİŞ kapısına o çeşitten 2 ürün gelir (en az 2 s arayla, üç kapıda bir çeşitten toplam en fazla 15). 0 iken stoğu olmayan sipariş hemen `STOK_YOK` ile biter |

## Discrete input'lar (FC02)

| Adres | Ad | Kaynak |
|---|---|---|
| 0 | `ESTOP_ACTIVE` | `SYSTEM_STATE == ESTOP` |
| 1 | `ANY_FAULT` | filodaki (ilk `ROBOT_COUNT`) herhangi bir robotun durumu FAULT |
| 2 | `SECURE_SESSION_READY` | **F7.** Oturum anahtarı türetildi (PSK + SESSION_ID). 0 iken posta kutusu her isteği reddeder (exception 03) |
| 3 | `LAST_BOOT_WAS_FAULT` | **F5.** Açılışta `.noinit_dtcm`'de geçerli fault kaydı bulundu (tip 1–7). Kayıt 400–431'e kopyalanır |

## Input register'lar (FC04)

### Sistem bloğu 0–21 (GUI tek istekte okur)

| Adres | Ad | Not |
|---|---|---|
| 0 | `FW_VERSION` | `0x0200` |
| 1 | `SYSTEM_STATE` | INIT 0, RUN 1, ESTOP 2, SAFE 3 **(F2)**. Açılışta INIT, Modbus sunucusu dinlemeye başlayınca RUN, E-STOP'ta ESTOP. **F5:** art arda 3 fault / IWDG resetinden sonra SAFE (robotlar ve Dispatcher başlatılmaz; Modbus, telemetri ve log çalışır) |
| 2–3 | `UPTIME_S` | 32 bit, saniye |
| 4 | `ROBOT_COUNT` | 12–16 (HNG-F-01); **F6:** 15–16 (12–13 işletme + 3 SERVIS) |
| 5–7 | `DEPOT_MODE` A, B, C | NORMAL 0, YANGIN 1, SIZINTI 2, BAKIM 3 **(F2)** |
| 8 | `CPU_LOAD_PERMILLE` | binde; **F5:** Monitor görevi 1 s'de bir, FreeRTOS çalışma süresi istatistiğinden (IDLE payı) |
| 9 | `ACTIVE_JOBS` | iş tablosunda ASSIGNED / IN_PROGRESS iş sayısı (F4) |
| 10 | `PENDING_JOBS` | robot bekleyen (PENDING) iş sayısı (F4) |
| 11 | `LOG_DROPS` | **F5.** LogQueue dolu olduğu için atılan log kaydı (16 bitte doyar; 32 bitlik değer 452–453'te) |
| 12 | `NET_POLICED_DROPS` | hız sınırı yüzünden reddedilen istek (16 bit, taşar) |
| 13 | `MIN_FREE_NET_BUFFERS` | açılıştan beri en az boş ağ tamponu (24 tampon var) |
| 14–17 | `SESSION_ID` | 64 bit, her açılışta donanım RNG'den yeni; değişmesi kartın yeniden başladığını gösterir |
| 18 | `LAST_RESET_CAUSE` | POR 0, PIN 1, IWDG 2, SW 3, FAULT 4 **(F2)**. `RCC_RSR`'den; öncelik IWDG/WWDG > SW > POR/BOR > PIN. **F5:** yazılım reseti geçerli fault kaydıyla geldiyse FAULT. Bayraklar okunduktan sonra RMVF ile temizlenir |
| 19 | — | ayrılmış, 0 |
| 20–21 | `BUILD_HASH` | **F5.** 32 bit: derlemenin git kısa özeti (`git rev-parse --short=8 HEAD`). IAR ön derleme adımı (`firmware/EWARM/build_info.bat`) `firmware/Core/Inc/build_info.h`'yi yazar; flash'taki `hng_build_hash` sembolü. GUI bunu seçilen ELF'teki sembolle karşılaştırır |

### Robot blokları 100–355 (robot *k*: 100 + 16·*k*, *k* = 0..15)

GUI üç istekte okur: 100–224 (125), 225–349 (125), 350–355 (6). Filoda olmayan robotların blokları 0'dır.

| Ofset | İçerik | Kodlama |
|---|---|---|
| +0 | id / tip | üst bayt id (0x10 + *k*), alt bayt tip |
| +1 | depo / durum | üst bayt depo (A 0, B 1, C 2), alt bayt durum |
| +2 | caps | yetenek bitleri |
| +3 | eff_caps | etkin yetenekler = caps & caps_override & mode_mask[depo modu] (F5; robot her adımda, 2 ms'de bir hesaplar) |
| +4–5 | x | int32, mm (üst kelime önce) |
| +6–7 | y | int32, mm (F4 haritası: bkz. "Dünya modeli") |
| +8–9 | z | int32, mm |
| +10 | batarya / arıza | üst bayt batarya %, alt bayt arıza kodu (F6: YOK 0, MOTOR 1, BATARYA 2; COMM 3'teki robot susar, kaydı arızadan önceki haliyle donar; TAKILI 4 kayda yazılmaz, kalıcıysa iki toparlama denemesinden sonra FAULT ile yazılır; bkz. "Arıza devri") |
| +11 | job_id | 0 = iş yok |
| +12 | job_epoch | |
| +13 | heartbeat yaşı | ms, robotun son HEARTBEAT'inden beri (F3); 0xFFFF'te doyar, filoda olmayan robotta 0 |
| +14 | ürün | taşıdığı ürünün id'si, 0 = yok (F4) |
| +15 | hedef | gittiği hücrenin düğümü, 0xFFFF = yok (F4) |

**Robot tipleri (F2):** GEZGIN 0, TASIYICI 1, AGIR 2, HAZMAT 3, SAYIM 4, KONTROL 5, YUKLEYICI 6;
**F6:** SERVIS 7 (arızalı robotu yerinde onarır, iş almaz).

**Yetenek bitleri (F2):** MOVE 0x001, SCAN 0x002, DETECT 0x004, CARRY 0x008, HEAVY 0x010,
HAZMAT 0x020, COUNT 0x040, INSPECT 0x080, LOAD 0x100; **F6:** SERVIS 0x200.

| Tip | caps |
|---|---|
| GEZGIN | MOVE \| SCAN \| DETECT (0x0007) |
| TASIYICI | MOVE \| SCAN \| CARRY (0x000B) |
| AGIR | MOVE \| CARRY \| HEAVY (0x0019) |
| HAZMAT | MOVE \| SCAN \| DETECT \| CARRY \| HAZMAT (0x002F) |
| SAYIM | MOVE \| SCAN \| COUNT (0x0043) |
| KONTROL | SCAN \| INSPECT (0x0082) |
| YUKLEYICI | CARRY \| LOAD (0x0108) |
| SERVIS (F6) | MOVE \| SERVIS (0x0201) |

> Doküman tutarsızlığı: dokümanın tip tablosunda YUKLEYICI'nin yetenekleri CARRY | LOAD
> (MOVE yok, v_max 500 mm/s), ama aynı doküman "CARRY, MOVE gerektirir" kuralını koyuyor.
> **F5 kararı:** kural (`caps_valid`) yalnızca CAPS_OVERRIDE ile gelen **maskeye** uygulanır;
> fabrika yetenekleri tablodaki gibi kalır. YUKLEYICI rampadaki sabit istasyondur, MOVE'u yoktur.

**Robot durumları (F2):** IDLE 0, MOVING 1, WORKING 2, CHARGING 3, FAULT 4, STOPPED 5.

**Filo (HNG-F-01, F4 kuralları):** açılışta 12–16 robot, tohumlu xorshift32 (tohum 0 → donanım RNG).
3 TASIYICI, 2 YUKLEYICI (TESLİM yerinin iki yuvasında), 1 KONTROL (kontrol istasyonunda), GEZGIN,
AGIR, HAZMAT ve SAYIM'dan birer tane; kalanlar rastgele hareketli tipte (TASIYICI iki kat olası).
Hareketli robotlar birbirinden farklı rastgele koridor hücrelerinin merkezinde (z = 0, batarya
%60–100); sabit robotlar (YUKLEYICI, KONTROL) %100. Depo, bulunulan hücreden gelir; durum IDLE.
F3'te robotlar devriye geziyordu; F4'te Dispatcher'ın verdiği işleri yapar, boşta park yerine,
bataryası %30'un altına düşünce şarja gider.

**F6:** işletme filosu en çok 13 robottur (12–16 çekilir, 13'te kesilir; 13 ve altı F4 ile aynı
filo). Ardına son üç kimlikle 3 SERVIS robotu eklenir: depo A, B, C'ye birer tane, deponun servis
park yerinde (o deponun son park hücresi, üst sıra), %100. Servis robotları rastgelelik tüketmez;
yalnızca kendi park yerlerinde durur, diğer robotlar o hücrelere park etmez.

Örnek tohumlar: **73** → 16 robot (13 + 3 SERVIS); **12345** → 15 robot (12 + 3 SERVIS).

### Dünya modeli (F4)

Tasarım dokümanındaki 6 × 6 hücrelik (4 m) ayrı depolar ve y = −4000'deki transfer koridoru F4'te
şu haritayla değiştirildi (`firmware/App/fleet/harita.h`, GUI'de `Hangar.Core/Harita.cs`; ikisinin
aynı olduğunu `IcdUyumTestleri` denetler):

- Üç bitişik depo: A x 0–25 m, B 25–50 m, C 50–75 m; hepsi y 0–25 m. Hücre **2500 mm**, depo başına
  10 × 10 hücre. Depolar arasında duvar; A|B duvarında 3 geçit (satır 1, 4, 8), B|C'de 2 (satır 2, 7).
- **Düğüm** = (satır + 1) · 32 + (sütun + 1); sütun −1..30, satır −1..10 (dış halka dahil 384 düğüm).
  Hücre merkezi x = sütun · 2500 + 1250, y = satır · 2500 + 1250. 0xFFFF = düğüm yok.
- Özel hücreler (sütun, satır): üç GİRİŞ kapısı G1 (−1, 2), G2 (−1, 5), G3 (−1, 8) — kapı başına en
  fazla 30 bekleyen ürün, yeni ürün en boş kapıya (eşitlikte G1) gelir —, kontrol istasyonu K (15, 5), iade rafı (17, 2),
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
| 638 | rezervasyon engellenen | başka robotun ayırdığı park / şarj yerini alamayan deneme (F8'den beri robotlar yolda hücre ayırmaz) |
| 639 | askıya alınan | robotun preemption isteğini kabul edip SUSPENDED yaptığı iş |
| 640–645 | stok | çeşit başına siparişe verilebilir ürün (raf + kapı) |
| 646 | yaşlanma | bekleyen işlerin yaşlanmayla kazandığı öncelik kademesi (toplam) |
| 647 | en uzun HAZMAT bekleme | s, temel önceliği HAZMAT olan işin PENDING / SUSPENDED en uzun beklemesi |

**Yaşlanma ve preemption (F4):** PENDING / SUSPENDED iş oluşturulduğundan beri her 30 s'de bir
öncelik kademesi kazanır, en çok HAZMAT (1) kademesine kadar (TAHLIYE 0 güvenliğe ve F6'dan beri
kurtarma işine ayrılmış).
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
kullanılmıyor), DENEME 3 (adımın işi 5 kez başarısız), DEVIR 4 (F6: işin robotu 3 kez arızalandı).

**SKU (F4):** Elektronik 0 (5 kg), Gıda 1 (12 kg), Kimyasal 2 (15 kg, tehlikeli: HAZMAT taşır),
Makine parçası 3 (40 kg, ağır: HEAVY taşır), Tekstil 4 (3 kg), Yedek parça 5 (20 kg).

### Ürün tablosu 800–1199 (F4)

100 yuva, yuva *i* = 800 + 4·*i*; dört istekte okunur (800–899, 900–999, 1000–1099, 1100–1199).
Eskiden 32 yuvaydı (800–927); üç giriş kapısı × 30 ürün için 100'e çıkarıldı (15.12.2026). Blok iş
tablosuna (1200) bitişiktir; 1199–1200'ü birlikte okuyan istek exception 02 alır.

| Ofset | İçerik | Kodlama |
|---|---|---|
| +0 | id | 0 = boş yuva |
| +1 | sku / durum | üst bayt sku, alt bayt durum: YOK 0, RAFTA 1, TASINIYOR 2, KONTROLDE 3, RAMPADA 4, GIRISTE 5, YERDE 6 (F5 YANGIN: taşıyıcı bulunduğu hücreye bıraktı), ARIZADA 7 (F6: arızalı robotun üstünde) |
| +2 | düğüm | bulunduğu hücre; taşınırken 0xFFFF; ARIZADA: arızalı robotun hücresi |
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

**İş türü:** PICK 1, INSPECT 2, TRANSFER 3, LOAD 4, COUNT 5, RESCUE 6 (F6: arızalı robotun
üstündeki ürünü alıp işin hedefine götürür; öncelik TAHLIYE 0), CHARGE 7, EVAC 8 (F5), IADE 9, YERLESTIR 10. **Durum (doküman):** BOS 0, PENDING 1, ASSIGNED 2, IN_PROGRESS 3,
SUSPENDED 4, DONE 5, FAILED 6. **Öncelik:** TAHLIYE 0, HAZMAT 1, NORMAL 2, SAYIM 3.

### Fault kaydı 400–431 (F5, `FAULT_RECORD`)

Açılışta `.noinit_dtcm`'deki kayıt (magic `0xFA017EAD` + CRC) geçerliyse buraya kopyalanır ve
magic silinir; kart bir sonraki resette aynı kaydı yeniden görmez. Kayıt yoksa blok 0'dır.
32 bit alanlar iki register, üst kelime önce (ofsetler `FREG_*`, `fault_kayit.h`).

| Ofset | Alan | Not |
|---|---|---|
| 0 | tip | YOK 0, HARD 1, MEM 2, BUS 3, USAGE 4, ASSERT 5, STACK_OVF 6, IWDG 7 |
| 1 | ardışık | art arda fault / IWDG reseti (3 → SAFE). POR ve RESET düğmesi sıfırlar; 60 s başarılı çalışma da |
| 2–3 | PC | istisna çerçevesindeki PC. ASSERT: `fault_assert`'in dönüş adresi (çağıran satır = PC−1). STACK_OVF / IWDG: 0 |
| 4–5 | LR | istisna çerçevesindeki LR |
| 6–7 | CFSR | MMFSR (bit 0–7), BFSR (8–15), UFSR (16–31) |
| 8–9 | HFSR | FORCED (bit 30): yapılandırılabilir fault HardFault'a yükseldi |
| 10–11 | MMFAR | yalnızca CFSR.MMARVALID (bit 7) 1 ise geçerli |
| 12–13 | BFAR | yalnızca CFSR.BFARVALID (bit 15) 1 ise geçerli |
| 14–15 | WDG maskesi | IWDG: check-in yapmayan slotlar (aşağıdaki slot tablosu) |
| 16–17 | tick | fault anı, ms (`xTaskGetTickCount`) |
| 18–19 | satır | ASSERT: `__LINE__` |
| 20–27 | görev | 16 karakter, register başına 2 (üst bayt önce), sonu 0. IWDG: ilk takılan slotun adı ya da açlıkta o an çalışan görev |
| 28–29 | xPSR | bit 0–8 sıfır değilse fault bir kesmede oldu |
| 30–31 | EXC_RETURN | bit 2: 1 PSP (görev), 0 MSP (kesme / çekirdek); bit 4: 0 ise FPU çerçevesi |

**Dosya adı register'larda yoktur** (`__FILE__` flash'ta bir göstericidir). GUI dosya:satırı PC'den
(ASSERT'te PC−1, NULL fonksiyon çağrısında LR) `arm-none-eabi-addr2line -e nefes_led.out -f -C`
ile çözer; bunun için kartta çalışan derlemenin ELF'i gerekir (BUILD_HASH'ler aynı olmalı).
ASSERT'te satır numarası kayıtta doğrudan vardır.

### Güvenlik bloğu 440–471 (F5)

| Ofset | Ad | Not |
|---|---|---|
| 0 | `SON_KOMUT` | son sistem komutu (HR 20) |
| 1 | `SON_SONUC` | YOK 0, TAMAM 1, RED 2 (NACK), DEGISMEDI 3 (zaten öyleydi), DOLU 4 (SafetyQueue dolu, tekrar deneyin) |
| 2 | `KOMUT_SAYACI` | işlenen sistem komutu; artması sonucun hazır olduğunu gösterir |
| 3 | `CAPS_RED` | reddedilen CAPS_OVERRIDE |
| 4 | `ESTOP_KAYNAK` | YOK 0, BUTON 1 (PC13), MODBUS 2 |
| 5 | `ESTOP_SAYISI` | açılıştan beri |
| 6 | `ARDISIK` | ardışık fault / IWDG reseti (fault kaydındakiyle aynı sayaç) |
| 7 | `GUVENLI_MOD` | 1: kart SAFE modda açıldı |
| 8 | `KORUNAN_KAYIT` | kara kutuda döküm bekleyen kayıt (önceki çalışmanın, en çok 256) |
| 9 | `LOG_SEQ` | son log kaydının seq'i |
| 10–11 | `LOG_KAYIT` | kara kutuya yazılan kayıt |
| 12–13 | `LOG_DROPS` | 32 bit |
| 14 | `LOG_CERCEVE` | gönderilen LOG_RECORD çerçevesi |
| 15 | `ENJEKSIYON` | 1: bu derlemede FAULT_INJECT açık (IAR Debug) |
| 16–31 | `CAPS_OVERRIDE` | robot *k*'nin kısıtlama maskesi (0xFFFF = kısıtlama yok) |

### Arıza devri bloğu 1600–1631 (F6)

Sayaçlar açılıştan (ya da filo yeniden üretiminden) beri, 16 bit, 0xFFFF'te doyar; tek istekte
okunur. Kurallar: "Arıza devri (F6)".

| Adres | Ad | Anlam |
|---|---|---|
| 1600 | `ROBOT_ARIZA` | Dispatcher'ın tespit ettiği robot arızası |
| 1601 | `KIRA_DOLDU` | kirası dolan iş (TAKILI robot) |
| 1602 | `DEVIR` | yeni robota atanan devredilmiş iş (`FAILOVER` logu) |
| 1603 | `KURTARMA` | ürün arızalı robotun üstündeydi: iş RESCUE'ya döndü |
| 1604 | `DEVIR_TAMAM` | ürün zaten hedefteydi: iş tamam sayıldı (tam bir kez) |
| 1605 | `DEVIR_BASARISIZ` | üçüncü arızada iş FAILED (sonuç DEVIR) |
| 1606 | `ROBOT_DONEN` | onarılıp yeniden aday sayılan robot |
| 1607 | `SON_DEVIR_MS` | son devrin tespitten yeni atamaya süresi, ms |
| 1608 | `EN_UZUN_DEVIR_MS` | en uzun devir süresi, ms |
| 1609 | `ARIZALI_MASKE` | bit *k*: Dispatcher robot *k*'yi arızalı sayıyor |
| 1610 | `STALE` | eski epoch'la reddedilen yazma (= 637 `fencing red`) |
| 1611 | `ARIZA_IZINLI` | 1: `ROBOT_ARIZA` sistem komutu kabul edilir (IAR Debug, simülatör) |
| 1612 | `KENDI_TOPARLAMA` | COMM / TAKILI robot kendini toparladı (robot sayaçlarının toplamı) |
| 1613 | `SERVIS_USTLENME` | servis robotu bir talebi üstlendi (`SERVIS` USTLEN) |
| 1614 | `SERVIS_ONARIM` | servis robotu onardı (`SERVIS` BITTI) |
| 1615 | `EN_UZUN_SERVIS_DS` | talepten onarıma en uzun süre, 0,1 s |
| 1616–1631 | `ROBOT_ARIZA_K` | robot *k*: üst bayt tespit (YOK 0, HEARTBEAT 1, RAPOR 2, KIRA 3), alt bayt arıza kodu |

### Zamanlama tablosu 1700–1819 (F8, `TIMING_TABLE`)

Ölçüme dayalı WCET (`firmware/App/diag/wcet*.c`): DWT CYCCNT ile, son `ZAMANLAMA_SIFIRLA`'dan
(sistem komutu 7) beri. **C** = görevin kendi çalıştığı süre (görev değişiminde durur), **R** = hazır
olmasından işin bitişine. Süreler µs; 16 bit alanlar 0xFFFF'te doyar. Tek istekte okunur (FC04 1700 120).
İlk sürüm 500–599'daydı; 13. sınıf (planlayıcı) sığmadı (600'de DSP bloğu var), tablo buraya taşındı
ve 500–599 artık boştur (exception 02).

| Adres | Ad | İçerik |
|---|---|---|
| 1700 + 5·*s* | `C_MAX` | sınıf *s*'nin en uzun C'si |
| 1701 + 5·*s* – 1702 + 5·*s* | `R_MAX` | en uzun R (u32, üst önce) |
| 1703 + 5·*s* | `KACIRMA` | R > D sayısı |
| 1704 + 5·*s* | `ASIM` | C > C_bütçe sayısı (`BUDGET_OVERRUN`) |
| 1765 + 2·*s* – 1766 + 2·*s* | `IS_SAYISI` | ölçülen iş sayısı (u32) |
| 1791 + *s* | `YIGIN` | en az boş yığın, kelime (`uxTaskGetStackHighWaterMark`; 0xFFFF = henüz ölçülmedi) |
| 1804 | `SURE_S` | sıfırlamadan beri geçen süre, s |
| 1805 | `CPU_MAX` | sıfırlamadan beri en yüksek CPU yükü, binde |
| 1806 | `SIFIRLAMA` | `ZAMANLAMA_SIFIRLA` sayacı |
| 1807 | `SOGUK` | 1: IAR "WCET" derlemesi (`HNG_WCET_SOGUK`, her iş başında I/D önbelleği boşaltılır; boşaltma C'ye dahil) |
| 1808 | `BFS_MAX` | tek yol araması (BFS: `yol_bul` / `yol_en_yakin`) en kötü süre, µs; görevin kendi çalışması |
| 1809 | `IS_BFS_MAX` | bir planlayıcı işinde (robotun bir yol isteği) yapılan en çok arama |
| 1810–1811 | `BFS_CAGRI` | toplam arama (u32) |
| 1812–1813 | `PLAN_SUNULAN` | planlayıcının sonuçlandırdığı istek (u32) |
| 1814 | `PLAN_BEKLEME_MAX` | istekten sonuca en uzun bekleme, µs (65535'te doyar) |
| 1815 | `PLAN_BIRIKME_MAX` | aynı anda bekleyen en çok istek (*N*) |
| 1816 | `PLAN_BAYAT` | robotun programı değiştiği için atılan sonuç |
| 1817 | `PLAN_YOLSUZ` | yol bulunamayan istek |
| 1818 | `PLAN_GEC` | bekleme sınırını aşan istek |
| 1819 | `PLAN_PARAM` | üst bayt çerçeve periyodu (ms), alt bayt çerçeve başına en çok arama (*b*); 0 = planlayıcı yok |

| *s* | Görev | Öncelik | C_bütçe µs | D µs | Yığın (kelime) | İş sınırı |
|---|---|---|---|---|---|---|
| 0 | Safety | 13 | 60 | 2000 | 256 | `xQueueSelectFromSet` dönüşü |
| 1 | EMAC | 12 | 60 | 1000 | 1024 | otomatik: hazır → bloke |
| 2 | IP-task | 11 | 60 | 1000 | 768 | otomatik |
| 3 | Tmr Svc | 7 | 10 | 5000 | 384 | otomatik |
| 4 | ModbusSrv | 6 | 250 | 10000 | 1024 | `FreeRTOS_select` dönüşü |
| 5 | BusRouter | 5 | 50 | 10000 | 384 | `xQueueReceive` dönüşü |
| 6 | NetTx | 9 | 700 | 2000 | 1024 | `vTaskDelay` dönüşü (500 Hz telemetri: D = T = 2 ms) |
| 7 | Dispatcher | 4 | 650 | 20000 | 768 | `xQueueReceive` dönüşü |
| 8 | Robot (16'nın en kötüsü) | 10 | 40 | 2000 | 384 | `xQueueReceive` dönüşü (mesaj ya da 2 ms adım) |
| 9 | WdgMgr | 3 | 20 | 100000 | 256 | `vTaskDelayUntil` dönüşü |
| 10 | Logger | 2 | 500 | 100000 | 512 | `vTaskDelayUntil` dönüşü |
| 11 | Monitor | 1 | 300 | 1000000 | 256 | `vTaskDelayUntil` dönüşü |
| 12 | Planlayıcı | 8 | 600 | 2000 | 256 | `xTaskDelayUntil` dönüşü (F8: 2 ms çerçeve, en çok 4 arama) |

C_bütçe ve D tasarım dokümanındandır (s. 26–27); Dispatcher'ın bütçesi dokümanda 400 µs'tir,
F8'de ölçümle 650 µs'e güncellendi (README "Dispatcher bütçesinin güncellenmesi"). Robot ve NetTx, F8 öncesi hızlanmayla
2 ms'de bir uyandığı için D = 2 ms. Öncelikler F8'de deadline-monotonic sıraya dizildi
(kısa D üstte; eşit D'de Robot > NetTx > Planlayıcı). Simülatörde DWT ve FreeRTOS yoktur: tablo hep 0 okunur.
RTA ve rapor: `tools/rta.py`, WCS koşusu: `tools/wcs.py` (README "F8").

F7 blokları (2000–2071 yanıt, 2080–2095 sayaçlar, 2096–2127 kripto ölçümü):
[Güvenli posta kutusu (F7)](#güvenli-posta-kutusu-f7).

## Holding register'lar (FC03 oku, FC06 / FC16 yaz)

| Adres | Ad | Geçerli değer | Açılış değeri |
|---|---|---|---|
| 0 | `TELEM_PERIOD_MS` | 2–1000 | 2 (500 Hz; doküman 10 Hz der, bkz. README "Hız ve akıcılık") |
| 1 | `LOG_LEVEL` | ERROR 0, WARN 1, INFO 2, DEBUG 3 **(F2)** | 2 |
| 2–3 | `RNG_SEED` | 32 bit; 0 = donanım RNG. **F7:** düz yoldan yazılamaz; `FILO_URET` (A1) | açılışta kullanılan tohum (donanım RNG'nin seçtiği) |
| 10 | `ORDER_SKU` | 0–5 (F4). **F7:** düz yoldan yazılamaz; `ORDER_NEW` (10) | 0 |
| 11 | `ORDER_KM` | 1–2000 (F4) | 10 |
| 12 | `COMMAND` | SIPARIS 1, URUN_GETIR 2 (F4); her zaman 0 okunur | 0 |

- **F7:** 2–3, 10–12 ve 20–22 okunabilir, ama düz Modbus'tan yazılamaz (FC06 / FC16 → exception 02).
  Aynı komutlar [posta kutusundan](#güvenli-posta-kutusu-f7) şifreli ve etiketli gider; kart
  isteği doğruladıktan sonra aşağıdaki yolla yürütür (kuyruklar, sonuç register'ları aynıdır).
  Yalnızca 0–1 (`TELEM_PERIOD_MS`, `LOG_LEVEL`) düz yoldan yazılır.
- FC16 **atomiktir**: yazılacak değerlerden biri geçersizse hiçbiri yazılmaz (exception 03).
- **`RNG_SEED` (F3):** okununca filonun **kullanılan** tohumunu verir. Karttakinden farklı bir değer
  yazılırsa filo o tohumla **hemen yeniden üretilir** (aynı tohum → aynı filo); 0 yazılırsa tohumu
  donanım RNG seçer ve register seçilen değeri gösterir. Aynı değeri yazmak filoyu değiştirmez.
- `RNG_SEED`'i **FC16 ile tek istekte** yazın. FC06 ile yarımları ayrı yazılırsa ilk yazma
  (yeni üst + eski alt kelime) ara bir tohumla filoyu bir kez fazladan üretir.
- GUI'nin "Ayarları karta yaz" düğmesi yalnızca 0–1'i yazar; tohum ayrı düğmeyle (2–3) yazılır.
- **Sipariş komutu (F4):** 10–12 **FC16 ile tek istekte** yazılır: `[sku, km, 1]` sipariş verir,
  `[sku, km, 2]` en boş GİRİŞ kapısına o çeşitten bir ürün getirir (km yok sayılır; üç kapı da
  30'ar ürünle doluysa ya da 100 ürün yuvası doluysa sonuç DOLU). ModbusSrv komutu
  CmdQueue'ya (16 × 64 B) koyar; Dispatcher en geç 50 ms sonra işler. Sonuç özet bloğunda:
  `KOMUT_SAYACI` (614) artar, `son sonuç` (616) TAMAM / DOLU / GECERSIZ olur, kabul edilen
  siparişin id'si `son sipariş`te (615). Kuyruk doluysa komut atılır ve `CMD_QUEUE_DROPS` (618)
  artar. Sipariş tablosu doluyken (16 yuvanın hepsi aktif) sonuç DOLU'dur; sonra yeniden denenir.
- **Sistem komutu (F5):** 20–22 (`SYS_KOMUT`, `ARG1`, `ARG2`) **FC16 ile tek istekte** yazılır;
  her zaman 0 okunur. ModbusSrv komutu doğrular (geçersiz kod / aralık → exception 03), Safety
  komutlarını SafetyQueue'ya koyar. Sonuç güvenlik bloğundadır: `KOMUT_SAYACI` (442) artınca
  `SON_SONUC` (441) geçerlidir. GUI yazmadan önce sayacı okur, sonra 20 ms arayla en çok 10 kez
  yoklar.

| Kod | Komut | ARG1 | ARG2 | Kim işler |
|---|---|---|---|---|
| 1 | `BLACKBOX_DUMP` | — | — | Logger: korunan halkayı UDP 5003'ten REPLAY bayrağıyla gönderir, sonra bırakır |
| 2 | `ESTOP_RELEASE` | — | — | Safety. **F7:** yalnızca posta kutusundan `ESTOP` (7F) işlem 0 olarak gelir (HNG-S-02: E-STOP'u kaldırmak kimlik ister, kurmak istemez) |
| 3 | `MODE_SET` | depo (A 0, B 1, C 2) | mod (NORMAL 0, YANGIN 1, SIZINTI 2, BAKIM 3) | Safety → SysEvents mod bitleri |
| 4 | `CAPS_OVERRIDE` | robot *k* (0..15) | maske | Safety; `caps_valid` bozuksa RED + `CAPS_NACK` logu |
| 5 | `FAULT_INJECT` | tür (1..11, aşağıda) | — | yalnızca IAR Debug (`HNG_FAULT_INJECT=1`); Release'te ve simülatörde exception 03 |
| 6 | `ROBOT_ARIZA` | robot *k* (0..15) | arıza kodu (YOK 0 = onar, MOTOR 1, BATARYA 2, COMM 3, TAKILI 4); **F6:** \| 0x40 = kalıcı (kendini toparlayamaz, servis gerekir; 0x40 tek başına geçersiz) | **F6**; robot görevi bir sonraki adımında (2 ms) uygular. IAR Debug'da ve simülatörde açık (1611 = 1), Release'te exception 03; filoda olmayan robot: RED |
| 7 | `ZAMANLAMA_SIFIRLA` | — | — | **F8**; ModbusSrv zamanlama tablosunu (1700–1819) sıfırlar (WCS koşusundan önce). Her derlemede açık; simülatörde etkisiz |

- **F7:** sistem komutu da posta kutusundan gider: 1 / 5 / 6 / 7 → `SISTEM` (A0), 2 → `ESTOP` (7F)
  işlem 0, 3 → `MODE_SET` (40), 4 → `CAPS_OVERRIDE` (41). Sonuç yine güvenlik bloğundadır
  (441–442); posta kutusunun kendi sonucu doğrulanmış yanıttadır.
- Değerler RAM'dedir; kart resetlenince açılış değerlerine döner.
- 1000 `SECURE_REQ_LEN`, 1001–1070 `SECURE_REQ_DATA`: **F7** posta kutusu isteği (aşağıda);
  her zaman 0 okunur.

## Güvenli posta kutusu (F7)

Doküman "Kriptolu haberleşme", HNG-SEC-01..03. Kod: `firmware/App/sec/` (`oturum`, `posta_kutusu`,
`kripto`, `kripto_cryp`), PC: `gui/Hangar.Core/PostaKutusu.cs`, `tools/hangar_guvenli.py`.

### Oturum

| Öğe | Değer |
|---|---|
| PSK | 16 bayt ön paylaşımlı anahtar, `firmware/App/sec/secrets.h` (git'e girmez; örneği `secrets.example.h`). GUI ve betikler aynı dosyadan okur |
| `SESSION_ID` | input 14–17, 8 bayt, her açılışta donanım RNG'den |
| Oturum anahtarı | HKDF-SHA-256(IKM = PSK, tuz = SESSION_ID, bilgi = `HANGAR-3 oturum v1`), ilk 16 bayt (AES-128) |
| Nonce (12 bayt) | SESSION_ID'nin ilk 7 baytı + DIR (01 istek, 02 yanıt, 03 telemetri) + CTR (4, BE) |
| AAD (15 bayt) | VER, DIR, CTR (4, BE), Unit ID, SESSION_ID (8) |

Reset yeni `SESSION_ID`, yani yeni anahtar demektir: önceki oturumdan yakalanmış bir isteğin etiketi
tutmaz (HNG-SEC-02). Aynı anahtar üç yönde kullanılır; DIR baytı nonce'ları ayırır, bir yöndeki sayaç
diğer yönün nonce'unu üretemez.

### Çerçeve

| Alan | Boy | Not |
|---|---|---|
| VER | 1 | `01` |
| DIR | 1 | `01` istek (GUI → kart), `02` yanıt |
| CTR | 4 | BE. İstek: son kabul edilenden büyük olmalı. Yanıt: isteğin sayacı |
| ŞİFRELİ | 1–118 | AES-128-GCM(HANGAR TYPE + yük) |
| TAG | 16 | GCM etiketi |

Register'larda ilk register çerçevenin **bayt** cinsinden boyudur (23–140), ardından baytlar büyük uçlu
çiftler halinde paketlenir (son tek bayt üst yarıya). İstek **FC16 ile tek istekte** HR 1000'den
yazılır (`[boy, b0b1, b2b3, …]`); yanıt input 2000 (boy, 0 = henüz yok) ve 2001–2070'ten okunur
(2071 ayrılmış).

Kart sırasıyla denetler (doküman: etiket doğrulanmadan düz metne göre hiçbir işlem yapılmaz):

1. boy / VER / DIR → biçim hatası,
2. etiket → `SEC_TAG_FAIL`,
3. CTR ≤ son kabul edilen → `SEC_REPLAY`,
4. sayaç kabul edilir; tip ve yük çözülür, komut olağan yoldan yürütülür,
5. yanıt: `ACK` (80) + istek tipi + sonuç, isteğin sayacıyla DIR 02 olarak mühürlenir.

1–3'te FC16 **exception 03** döner, yanıt bloğu değişmez (doğrulanmamış bir sayaçla yanıt mühürlemek
yanıt nonce'unu saldırgana tekrarlatabilirdi). 4'te komut reddedilse de FC16 başarılıdır; red
doğrulanmış yanıttadır.

### Komutlar (istek düz metni, BE)

| TYPE | Ad | Yük | Karşılığı |
|---|---|---|---|
| 7F | `ESTOP` | işlem u8: 0 kaldır, 1 kur | 0 = `ESTOP_RELEASE` (sistem komutu 2) |
| 40 | `MODE_SET` | depo u8, mod u8 | sistem komutu 3 |
| 41 | `CAPS_OVERRIDE` | robot u8, maske u16 | sistem komutu 4 |
| 10 | `ORDER_NEW` | komut u8 (1 sipariş, 2 ürün getir), sku u8, km u16 | HR 10–12 |
| A0 | `SISTEM` | komut u8 (1 `BLACKBOX_DUMP`, 5 `FAULT_INJECT`, 6 `ROBOT_ARIZA`, 7 `ZAMANLAMA_SIFIRLA`), arg1 u16, arg2 u16 | HR 20–22 |
| A1 | `FILO_URET` | tohum u32 (0: donanım RNG) | HR 2–3 |

`FAULT_INJECT`, `ROBOT_ARIZA` ve `FILO_URET` yalnızca IAR Debug derlemesinde ve simülatörde; değilse
sonuç `IZIN`.

| Sonuç | Kod | Nerede |
|---|---|---|
| `TAMAM` | 0 | yanıt: komut kabul edildi, yürütmeye verildi |
| `TIP` | 1 | yanıt: bilinmeyen / izin verilmeyen tip |
| `DEGER` | 2 | yanıt: yük boyu ya da değer geçersiz |
| `IZIN` | 3 | yanıt: debug komutu bu derlemede kapalı |
| `BICIM` | 4 | exception 03, yalnızca sayaçta |
| `ETIKET` | 5 | exception 03, `SEC_TAG_FAIL` logu |
| `REPLAY` | 6 | exception 03, `SEC_REPLAY` logu |
| `OTURUM_YOK` | 7 | exception 03 (`SECURE_SESSION_READY` = 0) |

### Sayaçlar 2080–2095 (`SECURE_STAT`)

| Adres | Ad | Not |
|---|---|---|
| 2080–2081 | `SON_SAYAC` | son kabul edilen istek sayacı (u32); GUI sonraki isteği bundan büyük gönderir |
| 2082–2083 | `KABUL` | etiketi tutan, sayacı ilerleyen istek (u32) |
| 2084–2085 | `ETIKET_HATASI` | `SEC_TAG_FAIL` (u32) |
| 2086–2087 | `REPLAY` | `SEC_REPLAY` (u32) |
| 2088 | `BICIM` | boy / VER / DIR hatası |
| 2089 | `SON_SONUC` | son isteğin sonucu (yukarıdaki kodlar) |
| 2090 | `SON_TIP` | son doğrulanan isteğin tipi |
| 2091–2092 | `TLM_SAYAC` | sonraki telemetri çerçevesinin 32 bit sayacı ([GMAC](#telemetry-type-02-src-01-dst-00)) |
| 2093 | `ARKA_UC` | AES-GCM'i hesaplayan: 0 yazılım (TF-PSA-Crypto), 1 donanım (CRYP) |
| 2094–2095 | — | ayrılmış, 0 |

### Kripto arka ucu ve açılış ölçümü 2096–2127 (`KRIPTO_OLCUM`)

Kart açılışta, zamanlayıcıdan önce CRYP birimini öz testten geçirir: NIST GCM test durumları 2 ve 4,
posta yanıtı biçiminde 3 baytlık bir vektör (eksik son blok) ve yalnızca AAD'li 30 baytlık bir GMAC
vektörü; her biri için şifreleme, çözme ve bozuk etiketin reddi. Hepsi geçerse GCM donanıma geçer
(2093 = 1), biri kalırsa yazılımda kalınır. Ardından iki arka uç üç işte ölçülür (DWT `CYCCNT`, her
biri 16 deneme, kesmesiz: ölçülen C'dir, R değil). Blok açılışta bir kez dolar.

| Adres | Ad | Not |
|---|---|---|
| 2096 | `CRYP_DURUM` | YOK 0 (simülatör), ETKIN 1, TEST_KALDI 2, KAPALI 3 (öz test geçti, derlemede `HNG_KRIPTO_CRYP` 0) |
| 2097 | `OZ_TEST` | 0 geçti; *k* > 0: ilk kalan denetim (vektör *v* için 3*v*+1 şifreleme, +2 çözme, +3 bozuk etiket); 0xFFFF denenmedi |
| 2098 | `REVIZYON` | `DBGMCU_IDCODE` REV_ID (0x2003 rev V; rev Y'de eksik son blokta etiket yanlış çıkar, öz test yakalar) |
| 2099 | `TEKRAR` | iş başına deneme (16); 0 = ölçüm yok |
| 2100 | `MHZ` | döngü sayacının frekansı (480) |
| 2101–2103 | — | ayrılmış, 0 |
| 2104–2127 | süreler | iş *i*, arka uç *a* (0 yazılım, 1 CRYP) için 2104 + 4·(2*i* + *a*): soğuk en kötü (u32 döngü), sıcak en iyi (u32 döngü) |

İşler: 0 posta çözme 118 bayt (en uzun istek, AAD 15), 1 posta şifreleme 3 bayt (MODE_SET yanıtı),
2 telemetri GMAC 446 bayt (16 robotluk çerçeve, AAD 430). Soğuk: L1 veri ve komut önbellekleri her
denemeden önce boşaltılır. Donanım öz testi geçmediyse CRYP süreleri 0'dır. NUCLEO-H753ZI (rev V),
480 MHz, IAR Debug:

| İş | Yazılım soğuk / sıcak | CRYP soğuk / sıcak | Hızlanma (soğuk) |
|---|---|---|---|
| posta çözme 118 B | 105,9 / 94,1 µs | 11,2 / 9,5 µs | 9,5× |
| posta şifreleme 3 B | 46,3 / 35,0 µs | 4,7 / 3,4 µs | 9,8× |
| telemetri GMAC 446 B | 182,6 / 171,9 µs | 15,2 / 13,6 µs | 12,0× |

`python tools/guvenlik_deneyi.py olcum` tabloyu karttan okur.

## UDP akışları (F3)

| Port | Yön | İçerik |
|---|---|---|
| 5000 | PC → kart | UDP echo (yalnızca Debug derlemesi) |
| 5001 | kart → 192.168.10.1 | **TELEMETRY**: `TELEM_PERIOD_MS`'te bir (açılışta 2 ms → 500 Hz: robotun her adımı; doküman 10 Hz der), `TELEMETRY_ENABLE` açıkken |
| 5002 | kart → 192.168.10.255 (yayın) | **otobüs aynası**: robotlar ve çekirdek arasındaki her otobüs mesajı |
| 5003 | kart → 192.168.10.1 | **LOG_RECORD** (F5): 40 kayıtta bir ya da en geç 1 s'de, `LOG_STREAM_ENABLE` açıkken |

Kart 5001–5003 akışlarını tek soketten (`NetTx` görevi, yerel port 5001) gönderir; kaynak port
her zaman 5001'dir (5000'deki debug echo'nun kendi soketi vardır). Windows'ta bu paketlerin uygulamaya ulaşması için ağ profili **Özel** olmalı ve
güvenlik duvarında UDP 5001–5003'e izin verilmeli (README, "PC kurulumu"). Wireshark ikisinden
bağımsız olarak paketleri görür (dokümandaki deney 9).

Çerçeve biçimi `hangar_types.h`'deki HANGAR çerçevesidir (SYNC `A5 5A`, VER `02`, …, CRC-16/CCITT-FALSE,
bütün alanlar big-endian). Wireshark'ta çözmek için: `wireshark/hangar.lua`.

### TELEMETRY (TYPE 02, SRC 01, DST 00)

Yük: filodaki her robot için 26 bayt, robot sırasıyla (16 robot → 416 bayt yük; F7 etiketiyle 446 bayt çerçeve).
SEQ her periyotta bir artar (gönderme başarısız olsa da): PC'deki SEQ boşluğu kayıp paket sayısıdır.

**F7 — GMAC:** telemetri şifrelenmez, yalnızca doğrulanır (Wireshark'ta okunur kalır, değiştirilemez).
Güvenli oturum açıkken `FLAGS.AUTH` = 1 ve CRC'den sonra 16 bayt etiket gelir:

- etiket = AES-128-GCM(oturum anahtarı, nonce, düz metin boş, AAD = çerçevenin etiketten önceki bütün baytları, SYNC dahil),
- nonce = SESSION_ID'nin ilk 7 baytı + `03` (telemetri yönü) + 32 bit telemetri sayacı (BE),
- sayaç oturum boyunca hiç tekrar etmez; SEQ onun alt 16 bitidir. Üst kısmı alıcı input 2091–2092'deki
  "sonraki telemetri sayacı"ndan bulur (SEQ'i ona en yakın sayaca tamamlar).

GUI etiketi tutmayan, etiketsiz ya da oturum anahtarı gelmeden alınan çerçeveyi göstermez, sayar
(dokümandaki deney 12). Etiket hesaplanamazsa kart çerçeveyi hiç göndermez.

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
| HEARTBEAT | 01 | robot (10–1F) → 01 | 6 bayt: durum, batarya %, arıza, 0, düğüm u16 (F6) | robot başına 100 ms'de bir |
| E-STOP | 7F | 01 → FF | 1 bayt: 00 = global | `ESTOP_ENGAGE` yazılınca bir kez |
| TASK_ASSIGN | 20 | 01 → robot | 22 bayt, aşağıda | atamada; ACK 500 ms'de gelmezse tekrar (en çok 4 gönderim) |
| TASK_ACK | 21 | robot → 01 | 6 bayt: iş, epoch, kabul (1 / 0), neden (iş sonucu kodu) | her TASK_ASSIGN'a |
| PROGRESS | 23 | robot → 01 | 9 bayt: iş, epoch, tamamlanan adım, işlem, düğüm, batarya % | işin her adımı bitince |
| MOVE_PKG | 30 | robot → 01 | 7 bayt: ürün, eylem (AL 1, BIRAK 2), düğüm, z (int16) | ürün alınıp bırakılınca |
| TASK_DONE | 22 | robot → 01 | 7 bayt: iş, epoch, sonuç, ürün | iş bitince ya da başarısız olunca |
| INVENTORY | 60 | robot → 01 | 5 bayt: ürün, olay, düğüm | tarayan robot bozuk ürün görünce (olay 1) |
| ORDER_STATUS | 11 | 01 → 00 | 11 bayt: sipariş, durum, adım, neden, kargo, ürün, iş, sku | siparişin durumu / adımı değişince |
| MODE_SET | 40 | 01 → FA / FB / FC | 2 bayt: depo, yeni mod | **F5**, Safety modu değiştirince (robotu 2 ms'lik adımını beklemeden uyandırır) |
| CAPS_OVERRIDE | 41 | 01 → robot | 2 bayt: maske (u16) | **F5**, geçerli CAPS_OVERRIDE'da |
| ACK (NACK) | 80 | 01 → 00 | 6 bayt: istek tipi (41), kabul (0 = NACK), robot, neden (1: yetenek bağımlılığı), maske (u16) | **F5**, reddedilen CAPS_OVERRIDE'da |
| FAULT_REPORT | 51 | robot → 01 | 10 bayt: kod u8, batarya % u8, iş u16, epoch u16, ürün u16, düğüm u16 | **F6**, MOTOR / BATARYA arızasında (kalıcı TAKILI'da toparlama bitince), servis gelene kadar 1 s'de bir tekrar; onarımda kod 0 |
| SERVIS | 52 | servis robotu → arızalı robot | 6 bayt: işlem u8 (USTLEN 1, BASLA 2, BITTI 3, BIRAK 4), robot u8, kod u8, 0, servis robotunun düğümü u16 | **F6**, talebi üstlenince, onarıma başlayınca / bitirince, vazgeçince |

Dokümandaki örnek E-STOP: `A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34` (SEQ 42).
F5 mesajlarının asıl değeri Safety'nin durumundadır (robot eff_caps'i oradan okur); otobüs mesajı
robotu uyandırır ve Wireshark'ta görünmesini sağlar. E-STOP'un kaynağı (buton / Modbus) yükte değil,
`ESTOP` log olayındadır.
**Dinleyiciler (F6, CAN kabul filtresi gibi):** BusRouter HEARTBEAT, FAULT_REPORT ve SERVIS
mesajlarını DST'den başka, gönderen dışındaki bütün SERVIS tipi robotlara da verir. Servis robotları
böylece hattı dinleyip hangi robotun bozuk ya da sessiz olduğunu anlar. Aynada (5002) çerçeve bir
kez görünür.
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
  ASKIYA 7 (Dispatcher isteğiyle bırakıldı, iş SUSPENDED; yalnızca TASK_DONE), MOD 8 (F5: depo modu
  ya da CAPS_OVERRIDE işin yeteneğini kaldırdı; Dispatcher işi uygun bir robota yeniden atar),
  DEVIR 9 (F6: işin robotu 3 kez arızalandı; yalnızca JOB_FAIL logunda).
- **PROGRESS işlemi:** GIT 1, Z 2, BEKLE 3, AL 4, BIRAK 5, KONTROL 6, SEVK 7, SARJ 8, KALK 9, IN 10.
- **INVENTORY olayı:** BOZUK_BILDIRIM 1, GIRIS 2, SEVK_ARDA 3, SEVK_BASKA 4, IADE 5, KONTROL_BOZUK 6.
  F4'te kabloya yalnızca robotların bozuk bildirimi (1) çıkar; diğerleri ayrılmıştır.
- **Fencing:** robot yalnızca kendi işine, TASK_ASSIGN'daki epoch'la yazar. İş başka robota
  devredilince epoch artar ve eski sahibin geç kalan ACK / PROGRESS / DONE'u reddedilir
  (`fencing red`, 637; F6: iş silinmişse de reddedilir ve `STALE_EPOCH` loglanır).
- **Kira (F6):** IN_PROGRESS işin robotu en geç 500 ms'de bir PROGRESS gönderir (iş adımı
  bitmese de, işlem kodu o anki adım); her PROGRESS kirayı 1000 ms uzatır.
- ORDER_NEW (10) kabloya çıkmaz: ModbusSrv → Dispatcher komutu CmdQueue'dan geçer.
- Wireshark: `wireshark/hangar.lua` bu yüklerin hepsini alanlarına ayırır (ör. `hangar.is.id == 233`,
  `hangar.sip.durum == 4`).

**Yönlendirme (DST):** FF → bütün robotlar; FA / FB / FC → A / B / C deposundaki robotlar;
10–1F → o robot; 00 (PC) ve 01 (STM32) → hiçbir robot. Her mesaj ayrıca 5002'ye aynalanır.
Doküman "her mesaj bütün inbox'lara" der; 16 robotun 10 Hz heartbeat'i (DST 01) her robotu
saniyede 160 kez uyandırıp 8'lik inbox'ları doldurmasın diye teslim DST'ye göre yapılır
(`firmware/App/net/bus_router.h`).

**E-STOP yolu:** `ESTOP_ENGAGE` yazılınca `SysEvents` olay grubundaki ESTOP biti kurulur ve FF
hedefli E-STOP mesajı otobüse konur. Robot mesajı alınca hemen, almasa bile bir sonraki adımında
(en geç 2 ms) biti görüp durur (STOPPED, hız 0); E-STOP kalkana kadar yerinden kıpırdamaz, ama
heartbeat'i sürer.

## Depo modları ve yetenek kısıtlaması (F5)

`eff_caps = caps & caps_override & mode_mask[depot_mode[robot.depo]]` (`firmware/App/safety/modlar.h`).
Mod değişikliği yolu: Modbus `MODE_SET` → ModbusSrv → SafetyQueue → Safety → `SysEvents` mod bitleri
(depo *d* için mod *m*: bit 1 + 3*d* + (*m* − 1); bit 0 ESTOP) → her robot bir sonraki adımında (2 ms),
Dispatcher bir sonraki 50 ms'lik turunda görür. Mod `DEPOT_MODE` (5–7) ve `MODE_CHANGE` log olayında görünür.

| Mod | mode_mask | Robotlar | Dispatcher |
|---|---|---|---|
| NORMAL 0 | 0xFFFF | — | — |
| YANGIN 1 | MOVE \| SCAN \| DETECT | o depodaki taşıyıcılar ürünü bulundukları hücreye bırakır (ürün durumu YERDE 6), işi MOD sonucuyla keser ve çıkışa (kendisine en yakın GİRİŞ kapısı) gider; diğerleri işini bırakıp çıkışa gider. Her kapı tek hücre: 10 s tıkalı kalan robot olduğu yerde bekler | o depoya taşıma işi atanmaz; yerdeki ürün YANGIN kalkınca rafa yerleştirilir |
| SIZINTI 2 | HAZMAT yetenekli robotta 0xFFFF, diğerlerinde 0 | HAZMAT olmayanlar MOVE'u kaybeder: parça ortasındaysa a_max ile yavaşlayıp durur, işini MOD sonucuyla bırakır | HAZMAT olmayan robota iş atanmaz |
| BAKIM 3 | 0 | depodaki robotlar durur, işlerini bırakır; başka depoya geçemez | o depoya iş atanmaz |
| E-STOP | (global) | `motion_enable = 0`: hız 0, STOPPED | atama durur |

**CAPS_OVERRIDE:** robot başına 16 bit maske (açılışta 0xFFFF). `caps_valid(maske)` (CARRY → MOVE,
HEAVY → CARRY, HAZMAT → CARRY) bozuksa komut RED, `CAPS_RED` (443) artar, `CAPS_NACK` loglanır,
maske değişmez. Geçerliyse `CAPS_OVERRIDE` loglanır; 456–471'de görünür.

**E-STOP sırası (`estop_engage`):** `g_motion_enable = 0` (tek bayt) → `SysEvents` ESTOP biti →
otobüse FF hedefli E-STOP (timeout 0) → `ESTOP` logu. Kaynak: PC13 butonu (EXTI, 50 ms sekme
bastırma, Safety queue set'inde semafor) ya da Modbus coil 0. Ölçüm: PE13 (D3) EXTI kesmesinin
başında, PE14 (D4) `motion_enable = 0` yazılınca tersine döner (kabul: iki kenar arası ≤ 5 ms).

## Log akışı ve kara kutu (F5)

### Kayıt (`log_rec_t`, 32 bayt, **little-endian**)

Kayıt kabloya bellekteki gibi gider (HANGAR çerçeve başlığı big-endian, kayıtlar little-endian).

| Ofset | Boy | Alan | Not |
|---|---|---|---|
| 0 | 4 | ts_us | TIM2, 1 MHz (simülatörde çalışma süresi) |
| 4 | 2 | seq | her olayda +1 (düşen kayıtta da): PC'deki boşluk kayıp kayıttır; 65535 → 0 sarar |
| 6 | 1 | src | SISTEM 01, SAFETY 02, MODBUS 03, BUS 04, NETTX 05, DISPATCHER 06, WDG 07, LOGGER 08, MONITOR 09, ISR 0A; robotlar kendi id'leriyle (10–1F) |
| 7 | 1 | level | ERROR 0, WARN 1, INFO 2, DEBUG 3 (`LOG_LEVEL`, HR 1'den büyük olanlar yazılmaz) |
| 8 | 2 | event | olay kodu, aşağıda |
| 10 | 20 | args | olaya göre |
| 30 | 2 | crc16 | ilk 30 bayt, CRC-16/CCITT-FALSE |

### LOG_RECORD çerçevesi (TYPE 90, SRC 01, DST 00, UDP 5003)

Yük: `[bayrak u8][N u8][N × 32 bayt kayıt]`, N ≤ 40 (en çok 1282 bayt). Bayrak: REPLAY 0x01 (kara
kutu dökümü), SON 0x02 (dökümün son çerçevesi). Logger 100 ms'de bir LogQueue'dan (128 × 32 B,
`log_olay` timeout 0: dolu ise `LOG_DROPS` artar, çağıran beklemez) en çok 128 kayıt alır, kara kutuya
yazar ve 40 kayıtta bir (yarım parti en geç 1 s'de) çerçeve gönderir.

**Kara kutu:** DTCM `.noinit_dtcm`'de iki halka × 256 kayıt. Açılışta önceki çalışmanın halkası
geçerliyse silinmez (KORUNAN, sayısı 448'de) ve yeni kayıtlar öteki halkaya yazılır. `BLACKBOX_DUMP`
korunan halkayı eskiden yeniye REPLAY bayrağıyla gönderir (turda en çok 2 çerçeve), son çerçevede SON,
sonra halkayı bırakır (448 → 0) ve `BLACKBOX_DUMP` olayını loglar. REPLAY kayıtlarının seq'i önceki
çalışmanındır; canlı akışın boşluk sayımına katılmaz.

### Olay kataloğu (`firmware/App/diag/log_kayit.h`)

Argümanlar little-endian; boş bırakılan baytlar 0.

| Kod | Olay | Kaynak | args |
|---|---|---|---|
| 0001 | BOOT | SISTEM | reset nedeni u8, fault tipi u8, ardışık u8, SAFE u8, BUILD_HASH u32 @4 |
| 0002 / 0003 | LINK_UP / LINK_DOWN | SISTEM | — (Plus-TCP ağ olayı; DOWN: WARN) |
| 0004 | MODE_CHANGE | SAFETY | depo u8, eski mod u8, yeni mod u8 |
| 0005 | ESTOP | SAFETY | kaynak u8 (BUTON 1, MODBUS 2) |
| 0006 | ESTOP_RELEASE | SAFETY | — |
| 0007 | SAFE_MODE | SISTEM | ardışık u8 |
| 0008 | CAPS_OVERRIDE | SAFETY | robot id u8, —, maske u16 @2 |
| 0009 | CAPS_NACK | SAFETY | robot id u8, —, maske u16 @2 |
| 000A | FAULT_RECORD | SISTEM | tip u8, —×3, pc u32 @4, lr u32 @8, cfsr u32 @12, satır u32 @16 (açılışta, önceki fault için) |
| 000B | WDG_STUCK | WDG | maske u32 |
| 000C | FAULT_INJECT | SISTEM | tür u8 (WARN; ardından enjeksiyon) |
| 000D | BLACKBOX_DUMP | LOGGER | gönderilen kayıt u16 |
| 0010 | ORDER_NEW | DISPATCHER | sipariş u16, sku u8, —, km u16 @4 |
| 0011 | ORDER_DONE | DISPATCHER | sipariş u16, durum u8, neden u8, süre s u16 @4 (BASARISIZ ise WARN) |
| 0012 | JOB_ASSIGN | DISPATCHER | iş u16, epoch u16, robot u8, tür u8, öncelik u8 |
| 0013 / 0014 | JOB_DONE / JOB_FAIL | DISPATCHER | iş u16, epoch u16, robot u8, sonuç u8 (FAIL: WARN) |
| 0015 | PREEMPT | DISPATCHER | iş u16, lehine iş u16, robot u8 |
| 0020 | ROBOT_FAULT | DISPATCHER | robot id u8, tespit u8 (YOK 0 = robot geri döndü, INFO; HEARTBEAT 1, RAPOR 2, KIRA 3: WARN), arıza kodu u8, —, heartbeat yaşı ms u16 @4, iş u16 @6 |
| 0021 | FAILOVER | DISPATCHER | iş u16, yeni epoch u16, eski robot u8 @4, yeni robot u8 @5, süre ms u16 @6 (tespitten atamaya), tür u8 @8, devir sayısı u8 @9 (WARN) |
| 0022 | STALE_EPOCH | DISPATCHER | iş u16, epoch u16, robot u8 (fencing reddi, WARN) |
| 0023 | POS | robot | x i32, y i32, z i32, durum u8 @12, batarya u8 @13, iş u16 @14 (robot başına 1 Hz) |
| 0024 | ROBOT_ARIZA | robot | arıza kodu u8 (0 = onarıldı, INFO; değilse WARN), durum u8, iş u16 @2, epoch u16 @4, ürün u16 @6, onaran u8 @8 (ELLE 0, KENDI 1, SERVIS 2) (F6, robotun kendi kaydı) |
| 0025 | SERVIS | servis robotu | işlem u8 (USTLEN 1, BASLA 2, BITTI 3, BIRAK 4), robot id u8, arıza kodu u8, —, talepten beri süre u16 @4 (0,1 s), servis robotunun düğümü u16 @6 (F6, INFO) |
| 0030 | BUDGET_OVERRUN | Monitor (09) | **F8**, WARN: slot u8, sınıf u8 (zamanlama tablosu satırı), olay u8 (1 bütçe aşımı, 2 deadline kaçırma, 3 ikisi), 0, C µs u32 @4, R µs u32 @8. Görev öldürülmez; aynı görevin 1., 2., 4., 8. ... olayı yazılır (log seli olmasın) |
| 0031–0032 | LOCK_TIMEOUT, QUEUE_FULL | — | F8 (LOCK_TIMEOUT: kilit u8, QUEUE_FULL: kuyruk u8) |
| 0040 / 0041 | SEC_TAG_FAIL / SEC_REPLAY | MODBUS | reddedilen posta kutusu isteğinin CTR'ı u32 (WARN, F7). Toplamlar 2084–2087'de |
| 0042 | NET_POLICED | — | ayrılmış (hız sınırı redleri şimdilik yalnızca `NET_POLICED_DROPS` sayacında) |

## Arıza devri (F6)

Doküman HNG-F-06 / HIL-03: arızalı robotun işi en geç 500 ms'de başka robota geçer, her iş tam bir
kez biter. Dispatcher her 50 ms'lik turunun başında robotları denetler:

| Tespit | Koşul | Arıza |
|---|---|---|
| HEARTBEAT 1 | heartbeat yaşı > 300 ms | COMM: robot susar (heartbeat yok, filo kaydı donar, gelen mesajları atar) |
| RAPOR 2 | robot kaydında durum FAULT | MOTOR / BATARYA: robot durur, FAULT_REPORT gönderir |
| KIRA 3 | IN_PROGRESS işin kirası doldu (1000 ms PROGRESS yok) | TAKILI: program donar, heartbeat sürer |

- Arızalı robot aday sayılmaz (`ARIZALI_MASKE`). Robot onarılınca (durum FAULT değil, heartbeat
  taze, kaydında iş yok) geri alınır: `ROBOT_FAULT` tespit 0, `ROBOT_DONEN` artar.
- **Devir:** iş sahipsiz kalır, epoch artar. Ürün arızalı robotun üstündeyse ürün ARIZADA olur
  (robotun hücresinde, tutan o robot) ve iş RESCUE'ya döner: kaynak o hücre, hedef ve öncelik
  aynı. Ürün zaten işin hedefindeyse iş DONE sayılır (`DEVIR_TAMAM`, `JOB_DONE`); siparişin akışı
  sürer. Diğer durumlarda iş olduğu gibi SUSPENDED olur ve ilk uygun robota atanır (`FAILOVER`).
- Aynı iş üçüncü kez devredilecekse FAILED olur (sonuç DEVIR 9, `DEVIR_BASARISIZ`); siparişse
  sipariş BASARISIZ (neden DEVIR 4).
- **Zombi robot:** onarılan robot işine eski epoch'la bir PROGRESS yazar. Red alırsa (iş devredildi)
  işi bırakır: ARIZADA ürünü bulunduğu hücreye indirir (YERDE; Dispatcher ona yerleştirme işi açar),
  rampa yuvasını ve rezervasyonlarını bırakır, IDLE olur.
- Sahipsiz ARIZADA ürün (iş ve sipariş yok) için Dispatcher RESCUE işi açar (rafa ya da bozuksa
  iade rafına).
- Robot arızası Modbus'tan enjekte edilir (`ROBOT_ARIZA`, sistem komutu 6); kartta yalnızca
  FAULT_INJECT'li derlemede. Kabul testi: `tools/failover_test.py`, host'ta `tests/host/test_devir.c`.
- Devrin ≤ 500 ms sınırı, tespit anında işin yeteneğini taşıyan boş bir robot varsa geçerlidir;
  yoksa iş dokümandaki gibi bekler (PENDING) ve süre `SON_DEVIR_MS`'e yazılır (bekleme, WCET değil
  kuyruk gecikmesidir).
- Arızalı robot yalnızca bulunduğu hücreyi ve (iki hücre arasındaysa) önündekini tutar; hücreleri
  planlamada kalıcı engeldir, diğer robotlar onun çekilmesini beklemez, çevresinden dolaşır.

### Onarım (F6)

| Arıza | Kim onarır | Süre |
|---|---|---|
| COMM | robot kendini toparlar (iletişim birimi yeniden başlar) | 5 s |
| TAKILI | robotun kendi watchdog'u programı sıfırlar | 3 s |
| kalıcı COMM (0x40) | iki deneme başarısız, robot sessiz kalır; servis robotu 12 s sessizliği duyar | 12 s + yol + 5 s |
| kalıcı TAKILI (0x40) | iki deneme sonra robot FAULT olur, FAULT_REPORT gönderir; servis robotu | 6 s + yol + 5 s |
| MOTOR / BATARYA | servis robotu (batarya değişimi: %100) | yol + 20 s / 10 s |

- **Talep:** servis robotu kod ≠ 0 FAULT_REPORT, durumu FAULT ve kodu ≠ 0 HEARTBEAT ya da 12 s
  sessizlik duyunca o robot için talep açar (son bilinen düğümüyle); kod 0 FAULT_REPORT /
  HEARTBEAT ya da `SERVIS` BITTI talebi kapatır.
- **Üstlenme:** boştaki (park ya da boş, batarya ≥ %30) servis robotu en yakın üstlenilmemiş talep
  için uzaklıkla orantılı bekler (250 mm başına 1 ms), sonra USTLEN yayınlar; yakın olan önce
  davranır. Aynı anda üstlenen iki robottan kimliği küçük olan kazanır, diğeri bırakır (CAN
  önceliği gibi). Yolu olmayan (başka arızalı robot geçidi kesiyor) talebi bırakır ve 10 s atlar.
- **Onarım:** arızalı robotun komşu hücresine yanaşır, BASLA gönderir (robot artık FAULT_REPORT
  tekrarlamaz), süre dolunca BITTI: robot onarılır (`ROBOT_ARIZA` onaran SERVIS), servis robotu
  kendi park yerine döner. Talep yoldayken kapanırsa (robot başka yoldan onarıldı) BIRAK gönderip
  geri döner.
- Onarılan robot zombi denetiminden geçer (yukarıda); Dispatcher onu yeniden aday sayar.

## Watchdog (F5)

25 check-in slotu, 32 bitlik maske (fault kaydı 14–15, `WDG_STUCK`). GUI'deki adlar `wdg.c` ile
aynıdır (NUnit testi denetler).

| Bit | Slot | Bit | Slot |
|---|---|---|---|
| 0 | Safety | 8–23 | Robot10 … Robot1F (robot *k* → bit 8 + *k*) |
| 1 | TmrSvc (100 ms yazılım zamanlayıcısı) | 24 | Planlayici (F8 yol planlayıcı, 2 ms) |
| 2 | ModbusSrv | | |
| 3 | BusRouter | | |
| 4 | NetTx | | |
| 5 | Dispatcher | | |
| 6 | Logger | | |
| 7 | Monitor | | |

WdgMgr (öncelik 3) 100 ms'de bir tarar; takılan slot yoksa IWDG1'i (nominal 250 ms) besler. Takılan
slot varsa beslemeyi bırakır, fault kaydına IWDG tipi, maske ve ilk takılanın adı yazılır; resetten
önceki son taramada takılan yeni slotlar maskeye eklenir (ad değişmez). Açlık
denetçisi (TIM2 CC1 kesmesi, 25 ms) WdgMgr 150 ms çalışmadıysa o an çalışan görevin adını yazar.
En kötü reset süresi 486 ms. IWDG debugger'da durur. `HNG_IWDG_ENABLE=0` derlemesinde takılma
loglanır ama reset olmaz.

## FAULT_INJECT türleri (F5, yalnızca IAR Debug)

| Tür | Ad | Beklenen kayıt |
|---|---|---|
| 1 | NULL yazma | MEM, CFSR DACCVIOL, MMFAR 0, PC → `enjeksiyon.c:satır` |
| 2 | sıfıra bölme | USAGE, CFSR DIVBYZERO (CCR.DIV_0_TRP), PC → `enjeksiyon.c:satır` |
| 3 | NULL fonksiyon | USAGE INVSTATE / MEM IACCVIOL, LR → çağıran satır |
| 4 | yığın taşması | STACK_OVF, görev adı (PC 0) |
| 5 | assert | ASSERT, dosya:satır (satır kayıtta) |
| 6 | HANG robot | IWDG, "Robot10" |
| 7 | sonsuz döngü | IWDG (açlık), "Dispatcher" |
| 8 | meşgul döngü | IWDG (açlık), "Mesgul10" (öncelik 10'da CPU yiyen görev) |
| 9 | ters kilit | ASSERT, `kilit.c` (kilit sırası ihlali) |
| 10 | deadlock | IWDG, maske "Dispatcher, Robot10" |
| 11 | log seli | reset yok: LOG_DROPS artar, hiçbir görev bloklanmaz |

## GUI'nin okuma planı (`gui/Hangar.Core/ModbusWorker.cs`)

| Sıklık | İstekler | İstek/s |
|---|---|---|
| 5 Hz | FC04 0–21 (1) + robot blokları (3) | 20 |
| 1 Hz | FC03 0–3, FC01 0–3, FC02 0–3, FC04 400–431, FC04 440–471 (F5), FC04 1700–1819 (F8), FC04 2080–2095 (F7) | 7 |
| oturum başına (F7) | FC04 2096–2127 (açılışta bir kez dolar; `SESSION_ID` değişince yeniden) | — |
| 2 Hz (F4) | FC04 600–647, 650–761, ürünler 800–899 + 900–999 + 1000–1099 + 1100–1199, iş tablosu 1200–1324 (+ en çok 3), 1600–1631 (F6) | 16–22 |
| yazmadan sonra | coil: sistem bloğu + coil + DI (3); ayar: FC03 0–3 (1); **F7 posta kutusu:** FC04 2080–2081 (sayaç), FC16 1000–…, FC04 2000–2071 (doğrulanmış yanıt); sipariş: ardından 600–647 (1); sistem komutu: önce ve sonra 440–471 (sonuç gelene kadar 20 ms arayla en çok 10), sonra sistem bloğu | — |

Toplam ~43–49 istek/s; kartın 100 istek/s sınırının yarısından az. GUI ile bir test betiği aynı
anda çalışırsa ikisinin toplamı sınırı aşabilir ve exception 06 görülür (beklenen davranış;
`tools/siparis_test.py` ~12 istek/s okur, GUI ile birlikte çalışabilir).

Harita (F3) Modbus'a yük bindirmez: konumlar UDP 5001'den (500 Hz) gelir; Modbus'tan yalnızca robot
tipleri (drone simgesi için) kullanılır. UDP 5001'i aynı anda tek program dinleyebilir: GUI açıkken
`tools/telemetri_test.py` çalışmaz (ve tersi).
