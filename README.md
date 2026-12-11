# HANGAR-3 — F0 "Ağ temeli" + F1 "Host iskeleti ve protokol" (NUCLEO-H753ZI, IAR EWARM)

[![CI](https://github.com/ardagmrkc/hangar-3/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/ardagmrkc/hangar-3/actions/workflows/ci.yml)

HANGAR-3 sistem tasarım dokümanının ilk iki fazı:

- **F0 Ağ temeli:** bellek haritası, MPU ve önbellek, Ethernet DMA tampon yerleşimi, **statik IP**,
  **ping** cevabı ve **UDP echo**.
- **F1 Host iskeleti ve protokol:** git deposu, HANGAR çerçevesi + CRC16 modülü (`firmware/App/proto`),
  PC'de çalışan Unity + CMake birim testleri, GitHub Actions CI.

F0 donanımı:

- Çekirdek **480 MHz**, **orijinal FreeRTOS-Kernel V11.3.3** (13 öncelik, uygulama nesneleri statik)
- **Orijinal FreeRTOS-Plus-TCP V4.4.2**: IPv4 + UDP, **192.168.10.2/24**, MAC **02:48:4E:47:00:01**
- MPU: NULL koruması, arka plan koruması, **SRAM1 = önbelleksiz DMA bölgesi**; ardından I/D cache
- Debug derlemesinde **UDP 5000** echo (ICD: PC → STM32 portu yalnızca debug'da açık)
- Karttaki üç LED 1 Hz "nefes" alır (1 kHz PWM): yaşam belirtisi

| Faz | Kabul kapısı (yol haritası) | Durum |
|---|---|---|
| F0 | 1000 ping kayıpsız, UDP echo çalışıyor | **Geçti** (11.12.2026, kartta): `ping_test.py` 1000/1000; `udp_echo_test.py -n 1000 -s 1472` 1000/1000, RTT 0,5–1,0 ms |
| F1 | CI yeşil, CRC test vektörü geçiyor | **Geçti** (11.12.2026): GitHub Actions'taki ilk çalışmada üç iş de başarılı (host testleri ASan + UBSan ile, kapsama, cppcheck); `0x29B1` vektörü ve dokümandaki E-STOP çerçevesi testlerde |

Uygulama kodu register seviyesindedir (ST CMSIS). ST HAL yalnızca Plus-TCP'nin STM32 Ethernet
sürücüsünün ihtiyaç duyduğu kadar (ETH + birkaç RCC/CORTEX fonksiyonu) derlenir.

## Açma / derleme / yükleme

1. `firmware/EWARM/nefes_led.eww` dosyasını IAR EWARM 9.70.4 ile açın.
2. **Debug** yapılandırmasını seçin (UDP echo yalnızca Debug'da), **Project → Make** (F7).
   Debug ve Release 0 hata / 0 uyarı ile derlenir.
3. Kartı ST-LINK USB'sinden bağlayın, **Project → Download and Debug** (Ctrl+D), sonra **Go** (F5).
4. Ethernet kablosunu karttaki RJ45'ten **doğrudan PC'ye** takın.

Proje ayarları: cihaz `STM32H753ZI` (Cortex-M7, FPU VFPv5 çift hassasiyet), tanımlar `STM32H753xx`,
`HSE_VALUE=8000000`, `STM32H7` (Plus-TCP sürücüsü ailesini buradan seçer), `DATA_IN_D2_SRAM`
(`SystemInit` D2 SRAM saatlerini açar), Release'de ek olarak `NDEBUG`. Linker
`firmware/EWARM/stm32h753zi_flash.icf`, debugger ST-LINK. C include yolları: `firmware/Core/Inc`, `firmware/App/proto`, CMSIS, HAL `Inc`,
FreeRTOS-Kernel `include` + `portable/IAR/ARM_CM4F`, Plus-TCP `source/include`,
`portable/Compiler/IAR`, `portable/NetworkInterface/include`, `portable/NetworkInterface/STM32/Drivers/H7`.

## PC kurulumu (bir kez)

Dokümandaki ağ: PC **192.168.10.1/24**, kart **192.168.10.2/24**, DHCP yok, ağ geçidi yok.
Yönetici PowerShell'de (arayüz adını `Get-NetAdapter` ile bulun; örneklerde `Ethernet`):

```powershell
Set-NetIPInterface -InterfaceAlias "Ethernet" -Dhcp Disabled
```

```powershell
New-NetIPAddress -InterfaceAlias "Ethernet" -IPAddress 192.168.10.1 -PrefixLength 24
```

```powershell
Set-NetConnectionProfile -InterfaceAlias "Ethernet" -NetworkCategory Private
```

F3'ten itibaren kart PC'ye UDP 5001–5003 gönderecek; Windows Güvenlik Duvarı bunları uygulamaya
ulaştırmaz (Wireshark görür, uygulama görmez — dokümandaki deney 9). Kuralı şimdiden ekleyebilirsiniz:

```powershell
New-NetFirewallRule -DisplayName "HANGAR-3 UDP 5001-5003" -Direction Inbound -Protocol UDP -LocalPort 5001-5003 -Action Allow -Profile Private
```

F0 testleri için bu kural gerekmez: ping cevabı ve PC'nin kendi gönderdiği UDP isteğinin cevabı
güvenlik duvarından geçer.

## F0 testi

Kart açılınca bağlantı (auto-negotiation) birkaç saniye sürer. Durumu C-SPY **Live Watch**'ta izleyin:

| Değişken | Beklenen |
|---|---|
| `g_ag_durumu.ayakta` | 1 (kablo takılı, ağ hazır) |
| `g_ag_durumu.ip` | 192.168.10.2 |
| `g_ag_durumu.emac_onceligi` | 11 |
| `g_ag_durumu.ayakta_sayisi` / `dusme_sayisi` | kablo çıkarıp takınca birer artar |
| `g_udp_echo.alinan` / `gonderilen` | eşit; `gonderme_hatasi` 0 |
| `g_udp_echo.min_bos_tampon` | uzun testte sabit kalmalı (ağ tamponu sızıntısı yok) |

**1) Ping — kabul testi: 1000 paket, kayıp 0** (Windows ping saniyede bir gönderir, ~17 dk sürer):

```powershell
python tools\ping_test.py
```

Hızlı kontrol: `python tools\ping_test.py -n 20` veya doğrudan `ping 192.168.10.2`. Betik işletim
sisteminin `ping` komutunu çalıştırır ve `TTL=` içeren cevap satırlarını sayar (Türkçe/İngilizce
Windows'ta aynı çalışır); kayıp varsa çıkış kodu 1'dir.

**2) UDP echo** (yalnızca Debug derlemesi):

```powershell
python tools\udp_echo_test.py
```

```powershell
python tools\udp_echo_test.py -n 1000 -s 1472
```

Betik her isteğe 4 baytlık sıra numarası + rastgele bayt koyar, cevabın birebir aynı geldiğini
denetler; kayıp, bozuk ve geç gelen cevapları ayrı sayar, RTT min/ort/maks yazar. Seçenekler:
`--ip`, `--port`, `-n` (istek sayısı), `-s` (yük, 4–1472 bayt), `-t` (zaman aşımı, s), `-a` (aralık, s).
Kart Release ile çalışıyorsa 5000 portu kapalıdır; kart ICMP "port unreachable" döner ve betik bunu
açıkça söyler. 1472 bayttan büyük yük IP'de parçalanır; Plus-TCP parçalı paketleri varsayılan
ayarlarda atar (dokümandaki deney 7), bu yüzden betik buna izin vermez.

Betikler yalnızca Python 3 standart kütüphanesini kullanır. Kartsız olarak yerel bir echo sunucusuna
karşı denendi (normal, 300 × 1472 bayt, bilerek düşürülen/bozulan/geciktirilen paket, kapalı port).

## F1: protokol modülü, host testleri ve CI

### HANGAR çerçevesi (`firmware/App/proto`)

| Dosya | İçerik |
|---|---|
| `hangar_types.h` | Çerçeve düzeni (ofsetler), mesaj tipleri, düğüm adresleri, bayraklar — kablodaki her sabit burada |
| `crc16.c/.h` | CRC-16/CCITT-FALSE (0x1021, başlangıç 0xFFFF, yansıtma yok), 256 girişli tablo, bayt başına sabit süre |
| `frame.c/.h` | `cerceve_kodla()` / `cerceve_coz()` ve big-endian yardımcıları (`be16_*`, `be32_*`) |

Çerçeve (sürüm 2, big-endian): `A5 5A | VER | TYPE | SRC | DST | FLAGS | RSV | SEQ(2) | LEN(2) |
PAYLOAD(N) | CRC16(2) | TAG(16, yalnızca FLAGS.AUTH)`. CRC, VER'den yükün sonuna kadar hesaplanır.

- Dinamik bellek yok; çözme sıfır kopyadır (yük ve etiket işaretçileri alınan tamponun içini gösterir).
- Her UDP datagramı tam bir çerçevedir: datagram boyu, LEN ve AUTH bayrağından hesaplanan boya
  birebir eşit olmalı. Yük sınırı **1442 bayt**: etiketli en büyük çerçeve tam 1472 bayta (tek Ethernet
  çerçevesine parçalanmadan sığan UDP yükü) sığar.
- Çözme sırası SYNC → VER → LEN (önce sınır, sonra datagram boyu) → CRC; LEN tampon dışına taşamaz.
  RSV gönderirken 0 yazılır, alırken yok sayılır.
- Dokümandaki iki örnek doğrulandı: `"123456789"` → **0x29B1** ve "Mesaj tipleri" başlığının üstündeki
  E-STOP çerçevesi `A5 5A 02 7F 01 FF 00 00 00 2A 00 01 00 EE 34` (kodlayıcı bunu bayt bayt üretiyor).
- Aynı dosyalar IAR projesinde de (`App/proto` grubu) 0 uyarıyla derlenir. Henüz çağıran olmadığı
  için imaja bağlanmaz; F3'te robot otobüsü ve telemetri kullanacak.

### Host testleri (`tests/host`, Unity v2.7.0 + CMake)

PATH'te bir GCC (ör. MinGW-w64), CMake ve Ninja gerekir:

```powershell
cmake -S tests/host -B build/host -G Ninja -DCMAKE_C_COMPILER=gcc
```

```powershell
cmake --build build/host
```

```powershell
ctest --test-dir build/host --output-on-failure
```

- Uygulama kodu dokümandaki kuralla derlenir: `-Wall -Wextra -Werror -Wconversion`, ek olarak
  `-Wsign-conversion -Wpedantic`, C11.
- `test_crc16` (6 test): kontrol değeri 0x29B1, boş/NULL veri, parça parça hesap, dokümandaki çerçevenin
  CRC'si, tablonun bit bit referans hesapla karşılaştırılması.
- `test_frame` (18 test): dokümandaki E-STOP örneğinin kodlanması/çözülmesi, 0–1442 bayt yüklerle
  etiketli/etiketsiz gidiş-dönüş, bozuk SYNC/VER/LEN, kısa tampon, çerçevedeki **her tek bit hatasının**
  reddi, hatalı çözmenin çıkışa dokunmaması, kodlama hataları, big-endian yardımcıları.
- Kapsama (yerelde gcov): `crc16.c` ve `frame.c`'de satırların ve dalların **%100**'ü.
- Testlerin hatayı gerçekten yakaladığı ayrıca denendi: kodda bilerek yapılan 8 bozmanın (CRC
  başlangıcı, tablo değeri, ters CRC karşılaştırması, uzun datagram kabulü, SYNC/LEN denetimi, bayt
  sırası, CRC aralığı) **8'i de** test hatasına yol açtı.

### CI (`.github/workflows/ci.yml`)

Her push ve pull request'te Ubuntu 24.04 üzerinde üç iş:

| İş | Ne yapar | Kırmızı olur, eğer |
|---|---|---|
| Host testleri | Testleri AddressSanitizer + UBSan ile derleyip çalıştırır | derleme uyarısı, test hatası, bellek hatası |
| Kapsama | gcovr raporu (HTML, artifact olarak saklanır) | `firmware/App` satır kapsaması %85'in altına inerse |
| Statik analiz | cppcheck; stil + MISRA C:2012 eklentisi raporu artifact olarak saklanır | cppcheck hata/uyarı sınıfı bulgu verirse |

- Sonuçlar depo sayfasındaki **Actions** sekmesinde; kapsama ve statik analiz raporları her çalışmanın
  **Artifacts** bölümünden indirilir (GitHub'a giriş yapmış olmak gerekir).
- MISRA raporu şimdilik **engellemez**: sapmalar `docs/misra-deviations.md`'ye gerekçeleriyle yazıldıktan
  sonra engelleyici yapılacak (dokümandaki kural).
- Firmware CI'da derlenmez: IAR GitHub sunucularında yok. Karta giden donanımdan bağımsız kod
  (`firmware/App`) burada GCC ile, firmware'in tamamı geliştirici bilgisayarında IAR ile derlenir.
- `.gitattributes` satır sonu dönüşümünü kapatır (`* -text`): kopyalanan kütüphaneler orijinal
  arşivlerle bayt bayt aynı kalır; IAR dosyaları CRLF, uygulama kodu LF.
- `secrets.h` `.gitignore`'da (F7'de PSK için). Dokümana göre depo herkese açık olacağından her
  commit'ten önce gitleaks gibi bir tarama çalıştırılmalı; bu bilgisayarda gitleaks kurulu değil.

## Bellek haritası ve MPU

Tek kaynak `firmware/Core/Inc/mpu_config.h`; linker dosyası aynı adresleri kullanır.

| Adres | Boyut | Bellek | Kullanım | Önbellek |
|---|---|---|---|---|
| 0x0000'0000 | 64 KB | ITCM | ilk 1 KB **NULL koruması** (boş), sonrası `.textrw` | yok (TCM) |
| 0x0800'0000 | 2 MB | Flash | kod, sabitler, vektör tablosu | I + D |
| 0x2000'0000 | 128 KB | DTCM | değişkenler, **statik görev yığınları**, CSTACK | yok (TCM) |
| 0x2400'0000 | 512 KB | AXI SRAM | FreeRTOS heap (64 KB), ileride tablolar | WB-WA |
| 0x3000'0000 | 128 KB | SRAM1 (D2) | **DMA bölgesi**: ETH tanımlayıcıları + tamponları, `.dma_buffer` | **kapalı (MPU)** |
| 0x3002'0000 | 160 KB | SRAM2 + SRAM3 | genel (`.sram`) | WB-WA |
| 0x3800'0000 | 64 KB | SRAM4 (D3) | genel (`.sram`) | WB-WA |
| 0x3880'0000 | 4 KB | Backup SRAM | `.backup_sram` (kullanılmıyor) | WB-WA |

MPU bölgeleri (`firmware/Core/Src/mpu_config.c`; numarası büyük olan çakışan adreste geçerlidir):

| # | Taban | Boyut | Öznitelik | Amaç |
|---|---|---|---|---|
| 0 | 0x0000'0000 | 4 GB, alt bölge 0/1/2/7 kapalı | erişim yok, XN | 0x6000'0000–0xDFFF'FFFF (FMC/QSPI, kartta boş): spekülatif okuma ve yanlış işaretçi → MemManage |
| 1 | 0x0000'0000 | 1 KB | erişim yok, XN | NULL işaretçi → MemManage (DACCVIOL + MMARVALID) |
| 2 | 0x3000'0000 | 128 KB | Normal, önbelleksiz (TEX=1 C=0 B=0), XN | ETH paket tamponları |
| 3 | 0x3000'0000 | 1 KB | Device, paylaşılan (TEX=0 C=0 B=1 S=1), XN | ETH DMA tanımlayıcıları |

15 numara ileride görev yığını korumasına ayrıldı (dokümandaki "donanım stack koruması").
Kapsanmayan adreslerde varsayılan harita geçerlidir (`PRIVDEFENA`).

**Sıra** (`main.c`): saat → fault ayrımı (MemManage/BusFault/UsageFault + sıfıra bölme tuzağı) →
`mpu_config()` → `mpu_yerlesimi_dogrula()` → I-cache + D-cache → görevler → zamanlayıcı.

`mpu_yerlesimi_dogrula()` açılışta şunları denetler, biri tutmazsa `configASSERT` ile durur:

- her MPU bölgesinin RBAR/RASR değeri donanımdan geri okunduğunda tablodakine eşit ve bölge açık,
- `.RxDescripSection` / `.TxDescripSection` Device bölgesinde,
- `.EthBuffersSection` DMA bölgesinde, tanımlayıcılardan sonra ve 32 bayta hizalı.

Derlenmiş yerleşim (Debug map'inden):

| Bölüm | Adres | Boyut |
|---|---|---|
| `.RxDescripSection` / `.TxDescripSection` | 0x3000'0000 / 0x3000'0060 | 0x60 + 0x60 (4 + 4 tanımlayıcı) |
| `.EthBuffersSection` | 0x3000'0400 | 0x9300 = 24 × 1568 bayt |
| `ucHeap` (`.axi_sram`) | 0x2400'0000 | 0x1'0000 (64 KB) |
| DTCM toplam (değişken + yığınlar + CSTACK) | 0x2000'0000 | ~28 KB (Debug), ~25 KB (Release) |

Ethernet DMA (D2 alanı) DTCM'e erişemez; DMA'nın dokunduğu her şey SRAM1'dedir. Uygulama
tamponları (ör. echo tamponu) DTCM'de durabilir, çünkü Plus-TCP verilerini ağ tamponuna kopyalar.

## Görevler ve kesmeler

Öncelikler ve yığınlar dokümandaki görev tablosundan, tek kaynak `firmware/Core/Inc/gorev_tablosu.h`
(`configMAX_PRIORITIES = 13`). F0'da bulunanlar:

| Ad | Tür | Öncelik | Yığın (kelime) | Görevi |
|---|---|---|---|---|
| `TIM3_IRQHandler` | kesme | NVIC 1 | — | LED PWM periyodu; FreeRTOS API'si çağırmaz |
| `ETH_IRQHandler` | kesme | NVIC 5 | — | Ethernet DMA, `EMAC_STM32`'yi uyandırır |
| `EMAC_STM32` | görev | 11 | 1024 | Ethernet sürücüsü, PHY bağlantısını izler |
| `IP-task` | görev | 10 | 768 | Plus-TCP: ARP, IPv4, ICMP, UDP |
| `Tmr Svc` | görev | 9 | 384 | FreeRTOS yazılım zamanlayıcıları |
| `UdpEcho` | görev | 6 | 512 | UDP 5000 echo (yalnızca Debug) |
| `Nefes` | görev | 1 | 256 | LED nefes eğrisi, 1 ms |
| `IDLE` | görev | 0 | 256 | FreeRTOS |

- Bütün görevler zamanlayıcıdan **önce** ve **statik** oluşturulur (`xTaskCreateStatic`;
  idle/timer belleğini çekirdek sağlar: `configKERNEL_PROVIDED_STATIC_MEMORY`). IP ve EMAC görevlerini
  Plus-TCP oluşturur; `configSUPPORT_STATIC_ALLOCATION = 1` olduğu için onlar da statiktir.
- Heap (64 KB) yalnızca Plus-TCP'nin soketleri ve olay grupları için kullanılır (dokümandaki kural:
  dinamik bellek yalnızca Plus-TCP için açık).
- Soketlerde sonsuz bekleme yok (HNG-R-01): alma 1 s, gönderme 10 ms (`FreeRTOSIPConfig.h`).
  `UdpEcho` ağ hazır bildirimini de sonlu (1 s) beklemelerle bekler.
- **Kesme öncelik kuralı** (`configMAX_SYSCALL_INTERRUPT_PRIORITY = 5`, yani 0x50): NVIC 0–4
  FreeRTOS API'si çağıramaz (TIM3 burada), NVIC 5–15 `...FromISR` çağırabilir (ETH burada).

## Ağ ayarları (`firmware/Core/Inc/ag.h`, `firmware/Core/Inc/FreeRTOSIPConfig.h`)

- IPv4, statik adres **192.168.10.2/24**, ağ geçidi 192.168.10.1 (PC), DNS yok; DHCP, IPv6, TCP, DNS kapalı.
  TCP, F2'de Modbus için açılacak.
- MAC **02:48:4E:47:00:01** (`02` = yerel yönetilen + tekil, `48 4E 47` = "HNG"). Aynı ağa ikinci
  kart bağlanırsa son baytı değiştirin.
- 24 ağ tamponu × 1568 bayt (4'ü sürekli RX tanımlayıcılarında), bir UDP soketi en fazla 8 paket biriktirir.
- Ağ olay hook'u açık; `ipconfigSUPPORT_NETWORK_DOWN_EVENT = 1` (varsayılanı kapalı): böylece kablo
  çıkınca sürücü "ağ koptu" bildirir, `g_ag_durumu.dusme_sayisi` artar (F5'te Logger'a LINK_DOWN olur).
- Sıfır-kopya TX/RX (sürücü zorunlu kılar), IP/UDP/ICMP sağlama toplamı donanımda, zincirli RX mesajları.
  Wireshark'ta PC'nin gönderdiği paketlerde "checksum incorrect" görülmesi PC'nin kendi offload'udur.
- `ipconfigETHERNET_DRIVER_FILTERS_FRAME_TYPES` bilerek kapalı: açık olsaydı sürücü MAC'in L3
  filtresini kurardı; Plus-TCP içindeki ST ETH kopyası bu filtrenin IPv6 adres registerlarını hatalı
  yazıyor (üç kelimeyi de `MACL3A1R1R`'ye). Sürücünün bu tek seçenek için verdiği `#warning`
  `ipconfigPORT_SUPPRESS_WARNING` ile kapatıldı.
- **PHY:** LAN8742A, RMII. Pinler (hepsi AF11): PA1 REF_CLK, PA2 MDIO, PA7 CRS_DV, PC1 MDC, PC4 RXD0,
  PC5 RXD1, PG11 TX_EN, PG13 TXD0, PB13 TXD1 (`firmware/Core/Src/eth_msp.c`, register seviyesinde).
- **Rastgele sayı:** donanım RNG (HSI48). **HAL zaman tabanı:** `HAL_GetTick()` FreeRTOS tick'idir;
  SysTick FreeRTOS'ta kalır.

## Dosya yapısı

Dokümandaki depo yapısı (`hangar-3/`); bu depo onun ilk iki fazını içerir.

```
.github/workflows/ci.yml                  CI: host testleri, kapsama, statik analiz
firmware/
  App/proto/                              HANGAR çerçevesi: frame, crc16, hangar_types.h
  Core/Inc/gorev_tablosu.h                görev öncelikleri ve yığınları (tek kaynak, doküman tablosu)
  Core/Inc/mpu_config.h                   bellek haritası, MPU bölge numaraları, DMA bölgesi adresleri
  Core/Inc/FreeRTOSConfig.h               FreeRTOS yapılandırması
  Core/Inc/FreeRTOSIPConfig.h             FreeRTOS-Plus-TCP yapılandırması
  Core/Inc/stm32h7xx_hal_conf.h           ST HAL yapılandırması (yalnızca ETH için gerekenler)
  Core/Inc/ag.h                           statik IP, MAC, ağ durumu
  Core/Inc/udp_echo.h                     UDP echo portu, debug anahtarı, sayaçlar
  Core/Inc/nefes_led.h, system_clock.h
  Core/Src/main.c                         saat -> fault ayrımı -> MPU -> doğrulama -> cache -> görevler -> zamanlayıcı
  Core/Src/mpu_config.c                   MPU bölge tablosu, kurulum ve geri okuma denetimi
  Core/Src/ag.c                           RNG, ağ arayüzü/uç nokta, EMAC önceliği, Plus-TCP hook'ları
  Core/Src/udp_echo.c                     "UdpEcho" görevi
  Core/Src/eth_msp.c                      HAL_ETH_MspInit (RMII pinleri, ETH saatleri, kesme), HAL_GetTick
  Core/Src/nefes_led.c                    TIM3/TIM12 PWM, TIM3 kesmesi, "Nefes" görevi
  Core/Src/system_clock.c                 480 MHz saat ağacı
  Core/Src/freertos_hooks.c               FreeRTOS heap dizisi (AXI SRAM) + hata hook'ları
  Drivers/CMSIS/Include/                  ARM CMSIS-Core 6.4.0 (CMSIS_6 v6.4.0)
  Drivers/CMSIS/Device/ST/STM32H7xx/      ST cmsis-device-h7 v1.10.8
  Drivers/STM32H7xx_HAL_Driver/           ST stm32h7xx-hal-driver v1.11.7 (gereken alt küme)
  Middlewares/FreeRTOS-Kernel/            FreeRTOS-Kernel V11.3.3
  Middlewares/FreeRTOS-Plus-TCP/          FreeRTOS-Plus-TCP V4.4.2 (gereken alt küme)
  EWARM/                                  IAR projesi + linker dosyası
tests/host/                               Unity testleri + CMakeLists.txt
tests/host/unity/                         Unity v2.7.0 (unity.c/.h, unity_internals.h, LICENSE.txt)
tools/ping_test.py                        F0 kabul: N ping, kayıp sayımı
tools/udp_echo_test.py                    UDP isteği gönderip cevabı doğrular
docs/                                     (boş) ICD, zamanlama raporu, MISRA sapmaları buraya gelecek
```

## Kaynaklar (hepsi değiştirilmeden kopyalandı)

| Bileşen | Sürüm / kaynak |
|---|---|
| FreeRTOS-Kernel | V11.3.3, GitHub `FreeRTOS/FreeRTOS-Kernel` (`FreeRTOS-KernelV11.3.3.zip`, SHA-256 `dd728be9…8990f`, GitHub'ın yayınladığı özetle doğrulandı). CMSIS-RTOS sarmalayıcısı veya ST kopyası yok. |
| FreeRTOS-Plus-TCP | V4.4.2, GitHub `FreeRTOS/FreeRTOS-Plus-TCP` (`FreeRTOS-Plus-TCP-V4.4.2.zip`, SHA-256 `bea95f97…bf181`, GitHub özetiyle doğrulandı). `source/*.c` + `include/`, `BufferAllocation_1.c`, `Compiler/IAR`, `NetworkInterface/{include, Common/phyHandling.c, STM32/NetworkInterface.c, STM32/Drivers/H7}` |
| ST HAL | `STMicroelectronics/stm32h7xx-hal-driver` v1.11.7 (SHA-256 `df3184bb…efb360`): `hal.c`, `hal_rcc.c`, `hal_cortex.c` + gereken başlıklar |
| ARM CMSIS-Core | CMSIS 6.4.0 (Core(M) 6.4), GitHub `ARM-software/CMSIS_6` sürüm dosyası `ARM.CMSIS.6.4.0.pack` (8.052.954 bayt, SHA-256 `b43f0dc2…a4bfdb9`, GitHub'ın yayınladığı özetle doğrulandı; pack içindeki SHA-1 listesiyle 64 dosyanın hepsi doğrulandı). `CMSIS/Core/Include` klasörünün tamamı → `firmware/Drivers/CMSIS/Include`, `LICENSE` (Apache-2.0) → `firmware/Drivers/CMSIS/LICENSE` |
| Unity | v2.7.0 (16.07.2026), GitHub `ThrowTheSwitch/Unity` kaynak arşivi `Unity-2.7.0.zip` (410.879 bayt, SHA-256 `aa43b05e…f0cf3275`; GitHub kaynak arşivleri için özet yayınlamadığından `unity.c`, `unity.h`, `unity_internals.h` ve `LICENSE.txt`, etiketin işaret ettiği commit `b6763fb`'deki git nesne özetleriyle karşılaştırıldı). MIT lisansı → `tests/host/unity/LICENSE.txt` |
| ST CMSIS Device | `STMicroelectronics/cmsis-device-h7` v1.10.8 (SHA-256 `7e5a6385…d5b50`): başlıklar, `system_stm32h7xx.c`, `iar/startup_stm32h753xx.s` |

ETH sürücüsü olarak Plus-TCP'nin kendi H7 kopyası (`.../STM32/Drivers/H7/stm32h7xx_hal_eth*.c/.h`)
derlenir; include yolunda iki farklı `stm32h7xx_hal_eth.h` olmasın diye HAL klasörüne ST'nin ETH
dosyaları konmadı. Kopyalanan her dosya arşivdekiyle bayt bayt aynıdır (`cmp` ile doğrulandı).

## LED'ler, saat, PWM

| LED | Renk | Pin | Yöntem |
|---|---|---|---|
| LD1 | yeşil | PB0 | TIM3_CH3 (AF2), donanım PWM |
| LD2 | sarı | PE1 | Zamanlayıcı kanalı yok → TIM3 update + CC4 kesmeleriyle yazılım PWM |
| LD3 | kırmızı | PB14 | TIM12_CH1 (AF2), donanım PWM |

- **Saat:** LDO, VOS0; HSE 8 MHz (ST-LINK MCO, bypass) → PLL1 M1 × N120 / P2 = **480 MHz SYSCLK**;
  HCLK 240 MHz, APB'ler 120 MHz, flash 4 bekleme. HSE gelmezse HSI 64 MHz / 4 × 60 ile yine 480 MHz
  (`g_saat_kaynagi` hangisi olduğunu gösterir). RNG saati HSI48.
- **PWM:** zamanlayıcı saati 240 MHz, PSC 23 → 10 MHz, ARR 9999 → **1 kHz**, 10000 adım.
- **Nefes:** `((1 - cos 2πt) / 2) ^ 2.2`, 1000 elemanlı tablo, `Nefes` görevi her 1 ms'de bir adım →
  **1 Hz**. Ayarlar `firmware/Core/Inc/nefes_led.h`'de (`NEFES_FREKANS_HZ`, `PWM_FREKANS_HZ`, `PWM_COZUNURLUK`,
  `NEFES_GAMMA`); öncelik/yığın `gorev_tablosu.h`'de.
- **480 MHz doğrulama:** `MCO2_CIKISI_AKTIF 1` iken **PC9**'dan SYSCLK / 15 = 32 MHz çıkar;
  Live Watch'ta `SystemCoreClock` = 480000000.

## Notlar

- **CMSIS-Core 5.1 → 6.4.0 yükseltmesi ve MPU hatası.** Proje önceden FreeRTOS demosundan gelen
  CMSIS-Core 5.1'i kullanıyordu. O sürümdeki `ARM_MPU_RASR` / `ARM_MPU_RASR_EX` makroları SRD, SIZE ve
  **ENABLE** alanlarını hiç yazmıyordu (5.1.1'de düzeltildi). Bu yüzden ilk UDP sürümündeki SRAM3
  bölgeleri aslında **hiç açılmamıştı**: D-cache Ethernet tamponlarını da önbelleğe alıyordu ve
  sürücünün denetimi (yalnızca `MPU->CTRL.ENABLE`) bunu yakalayamıyordu. CMSIS-Core güncel resmi
  6.4.0'a yükseltildi ve MPU tablosu yine resmi `ARM_MPU_RASR` makrosuyla kuruluyor. Açılışta her bölge
  donanımdan geri okunup denetleniyor; benzer bir hata bir daha sessizce geçemez. İkili dosyadaki
  tablo çözüldü: 4 bölgenin hepsi açık, değerler yukarıdaki tabloyla ve geçici elle yazılmış makronun
  ürettiğiyle birebir aynı. CMSIS 6.4'te `ARM_MPU_Enable()` bariyerleri yazmadan sonra koyduğu için
  `mpu_config.c`'deki ek `__DSB()`/`__ISB()` kaldırıldı. Eski 5.1 dosyalarını proje içinde
  kullanan başka kod yoktu (`cmsis_armcc.h`, `core_cmFunc.h` vb.); ST HAL ve cmsis-device-h7 6.4 ile
  uyarısız derleniyor.
- **EMAC önceliği:** Plus-TCP V4.4.2 STM32 sürücüsü EMAC görevini sabit olarak
  `configMAX_PRIORITIES - 1` (= 12) ile oluşturur (`#ifndef` koruması yok). Dokümanda 12 Safety'nin
  olduğu için `ag.c`, sürücünün `pfInitialise` fonksiyonunu sarmalar ve görev oluştuğu çağrı biter
  bitmez önceliği 11'e indirir. Kütüphane değiştirilmedi; `pfInitialise` Plus-TCP'nin açık arayüzüdür.
- **Doküman ile farklar / tutarsızlıklar:**
  - "FreeRTOSIPConfig kritik ayarlar" listesi `ipconfigIP_TASK_PRIORITY 9` diyor, görev tablosu ve
    RTA ise IP = 10, Tmr Svc = 9. RTA'nın dayandığı görev tablosu esas alındı (IP 10).
  - EMAC yığını sürücüde sabit `4 × configMINIMAL_STACK_SIZE` = 1024 kelime (doküman 512).
  - Bellek haritası D2'nin tamamını (288 KB) Ethernet'e veriyor; burada yalnızca SRAM1 (128 KB)
    önbelleksiz DMA bölgesi yapıldı, SRAM2/3 önbellekli genel bellek olarak kaldı (Ethernet ~38 KB kullanıyor).
  - Dokümandaki kod örnekleri GCC sözdizimiyle (`__attribute__((section))`, `.ld` + `NOLOAD`). IAR
    karşılıkları: `@ "bolum"` / `#pragma location`, `__no_init`, ICF'de `do not initialize`.
- Fault işleyicileri şimdilik startup dosyasındaki boş döngüler: hangi fault olduğu debugger'da
  görülür; fault kaydı, `.noinit` kara kutu ve reset F5'te.
- 480 MHz (VOS0) yalnızca **rev V** STM32H753'te desteklenir; güncel NUCLEO-H753ZI kartları rev V'dir.
- **Kartta test (11.12.2026):** F0 kabulü geçti (yukarıdaki tablo). Wireshark gözlemleri:
  - Kart ping ve ARP cevaplarında isteğin 4 baytlık Ethernet CRC'sini (FCS) sona ekli geri
    gönderiyor (ping isteği 74, cevabı 78 bayt). Sebep Plus-TCP STM32 sürücüsünün
    `CRCStripTypePacket = DISABLE` ayarı ve bu cevapların alınan tampon yeniden kullanılarak
    gönderilmesi; cevaptaki 4 baytın isteğin FCS'iyle aynı olduğu hesaplanarak doğrulandı. IP başlığı
    gerçek boyu taşıdığı için zararsız; UDP echo cevaplarında yok.
  - Kartın kendiliğinden ARP duyurusu yaklaşık 30 s'de bir (Plus-TCP 10 s'de bir bakar, 20 s'den
    eski ise gönderir). Resetten sonra ilk duyuru 40 s'ye kadar gecikebilir.
- **Depo yapısı, dokümandan farklar:** yapılandırma başlıkları henüz `firmware/App/config/` yerine
  `firmware/Core/Inc/`'te; linker dosyası GCC `.ld` yerine IAR `.icf`; `Core/` CubeMX üretimi değil, elle
  yazıldı. IAR projesindeki yollar `$PROJ_DIR$`'e göreli olduğu için `firmware/` altına taşımada
  değişmedi; derlenen imaj taşımadan önceyle aynı boyda (Debug 41.936, Release 33.152 bayt kod).
