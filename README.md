# HANGAR-3 — F0 "Ağ temeli" + F1 "Host iskeleti ve protokol" + F2 "Modbus sunucusu ve GUI v0" + F3 "Filo çekirdeği" + F4 "Sipariş ve paylaşılan kaynaklar" + F5 "Arıza yönetimi, log ve güvenlik" + F6 "Arıza devri" + F7 "Kriptolu haberleşme" (NUCLEO-H753ZI, IAR EWARM)

[![CI](https://github.com/ardagmrkc/hangar-3/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/ardagmrkc/hangar-3/actions/workflows/ci.yml)

HANGAR-3 sistem tasarım dokümanının ilk sekiz fazı:

- **F0 Ağ temeli:** bellek haritası, MPU ve önbellek, Ethernet DMA tampon yerleşimi, **statik IP**,
  **ping** cevabı ve **UDP echo**.
- **F1 Host iskeleti ve protokol:** git deposu, HANGAR çerçevesi + CRC16 modülü (`firmware/App/proto`),
  PC'de çalışan Unity + CMake birim testleri, GitHub Actions CI.
- **F2 Modbus sunucusu ve GUI v0:** kartta Modbus TCP sunucusu (port 502) ve ICD register haritası,
  açılışta 12–16 robotluk filo; PC'de register'ları EasyModbus ile okuyan WinForms GUI (.NET 10),
  kartsız Modbus simülatörü ve kabul test betiği. Register haritası: [docs/icd.md](docs/icd.md).
- **F3 Filo çekirdeği:** kartta 16 robot görevi (x-y-z kinematik, depo içinde devriye; adım F3'te
  50 ms, F8 öncesi 2 ms), `BusRouter` otobüsü, `NetTx` ile UDP telemetri (F3'te 10 Hz, şimdi 500 Hz; port 5001) ve otobüs aynası (5002);
  Wireshark Lua dissector'ı; GUI'de canlı **Harita** sekmesi.
- **F4 Sipariş ve paylaşılan kaynaklar:** üç bitişik depolu yeni harita, `Dispatcher` görevi (karar
  ağacı, robot seçimi, iş tablosu), envanter, hücre rezervasyonu, sıra denetimli mutex'ler
  (JobTable → Reservation → Inventory) ve sayan semaforlar (ChargeSem, DockSem); Modbus'tan sipariş
  verme ve sipariş / ürün / iş tabloları; GUI'de **Siparişler** sekmesi; 50 siparişlik kabul betiği;
  bekleyen işin önceliğinin zamanla yükselmesi (yaşlanma) ve SUSPENDED ile **preemption**.
- **F5 Arıza yönetimi, log ve güvenlik:** resetten sağ çıkan fault kaydı (Modbus 400–431, GUI'de
  addr2line ile dosya:satır, BUILD_HASH), 32 baytlık ikili log + DTCM kara kutu + UDP 5003 + PC'de
  SQLite, 24 slotlu görev watchdog'u + IWDG + açlık denetçisi, boot döngüsü koruması (3 fault → SAFE),
  Safety görevi (PC13 butonu, depo modları, CAPS_OVERRIDE), debug'da 11 türlü hata enjeksiyonu;
  GUI'de **Mod ve güvenlik**, **Fault ve kara kutu**, **Log** sekmeleri.
- **F6 Arıza devri:** Dispatcher robot arızasını heartbeat (300 ms), robotun FAULT raporu ya da iş
  kirası (1000 ms) ile görür; işi epoch'u artırarak başka robota devreder, üstünde ürün kalan robot için
  RESCUE işi açar, ürünü zaten hedefte olan işi tamam sayar (tam bir kez). Modbus'tan robot arızası
  enjeksiyonu (debug), 1600–1631 devir sayaçları, FAULT_REPORT; GUI'de **Arıza devri** sekmesi.
- **F7 Kriptolu haberleşme:** kritik komutlar (E-STOP kaldırma, mod, yetenek, sipariş, sistem
  komutları) yalnızca AES-128-GCM ile şifrelenmiş ve etiketlenmiş **güvenli posta kutusundan** gider;
  oturum anahtarı her açılışta HKDF(PSK, SESSION_ID) ile türetilir, tekrarlanan ve reset öncesinden
  yakalanmış istekler reddedilir. UDP telemetri GMAC etiketlidir (Wireshark'ta okunur kalır). GCM
  TF-PSA-Crypto 1.3.0 ile yazılımda ya da açılış öz testinden geçerse **CRYP** donanımında (~10× hızlı);
  GUI'de **Güvenlik (F7)** sekmesi.

F0 donanımı:

- Çekirdek **480 MHz**, **orijinal FreeRTOS-Kernel V11.3.3** (14 öncelik, uygulama nesneleri statik)
- **Orijinal FreeRTOS-Plus-TCP V4.4.2**: IPv4 + UDP, **192.168.10.2/24**, MAC **02:48:4E:47:00:01**
- MPU: NULL koruması, arka plan koruması, **SRAM1 = önbelleksiz DMA bölgesi**; ardından I/D cache
- Debug derlemesinde **UDP 5000** echo (ICD: PC → STM32 portu yalnızca debug'da açık)
- Karttaki üç LED 1 Hz "nefes" alır (1 kHz PWM): yaşam belirtisi

| Faz | Kabul kapısı (yol haritası) | Durum |
|---|---|---|
| F0 | 1000 ping kayıpsız, UDP echo çalışıyor | **Geçti** (11.12.2026, kartta): `ping_test.py` 1000/1000; `udp_echo_test.py -n 1000 -s 1472` 1000/1000, RTT 0,5–1,0 ms |
| F1 | CI yeşil, CRC test vektörü geçiyor | **Geçti** (11.12.2026): GitHub Actions'taki ilk çalışmada üç iş de başarılı (host testleri ASan + UBSan ile, kapsama, cppcheck); `0x29B1` vektörü ve dokümandaki E-STOP çerçevesi testlerde |
| F2 | FC03, FC04, FC16 çalışıyor, Wireshark ile doğrulandı | **Geçti** (11.12.2026, kartta): `modbus_test.py` 36/36, `--hiz` 39/39; Wireshark'ta FC03/04/16 doğru ayrıştı, 12 bilinçli hatalı isteğin 12'si doğru exception koduyla döndü, hatalı paket yok; GUI v0 27 dakikada 43.359 isteği exception'sız okudu (ayrıntılar: "Kartta alınan sonuçlar") |
| F3 | 16 robot 10 Hz konum yayınlıyor, harita canlı | **Geçti** (11.12.2026, kartta): 3 Wireshark yakalamasında 16 / 15 / 13 robotluk filolar (tohuma göre), telemetri 100,000 ms (Modbus'tan 250 / 500 ms'ye geçti), robot başına 10 Hz heartbeat, SEQ kaybı ve CRC/LEN hatası 0, Modbus'ta 0 exception; E-STOP 3–8 ms'de otobüste, bütün robotlar bir sonraki heartbeat'te STOPPED. Testte bulunan saat hatası (+%0,84, ST-LINK MCO) giderildi: −%0,001 (ayrıntılar: "Kartta alınan sonuçlar (F3)"). PC'de: simülatörde `telemetri_test.py` 27/27, NUnit 44/44, host 99 test, IAR Debug/Release 0 hata / 0 uyarı |
| F4 | 50 sipariş sonuçlanıyor, Envanter tutarlı | **PC'de geçti** (12.12.2026): simülatöre karşı `siparis_test.py` 50/50 teslim, 11/11 denetim (envanter 746 örnekte tutarlı, kilit sırası ihlali 0); host'ta `test_senaryo` 4 tohumda 50/50 teslim; host 154 test, NUnit 61/61, `modbus_test.py` 60/60, `telemetri_test.py` 27/27, dissector 38/38, IAR Debug/Release 0 hata / 0 uyarı. **Kartta geçti** (14.12.2026): `siparis_test.py` 50/50 teslim, 11/11 denetim, 3784 s (simülatörde 3304 s robot zamanı; süre kapasiteyle sınırlı, aktif sipariş baştan sona 12) |
| F5 | 6 fault tipi doğru tip + dosya:satır; HANG / döngü / meşgul / deadlock ≤ 500 ms'de doğru görev adıyla reset; 3 fault → SAFE; buton E-STOP ≤ 5 ms; mod matrisi; kara kutu fault'tan sonra görünüyor | **PC'de geçti** (14.12.2026): host 189 test (watchdog zaman hesabı, mod matrisi, kara kutu koruma / döküm, `caps_valid`), NUnit 83 geçti + 6 HIL atlandı, simülatöre karşı uçtan uca (fault kaydı, 51 kayıtlık döküm, MODE_SET, NACK), `modbus_test.py` 65/65 (`--estop` ile 69/69), `telemetri_test.py` 22/22, dissector 63/63, IAR Debug/Release 0 hata / 0 uyarı (`HNG_IWDG_ENABLE=1`). **Kartta geçti** (14.12.2026, Debug, BUILD_HASH 6B6B0459): 11 enjeksiyon türünün hepsi beklenen kayıtla (1–3 `enjeksiyon.c` satırı, 4 STACK_OVF Dispatcher, 5 assert satırı, 6 IWDG Robot10, 7 açlık Dispatcher, 8 açlık Mesgul10, 9 `kilit.c:109`, 10 IWDG maske "Dispatcher, Robot10", 11 LOG_DROPS 473 ve SEQ boşluğu, reset yok); 3 fault → SAFE; SAFE'te enjeksiyon reddi; fault sonrası kara kutu (BOOT + FAULT_RECORD); mod matrisi (YANGIN, SIZINTI, BAKIM; SIZINTI'da kesilen iş `JOB_FAIL` sonuç 8); `modbus_test.py` 66/66; mavi B1 düğmesi E-STOP kuruyor (SYSTEM_STATE ESTOP, kaynak "buton (PC13)"). **Ölçülmedi:** takılmalarda ≤ 500 ms ve buton E-STOP ≤ 5 ms gecikmesi (lojik analizör yok; reset süresinin tasarım hesabı en kötü 486 ms, `test_wdg`) |
| F6 | Devir ≤ 500 ms; her iş tam bir kez bitiyor | **PC'de geçti** (14.12.2026): simülatöre karşı `failover_test.py` 44/44 (İLETİŞİM / MOTOR / BATARYA / TAKILI: tespit 362 / 57 / 92 / 906 ms, Dispatcher'ın ölçtüğü devir 0 ms, ürün taşıyan robotlarda RESCUE, 8/8 sipariş tam bir kez teslim, zombi yazmaları reddedildi); host 202 test (`test_devir` 7 tam simülasyon senaryosu), NUnit 85 geçti + 6 HIL atlandı, `modbus_test.py` 70/70, dissector 71/71, IAR Debug/Release 0 hata / 0 uyarı. **Kartta geçti** (14.12.2026, Debug): `failover_test.py` 49/49, `modbus_test.py` 73/73; dört arıza türünde devir tespitle aynı Dispatcher turunda (< 50 ms), RESCUE ve 2/2 sipariş tam bir kez teslim (ayrıntılar: "Kartta alınan sonuçlar (F6)") |
| F7 | Kritik komutlar AES-128-GCM (HNG-SEC-01); replay ve reset öncesi yakalanan mesaj reddediliyor (HNG-SEC-02); telemetri GMAC, Wireshark'ta okunur (HNG-SEC-03) | **Kartta geçti** (15.12.2026, Debug, CRYP etkin): deney 11 `guvenlik_deneyi.py replay` 7/7 (tekrar exception 03, REPLAY +1, `SEC_REPLAY` logunda isteğin CTR'ı), reset sonrası `oynat` 5/5 (yeni SESSION_ID, etiket tutmadı, `SEC_TAG_FAIL`); `modbus_test.py` 107/107 (düz yollar kapalı, posta kutusu komutları, CRYP öz testi ve ölçüm bloğu), `telemetri_test.py` 26/26 (her çerçevenin GMAC'i tuttu). CRYP öz testi rev V'de geçti; GCM yazılıma göre 9,5–12× hızlı. **Simülatörde:** deney 12 `kurcala` (ortadaki adam): kurcalanan 120 çerçevenin hepsinin etiketi tutmadı, GUI hiçbirini göstermedi; `modbus_test.py` 104/104. Host 25 dosya / 232 test, NUnit 117 geçti + 7 atlandı, dissector 85/85, IAR Debug/Release 0 hata / 0 uyarı |
| F8 | R_ölçülen ≤ R_RTA ≤ D; yığın payı ≥ %25; CPU ≤ %60 | **Kartta ölçüm tarafı geçti, analiz tarafı kaldı** (16.12.2026, WCET derlemesi: soğuk önbellek, 15 robot, 30 dakikalık WCS): 24,5 milyon işte deadline kaçırma 0; R_ölçülen ≤ D ve R_ölçülen ≤ R_RTA her görevde; CPU en çok %37,2; yığın payı en az %67; reset yok; Wireshark'ta 180017 Modbus isteğinin hepsi yanıtlandı. **Kaldı:** R_RTA ≤ D 10 görevde aşıyor (bütçe modeli U = %201,4): F8'de robot ve telemetri periyotları 2 ms'ye kısaldı, model her periyotta en kötü (soğuk) süreyi varsayar. Sonra Dispatcher hızlandırıldı (C_max 788 → 541 µs) ve bütçesi ölçümle 400'den 650 µs'e güncellendi; bu kod yalnızca 5 dakikalık koşularla ölçüldü, 30 dakikalık koşu tekrarlanmadı. Host 27 test dosyası, NUnit 118 geçti + 7 atlandı, IAR Debug/Release/WCET 0 hata / 0 uyarı (ayrıntılar: "F8: Zamanlama analizi") |

Uygulama kodu register seviyesindedir (ST CMSIS). ST HAL yalnızca Plus-TCP'nin STM32 Ethernet
sürücüsünün ihtiyaç duyduğu kadar (ETH + birkaç RCC/CORTEX fonksiyonu) derlenir.

## Açma / derleme / yükleme

1. `firmware/EWARM/nefes_led.eww` dosyasını IAR EWARM 9.70.4 ile açın.
2. **Debug** yapılandırmasını seçin (UDP echo yalnızca Debug'da), **Project → Make** (F7).
   Debug ve Release 0 hata / 0 uyarı ile derlenir.
3. Kartı ST-LINK USB'sinden bağlayın, **Project → Download and Debug** (Ctrl+D), sonra **Go** (F5).
4. Ethernet kablosunu karttaki RJ45'ten **doğrudan PC'ye** takın.
5. Bir kez: ST-LINK'in saat çıkışını **5 MHz**'e alın (aşağıda "ST-LINK saat çıkışı"). Alınmazsa kart
   yine çalışır, ama HSE yerine kendi HSI'sıyla.

Proje ayarları: cihaz `STM32H753ZI` (Cortex-M7, FPU VFPv5 çift hassasiyet), tanımlar `STM32H753xx`,
`HSE_VALUE=5000000`, `STM32H7` (Plus-TCP sürücüsü ailesini buradan seçer), `DATA_IN_D2_SRAM`
(`SystemInit` D2 SRAM saatlerini açar), Release'de ek olarak `NDEBUG`. Linker
`firmware/EWARM/stm32h753zi_flash.icf`, debugger ST-LINK. C include yolları: `firmware/Core/Inc`, `firmware/App/proto`, `firmware/App/fleet`,
`firmware/App/net`, `firmware/App/diag`, `firmware/App/safety`, CMSIS, HAL `Inc`,
FreeRTOS-Kernel `include` + `portable/IAR/ARM_CM4F`, Plus-TCP `source/include`,
`portable/Compiler/IAR`, `portable/NetworkInterface/include`, `portable/NetworkInterface/STM32/Drivers/H7`.

### ST-LINK saat çıkışı (bir kez)

NUCLEO-H753ZI'de HSE kristali yok; işlemcinin HSE'si karttaki ST-LINK'in (STLINK-V3E) MCO çıkışından
gelir. ST-LINK'in fabrika ayarı **HSI/2 = 8 MHz**'dir ve ST-LINK'in kendi iç RC osilatöründen
üretilir: bu kartta **%0,84 hızlı** ölçüldü (≈ 8,067 MHz; işlemci ≈ 484 MHz, 480 MHz sınırının
üstü; kartın saati saatte ≈ 30 s önden gider). Kristalden üretilen **HSE/5 = 5 MHz** seçilir
(ST-LINK'in 25 MHz kristali / 5; ST-LINK yazılımı V3J7M2 ve sonrası):

1. IAR'da hata ayıklama oturumunu kapatın (ST-LINK boşta olmalı).
2. STM32CubeProgrammer → **Firmware upgrade** (ST-LINK güncelleme penceresi) → **Refresh device list**
   → **Open in update mode**.
3. **MCO Output** menüsünden **HSE/5 (5 MHz)** seçin → **Upgrade**, %100'ü bekleyin.
4. Kartın USB kablosunu çıkarıp takın (ayarın güç kesilince kaldığını da böylece görürsünüz).

Firmware açılışta HSE frekansını işlemcinin HSI'sına karşı ölçer (`system_clock.c`, `hse_olc`;
LPTIM1 HSE darbelerini sayar, SysTick süreyi tutar). Yalnızca **4,5–5,5 MHz** ise HSE kullanılır;
başka bir değer (ST-LINK hâlâ 8 MHz'de, 6,25 / 8,33 MHz seçilmiş, saat yok) bu PLL ayarıyla işlemciyi
sınırın çok üstüne çıkaracağından (8 MHz → 768 MHz) **HSI yedeğine** geçilir. Live Watch:

| Değişken | ST-LINK 5 MHz | ST-LINK fabrika ayarı (8 MHz) |
|---|---|---|
| `g_saat_kaynagi` | 0 (HSE) | 1 (HSI) |
| `g_hse_olculen_hz` | 4.994.941 (bu kartta okundu) | ≈ 8.049.000 |
| `SystemCoreClock` | 480000000 | 480000000 |
| Kart saatinin sapması (`saat_olcumu.py`) | **−%0,001** (kristal; bu kartta ölçüldü) | **+%0,226** (HSI yedeği; bu kartta ölçüldü) |

`g_hse_olculen_hz` kartın HSI'sına karşı ölçülür, bu yüzden HSI'nın açılış anındaki hızı kadar sapar:
4.994.941, HSI'nın açılışta ≈ %0,1 hızlı olduğunu gösterir (ısındıktan sonra %0,22 ölçüldü; RC
osilatör sıcaklıkla kayar). Pencere ±%10 olduğundan bu fark önemsiz; işlemcinin saati bu ölçümden
değil, doğrudan HSE'den gelir.

Gerçek doğruluk PC'den ölçülür: robot heartbeat'lerinin SEQ'i (kart saatine göre sabit 100 ms'de bir,
UDP 5002; telemetri periyodu Modbus'tan değişebildiği için o kullanılmaz) Wireshark yakalama zamanına
ve bir NTP sunucusuna karşı sayılır (GUI açıkken de çalışır):

```powershell
python tools/saat_olcumu.py --arayuz "Ethernet 2" --sure 150
```

Eski firmware 8 MHz'i kabul ederken sonuç +%0,84'tü (saatte ≈ +30 s); yeni firmware 8 MHz'i reddedip
HSI'ya geçince +%0,226 (saatte ≈ +8 s); ST-LINK HSE/5'e alınınca **−%0,001** (yakalama saatine göre;
NTP'ye göre +%0,006 ± %0,054). Yani ≈ 8.400 ppm'lik hata, PC saatinin ölçebildiği ≈ 10 ppm düzeyine
indi. NTP'ye karşı belirsizlik betiğin yazdığı "en kötü durum" değeridir (150 s'de ≈ ±%0,05).

## PC kurulumu (bir kez)

Dokümandaki ağ: PC **192.168.10.1/24**, kart **192.168.10.2/24**, DHCP yok, ağ geçidi yok.
Yönetici PowerShell'de. Arayüz adı bilgisayara göre değişir (örneklerde `Ethernet 2`): kartın
takılı olduğu adaptörü `Get-NetAdapter` ile bulun; IP verildikten sonra
`(Get-NetIPAddress -IPAddress 192.168.10.1).InterfaceAlias` adı doğrudan verir. Sanal adaptörler
(VirtualBox, Hyper-V, VPN) de `Ethernet` gibi adlar taşıyabilir; yanlış adaptörü değiştirmeyin.

```powershell
Set-NetIPInterface -InterfaceAlias "Ethernet 2" -Dhcp Disabled
```

```powershell
New-NetIPAddress -InterfaceAlias "Ethernet 2" -IPAddress 192.168.10.1 -PrefixLength 24
```

```powershell
Set-NetConnectionProfile -InterfaceAlias "Ethernet 2" -NetworkCategory Private
```

F3'ten itibaren kart PC'ye UDP 5001–5003 gönderir (telemetri, otobüs aynası, log). Windows Güvenlik
Duvarı bunları kural olmadan uygulamaya ulaştırmaz (Wireshark görür, uygulama görmez — dokümandaki
deney 9). Kural yalnızca **Özel** profilde geçerlidir: ağ profili Ortak kalırsa (yukarıdaki
`Set-NetConnectionProfile`) telemetri yine gelmez; profili `Get-NetConnectionProfile` ile denetleyin.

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

Her push ve pull request'te Ubuntu 24.04 üzerinde beş iş:

| İş | Ne yapar | Kırmızı olur, eğer |
|---|---|---|
| Host testleri | Testleri AddressSanitizer + UBSan ile derleyip çalıştırır | derleme uyarısı, test hatası, bellek hatası |
| Kapsama | gcovr raporu (HTML, artifact olarak saklanır) | `firmware/App` satır kapsaması %85'in altına inerse |
| Statik analiz | cppcheck; stil + MISRA C:2012 eklentisi raporu artifact olarak saklanır | cppcheck hata/uyarı sınıfı bulgu verirse |
| Modbus simülatörü + GUI (F2, F3) | Simülatörü ASan + UBSan ile derler, `modbus_test.py`'yi ve (F3) `telemetri_test.py`'yi ona karşı çalıştırır; GUI çözümünü .NET 10 ile derler, NUnit testlerini (birim + simülatör) çalıştırır | Modbus / telemetri denetimi, derleme uyarısı, test hatası, kilit dosyasına uymayan NuGet paketi |
| Lua dissector (F3) | tshark'ı kurar, `wireshark/test_dissector.py` ile `hangar.lua`'yı bilinen çerçevelere karşı dener | alan, filtre ya da uzman uyarısı yanlışsa, Lua hatası |

- Sonuçlar depo sayfasındaki **Actions** sekmesinde; kapsama ve statik analiz raporları her çalışmanın
  **Artifacts** bölümünden indirilir (GitHub'a giriş yapmış olmak gerekir).
- MISRA raporu şimdilik **engellemez**: sapmalar `docs/misra-deviations.md`'ye gerekçeleriyle yazıldıktan
  sonra engelleyici yapılacak (dokümandaki kural).
- Firmware CI'da derlenmez: IAR GitHub sunucularında yok. Karta giden donanımdan bağımsız kod
  (`firmware/App`) burada GCC ile, firmware'in tamamı geliştirici bilgisayarında IAR ile derlenir.
- `.gitattributes` satır sonu dönüşümünü kapatır (`* -text`): kopyalanan kütüphaneler orijinal
  arşivlerle bayt bayt aynı kalır; IAR dosyaları CRLF, uygulama kodu LF.
- `secrets.h` `.gitignore`'da (F7'nin PSK'sı; bkz. [Anahtar yönetimi](#f7-anahtar-yönetimi-dürüst-sınırlar)).
  Dokümana göre depo herkese açık olacağından her commit'ten önce gitleaks gibi bir tarama
  çalıştırılmalı; bu bilgisayarda gitleaks kurulu değil.
- F7'den beri Python betikleri `cryptography` paketini ister (`hangar_guvenli.py`); CI bunu Ubuntu'nun
  `python3-cryptography` paketiyle kurar. CI'da `secrets.h` yoktur: simülatör ve betikler herkese açık
  örnek anahtarla çalışır.
- Linux x86-64'te `unsigned long` 64 bittir (Windows'ta ve ARM'da 32): `uint32_t`'ye giden maske ve
  sabitlerde `1UL` değil `1U` kullanılır, yoksa CI'daki `-Wconversion` hata verir (F4–F7 arasında CI bu
  yüzden kırmızıydı; 15.12.2026'da düzeltildi, beş iş de yeşil).

## F2: Modbus TCP sunucusu ve GUI v0

Kartta Modbus TCP sunucusu (port 502, Unit ID 1, en fazla 2 istemci) ve dokümandaki register
haritası; PC'de register'ları okuyan WinForms GUI. Register haritasının tamamı, durum kodlarının
sayısal değerleri, exception kuralları ve sınırlar: **[docs/icd.md](docs/icd.md)**.

### Firmware

| Dosya | İçerik |
|---|---|
| `App/net/regmap.c/.h` | Register haritası: adresler, okuma/yazma, aralık ve değer denetimi (donanımdan bağımsız) |
| `App/net/modbus_pdu.c/.h` | MBAP/PDU ayrıştırma, FC01–06 ve FC16, exception kodları (donanımdan bağımsız) |
| `App/net/policer.c/.h` | Token kovası: 100 istek/s, 20 isteklik patlama payı (HNG-T-04) |
| `App/net/modbus_srv.c/.h` | `ModbusSrv` görevi: dinleyen soket + 2 istemci, hepsi tek `FreeRTOS_select()` kümesinde |
| `App/fleet/robot.h`, `fleet_gen.c/.h` | Robot kaydı, 12–16 robotluk filo üretimi (HNG-F-01), tohumlu xorshift32 |
| `App/fleet/filo.c/.h` | Filo tablosu; görevler arası kopya kritik bölümde |
| `App/diag/reset_nedeni.c/.h` | `RCC_RSR` → `LAST_RESET_CAUSE` |

- `ModbusSrv` önceliği 8, yığını 1024 kelime (görev tablosu). Her istemcinin 260 baytlık kendi
  tamponu var: istek TCP'de parça parça da gelse, tek segmentte birden fazla istek de gelse doğru
  ayrılır (testlerde ikisi de denendi).
- Sonsuz bekleme yok (HNG-R-01): `select` en fazla 1 s, alma beklemesiz, gönderme 10 ms. Gönderme
  tamponu dolan (cevapları okumayan) istemcinin bağlantısı kapatılır.
- TCP ayarları (`FreeRTOSIPConfig.h`): soket başına RX/TX akış tamponu 2 × MSS (varsayılan 4 × MSS),
  kayan pencere tanımlayıcısı 32 (varsayılan 256), 20 s keep-alive (kopan bir GUI iki istemci yerinden
  birini sonsuza kadar tutmasın). İki bağlantı heap'ten yaklaşık 15 KB kullanır.
- TCP başlangıç sıra numarası donanım RNG'den (`ulApplicationGetNextSequenceNumber`, `ag.c`).
  `SESSION_ID` her açılışta RNG'den yeni üretilir.
- `main.c` açılışta `RCC_RSR`'yi okuyup temizler (`RMVF`); `reset_nedeni.h`'deki bit konumlarının
  CMSIS ile aynı olduğu derleme anında denetlenir.
- IAR: Debug ve Release 0 hata / 0 uyarı. Kod 64.070 / 52.692 bayt (F0'da 41.936 / 33.152).

Kart testinde Live Watch'a `g_modbus` ekleyin:

| Alan | Beklenen |
|---|---|
| `aktif_istemci` | GUI açıkken 1; GUI + test betiği 2 |
| `istek` / `istisna` | `istek` sürekli artar; `istisna` yalnızca bilerek hatalı isteklerde |
| `polis_dusurulen` | `modbus_test.py --hiz` sonrası artar |
| `gecersiz_cerceve`, `gonderme_hatasi` | 0 |
| `sistem_durumu` | 1 (RUN); E-STOP'tan sonra 2 |
| `en_az_bos_heap` | birkaç dakikalık kullanımdan sonra sabit kalmalı (sızıntı yok) |

### Kart testi

Kartı yükleyin (Debug veya Release), kablo PC'ye takılı. GUI kapalıyken:

```powershell
python tools/modbus_test.py
```

Betik yalnızca Python standart kütüphanesini kullanır ve 36 denetim yapar: sistem bloğu, robot
tablosu (GUI gibi üç istekte), FC01/02/03/05/06/16, exception 01/02/03/0B, birleşik ve bölünmüş TCP
istekleri, üçüncü istemcinin reddi, 200 isteklik gecikme ölçümü. Yazdığı ayarları sonunda eski
değerlerine döndürür. Hız sınırı denemesi (+3 denetim):

```powershell
python tools/modbus_test.py --hiz
```

1 s'de 300 istek gönderir; 100/s + 20 patlama payının üstündekiler exception 06 almalı,
`NET_POLICED_DROPS` artmalı. `--estop` E-STOP'u dener (+3 denetim); kart **reset düğmesine basılana
kadar** ESTOP'ta kalır. GUI ile betiği aynı anda çalıştırmayın: ikisinin toplamı 100 istek/s'yi
aşabilir (GUI tek başına ~25 istek/s).

### Wireshark ile kabul (dokümandaki deney 2 ve 3)

Wireshark'ta kartın bağlı olduğu Ethernet arayüzünde yakalamayı başlatın, `python tools/modbus_test.py`
çalıştırın, yakalamayı durdurup şu filtrelere bakın:

| Filtre | Görülmesi gereken |
|---|---|
| `tcp.port == 502` | Başta SYN → SYN/ACK → ACK, sonda FIN'ler |
| `modbus.func_code == 3` | "Read Holding Registers": istekte Reference Number ve Word Count, cevapta register değerleri |
| `modbus.func_code == 4` | "Read Input Registers": ilk istekte Word Count 22, robot isteklerinde 125 / 125 / 6 |
| `modbus.func_code == 16` | MBAP başlığı: Transaction Identifier, Protocol Identifier 0, Length, **Unit Identifier 1**; istekte 4 register |
| `modbus.exception_code` | 01, 02, 03, 0B (`--hiz` ile 06) cevapları "Exception" olarak ayrışır |
| `_ws.malformed` | **hiç paket olmamalı** |

Kaydedilmiş bir yakalamayı (ör. `f2.pcapng`) komut satırından da çözebilirsiniz:

```powershell
& "C:\Program Files\Wireshark\tshark.exe" -r f2.pcapng -Y "modbus.func_code == 16" -V
```

### Kartta alınan sonuçlar (11.12.2026)

| Test | Sonuç |
|---|---|
| `modbus_test.py` | 36/36; 200 istekte RTT en az 0,29 / medyan 0,51 / en çok 1,20 ms |
| `modbus_test.py --hiz` | 39/39; 300 isteklik selde 26 istek işlendi, 274'ü exception 06 aldı, `NET_POLICED_DROPS` 0 → 274 |
| Wireshark (745 paket) | FC01, 02, 03, 04, 05, 06, 16 doğru ayrıştı; `_ws.malformed` 0. Betiğin bilerek gönderdiği 12 hatalı isteğin hepsi beklenen kodu aldı (03 ×4, 02 ×5, 01 ×2, 0B ×1). FC16 isteğinde Protocol Identifier 0, Unit Identifier 1, 4 register (250, 3, 0xCAFE, 0xF00D). Tek segmentteki 3 istek 3 ayrı cevap aldı. Tek uyarı: kartın üçüncü istemciye gönderdiği RST (Windows iki kez daha denediği için 3 tane) |
| GUI v0 | 27 dakika kesintisiz: 43.359 istek (~27 istek/s), 0 exception, FC04 0–21 gecikmesi 0,30 ms; 15 robot; en az boş ağ tamponu 19 / 24. Kart resetlenince kendiliğinden yeniden bağlandı, `SESSION_ID` değişimini ve PIN reset nedenini gösterdi |

### PC simülatörü (kartsız)

`tests/host/sim/modbus_sim.c`, firmware'in donanımdan bağımsız Modbus kodunu (regmap, modbus_pdu,
policer, fleet_gen) Winsock / BSD soketlerinin arkasında çalıştırır: istek işleme kartla birebir aynı,
yalnızca soket katmanı farklı. Host testleriyle birlikte derlenir; argümanlar port ve filo tohumu:

```powershell
build\host\modbus_sim.exe 1502 12345
```

Başka bir pencerede:

```powershell
python tools/modbus_test.py --ip 127.0.0.1 --port 1502 --hiz --estop
```

Bu bilgisayarda simülatöre karşı: **42 denetimin 42'si geçti**, RTT medyanı 0,46 ms; 300 isteklik
selde 21 istek işlendi (20 patlama + 1), 279'u exception 06 aldı. Loopback'te tshark ile yakalanan
trafikte FC 01, 02, 03, 04, 05, 06, 15, 16, 43 ve exception 01/02/03/06/0B cevapları ayrıştı, hatalı
paket yok; tek segmentte gelen üç istek üç ayrı Modbus PDU'su olarak çözüldü. Tek uyarı, üçüncü
istemcinin reddindeki beklenen RST.

### GUI v0 (`gui/`)

| Proje | Hedef | İçerik |
|---|---|---|
| `Hangar.Core` | net10.0 | ICD sabitleri, register çözücüler, EasyModbus sarmalayıcısı, `ModbusWorker` (arayüzden bağımsız) |
| `Hangar.Gui` | net10.0-windows | WinForms: bağlantı satırı; Sistem, Robotlar, Mod / Güvenlik sekmeleri; durum çubuğu |
| `Hangar.Tests` | net10.0 | NUnit: birim, simülatör (`Sim`) ve kart (`HIL`) testleri |

Gereken: Visual Studio 2026 (".NET masaüstü geliştirme" iş yükü) veya .NET 10 SDK. Visual Studio'da
`gui/Hangar.slnx`'i açıp `Hangar.Gui`'yi başlangıç projesi yapın ya da:

```powershell
dotnet run --project gui/Hangar.Gui
```

- **ModbusWorker:** EasyModbus `ModbusClient` thread-safe değil; bağlantıyı tek bir arka plan görevi
  kullanır. Yazma komutları (E-STOP, ayarlar, coil'ler) `Channel` ile gelir ve okumalardan önce
  işlenir; arayüz `IProgress` ile güncellenir. Okuma planı: 5 Hz sistem bloğu + robot blokları
  (4 istek), 1 Hz ayarlar / coil / DI / arıza kaydı / zamanlama tablosu (5 istek); toplam ~25 istek/s.
- **Bağlantı koparsa** 0,5 → 1 → 2 → 4 → 8 s aralıklarla yeniden dener; bağlanınca önce `SESSION_ID`'yi
  okur, değişmişse "Kart yeniden başlamış" yazar ve ayar alanlarını karttan tazeler.
- **E-STOP düğmesi** hiçbir durumda pasifleşmez ve onay sormaz. Exception'lar (ör. 02, 06) durum
  çubuğunda metin olarak görünür.
- **EasyModbusTCP 5.6.0'ın üç eksiği** simülatörde bulundu ve `EasyModbusBaglanti` katmanında kapatıldı:
  1. Exception **06** ve **0B** cevaplarını tanımıyor, hata atmadan **0 döndürüyor**: GUI kartın meşgul
     olduğunu bilmeden sıfırları gerçek veri sanırdı. Ham cevap `ReceiveDataChanged` olayıyla yakalanıp
     her cevapta exception biti denetleniyor.
  2. Cevabın transaction id'sini ve uzunluğunu denetlemiyor; uyuşmazlıkta bağlantı yeniden kuruluyor.
  3. Register'ları işaretli döndürüyor (0xCAFE → −13570); `ushort`'a çevriliyor.
- EasyModbus .NET Framework 4.0 için derlenmiş; .NET 10'da `System.IO.Ports` paketini ayrıca istiyor
  (seri port kullanılmasa da; yoksa `FileNotFoundException`).
- Testte yakalanıp düzeltilen bir tasarım hatası: worker ilk sürümde her yazmadan sonra bütün tabloyu
  (9 istek) yeniden okuyordu; art arda üç yazma kartın 20 isteklik patlama payını aşıp exception 06
  alıyordu. Şimdi yalnızca etkilenen register'lar okunuyor (coil: 3, ayar: 1 istek).

### NUnit testleri

```powershell
dotnet test gui/Hangar.slnx
```

| Grup | Test | Ne denetler |
|---|---|---|
| `CozucuTestleri` | 9 | 32 bit üst-kelime-önce çözümü (EasyModbus `HighLow` ile 1000 rastgele değerde aynı), negatif koordinat, sistem ve robot bloğu |
| `IcdUyumTestleri` | 2 | C# sabitleri ve durum kodları C başlıklarıyla aynı (başlıklar test sırasında okunur) |
| `WorkerTestleri` | 13 | okuma planı, geri çekilme süreleri, `SESSION_ID` değişimi, 06'da yarım tablo gösterilmemesi, E-STOP, kopma, art arda komutlar |
| `SimulatorTestleri`, `SimulatorEstopTestleri` (`Sim`) | 9 | gerçek EasyModbus + simülatör: 06 ve 0B'nin sıfır olarak sızmaması, üçüncü istemci, uçtan uca worker, E-STOP |
| `KartTestleri` (`HIL`) | 6 | kart; `HANGAR_KART_IP` verilmezse atlanır |

Bu bilgisayarda 33 test geçti, 6 HIL testi atlandı; art arda üç çalıştırmada sonuç aynı. Kartta:

```powershell
$env:HANGAR_KART_IP = "192.168.10.2"; dotnet test gui/Hangar.slnx --filter TestCategory=HIL
```

HIL'deki E-STOP testi ayrıca `$env:HANGAR_KART_ESTOP = "1"` ister (sonra kartı resetleyin).

### Host testleri (F2 eklemeleri)

`tests/host` altında beş yeni test dosyası, 47 test: `test_regmap.c` (13), `test_modbus.c` (16),
`test_fleet_gen.c` (7), `test_policer.c` (6), `test_reset_nedeni.c` (5). Toplam 7 dosya, 71 test.
Kapsama: `modbus_pdu.c`, `policer.c`, `reset_nedeni.c`, `fleet_gen.c` ve `regmap.c`'de satırların
%100'ü; dallar `regmap.c`'de %95,5, `fleet_gen.c`'de %93,8, diğerlerinde %100. Kodda bilerek yapılan 9
bozmanın 9'u test hatasına yol açtı (FC03/04 sınırı, exception biti, MBAP uzunluğu, blok sınırı,
kelime sırası, atomik olmayan FC16, E-STOP'un Modbus'tan kalkması, kova karşılaştırması, batarya
aralığı).

## F3: Filo çekirdeği

Kartta 16 robot görevi kendi depolarında devriye gezer; konumları 10 Hz UDP telemetriyle PC'ye,
robotlar arası otobüs mesajları (heartbeat, E-STOP) yayınla Wireshark'a ve GUI'ye gider. Kabul
ölçütü (yol haritası): **16 robot 10 Hz konum yayınlıyor, harita canlı.** UDP portları, 26 baytlık
telemetri kaydı, otobüs mesajları ve yönlendirme kuralı: [docs/icd.md](docs/icd.md#udp-akışları-f3).

```
Robot10 .. Robot1F (öncelik 10)     bus_gonder (beklemesiz)
  2 ms adım, 100 ms heartbeat   ───────────────────────────►  BusQueue (64 × 64 B)
        ▲  inbox (8 × 64 B)                                           │
        │                                                             ▼
        └──────────── DST'ye göre kopya (FF, FA/FB/FC, 10–1F) ── BusRouter (5) ── heartbeat zamanı
                                                                      │ ayna
SysEvents (ESTOP biti) ◄── ModbusSrv (coil 0)                         ▼
filo tablosu (kritik bölüm) ─── 500 Hz ──►  NetTx (6) ◄──── TxQueue (32 × 128 B)
                                              │  tek UDP soketi, turda ≤ 8 çerçeve
                                              ├─► 192.168.10.1:5001   TELEMETRY
                                              └─► 192.168.10.255:5002 otobüs aynası
```

### Firmware (F3)

| Dosya | İçerik |
|---|---|
| `App/fleet/kinematik.c/.h` | 2 ms adımlı (F3'te 50 ms) x-y-z hareket; parça aynı doğrultuda uzatılabilir (duraksız gidiş): ivme 1000 mm/s², tipin v_max'ı; frenleme tam ayrık eğriyle (hedefi aşmaz, son adımda hız sıçraması yok) |
| `App/fleet/yol.c/.h` | 3 depo × 36 hücre + 26 koridor düğümü = 134 düğüm; BFS en kısa yol, engel listesi |
| `App/fleet/davranis.c/.h` | Devriye: kendi deposunda rastgele hücre; çatallılar raf seviyesine kalkar, drone 6000 mm'de uçar, KONTROL ve YÜKLEYİCİ yatayda yerinde; batarya 400 m'de %1 düşer, %20 altında yeni devriye başlamaz |
| `App/fleet/robot_gorevi.c/.h` | 16 statik görev `Robot10`..`Robot1F`; inbox'ı bir sonraki adım sınırına (2 ms) kadar bekler, 100 ms'de bir HEARTBEAT |
| `App/fleet/filo.c/.h` | Filo tablosu; nesil sayacı (yeniden üretimde eski filonun geç kalan yazmaları atılır), heartbeat zamanları |
| `App/net/bus.c/.h` | 64 baytlık otobüs mesajı, DST yönlendirme maskesi, HEARTBEAT / E-STOP hazırlama |
| `App/net/bus_router.c/.h` | `BusRouter` görevi: DST'ye göre inbox'lara dağıtır, heartbeat'i kaydeder, her mesajı 5002'ye aynalar |
| `App/net/telemetri.c/.h` | 26 baytlık robot kaydı, TELEMETRY çerçevesi (16 robot = 430 bayt) |
| `App/net/net_tx.c/.h` | `NetTx` görevi: UDP soketinin tek sahibi; telemetri 5001, ayna 5002 |
| `App/safety/sys_olaylar.c/.h` | `SysEvents` olay grubu: ESTOP biti (F4'te depo olayları) |

Dokümandaki kurallar ve karşılıkları:

- **Kuyruklar yayın yapmaz:** E-STOP hem `SysEvents`'teki ESTOP bitiyle hem FF hedefli otobüs
  mesajıyla gider. Mesajı alan robot hemen durur; almasa da bir sonraki adımda biti görür.
- **Robot döngüsü** `vTaskDelay` değil `xQueueReceive(inbox, kalan)` ile bir sonraki adım sınırına
  (F3'te 50 ms, şimdi 2 ms) kadar bekler: mesaj gelirse beklemeden işlenir. Robotların yarısı tek,
  yarısı çift tick'te başlar (16 görev aynı tick'te uyanmasın); sınırı kaçıran robot yeniden hizalanır ve `gecikme` sayacı artar.
- **NetTx tek soket sahibidir;** diğer görevler `TxQueue`'ya beklemeden bırakır (dolarsa sayaç artar).
  **Sınırlı iş:** NetTx bir turda (10 ms) en fazla 8 ayna çerçevesi gönderir.
- **Robot kaydı kopyaları** kısa kritik bölümde (robot başına ayrı; yeniden üretim tek bölümde).
- **Yönlendirme** dokümandan bilinçli sapma: mesajlar bütün inbox'lara değil DST'ye göre teslim
  edilir (gerekçe `bus_router.h` ve `docs/icd.md`'de).
- **`RNG_SEED`:** karttakinden farklı bir tohum yazılınca filo hemen yeniden üretilir; register her
  zaman kullanılan tohumu gösterir. **Tohum 73 → 16 robot** (7 tipin hepsi, depolarda 5 / 6 / 5);
  açılışta tohumu donanım RNG seçer (12–16 robot). `TELEMETRY_ENABLE` açılışta 1.
- Görev yığınları DTCM'de; kuyruklar ve robot bağlamları (~21,5 KB) `__no_init` ile AXI SRAM'de.
- IAR: Debug ve Release 0 hata / 0 uyarı. Kod 72.182 / 60.200 bayt (F2'de 64.070 / 52.692).

### PC simülatörü (F3)

`modbus_sim` artık filoyu da çalıştırır: aynı `davranis` / `kinematik` / `yol` kodu kartla aynı adımla (2 ms),
telemetri ve heartbeat'ler UDP ile (varsayılan 127.0.0.1:5001 / 5002). Argümanlar:
`modbus_sim [port] [tohum] [--udp IP] [--tlm PORT] [--bus PORT]` (port 0 = gönderme).

```powershell
build\host\modbus_sim.exe 1502 73
```

Başka bir pencerede (GUI kapalıyken: UDP 5001'i aynı anda tek program dinleyebilir):

```powershell
python tools/telemetri_test.py --ip 127.0.0.1 --port 1502 --tohum 73 --estop
```

`telemetri_test.py` 5 s dinler ve 27 denetim yapar: çerçeve biçimi ve CRC, periyot ve jitter, SEQ
kaybı, robot id'leri, konumların depo ve z sınırları, hızların tipin v_max'ı altında kalması,
çerçeveler arası sıçrama olmaması, robotların hareket etmesi (MOVE yeteneği olmayanların yerinde
kalması), robot başına 10 Hz heartbeat ve SEQ sürekliliği, `HB_AGE` < 300 ms, `TELEM_PERIOD_MS`
200 → 5 Hz, `TELEMETRY_ENABLE` kapat / aç ve `--estop` ile E-STOP (5002'de E-STOP çerçevesi, bütün
robotlar STOPPED ve hız 0, konumlar donuk). Telemetri hiç gelmezse güvenlik duvarı komutlarını yazar.

Bu bilgisayarda simülatöre karşı: **27 denetimin 27'si geçti.** 5 s'de 50 telemetri çerçevesi,
periyot ortalaması 100,0 ms (en az 98,5, en çok 101,6, sapma 0,7 ms); 800 otobüs çerçevesi, bozuk
yok; her robottan 10,0 Hz heartbeat, `HB_AGE` 8–32 ms; E-STOP çerçevesi yazmadan 0,2 ms sonra geldi.
Simülatör UBSan (tuzak kipi) ile derlenip aynı testten yine 27/27 geçti. `modbus_test.py --hiz
--estop` 43/43 (yeni denetim: tohum yazılınca filo yeniden üretilir, eski tohumla aynı filo geri gelir).

### Wireshark Lua dissector (`wireshark/hangar.lua`)

UDP 5001 / 5002 / 5003'teki HANGAR çerçevelerini çözer: başlık alanları, bayraklar, CRC (hesaplanan
değerle karşılaştırılır), TELEMETRY'de 16 robotun alanları, HEARTBEAT ve E-STOP yükleri. Bilgi
sütununda tip, kaynak → hedef ve SEQ görünür. Bozuk CRC, LEN, VER ve 26'nın katı olmayan telemetri
yükü **uzman uyarısı** olur (`Analiz → Uzman Bilgisi`).

Kurulum: dosyayı Wireshark'ın kişisel Lua eklenti klasörüne kopyalayın (yeri `Yardım → Hakkında →
Klasörler → Personal Lua Plugins`; Windows'ta genellikle `%APPDATA%\Wireshark\plugins`) ve
Wireshark'ı yeniden başlatın ya da `Analiz → Lua Eklentilerini Yeniden Yükle` (Ctrl+Shift+L).
Kopyalamadan denemek için: `tshark -X lua_script:wireshark\hangar.lua -r yakalama.pcapng`.

Örnek filtreler: `hangar`, `hangar.type == 0x02` (telemetri), `hangar.type == 0x7f` (E-STOP),
`hangar.robot.id == 0x13`, `hangar.src == 0x13 && hangar.type == 0x01` (bir robotun heartbeat'i),
`hangar.crc.bad || hangar.len.bad` (bozuk çerçeveler).

`python wireshark/test_dissector.py` dokümandaki E-STOP ve `test_telemetri.c`'deki altın kayıttan
pcap üretip tshark'a yükletir: tshark 5.0.0 ile **19 denetimin 19'u geçti**. Simülatörden yakalanan
341 gerçek pakette (20 telemetri, 321 heartbeat) uzman uyarısı yok.

### GUI v1 (F3 eklemeleri)

- **Harita sekmesi** (`HaritaPaneli`, çift tamponlu GDI+): üç deponun 6 × 6 ızgarası ve transfer
  koridoru üstten; robotlar duruma göre renkli (arıza kırmızı), drone elmas, z > 0 olanlarda siyah
  halka ve yükseklik, hareket yönünde 1 s'lik yol oku. F3'te 10 Hz yenilenirdi; şimdi ekran hızında
  (~60 Hz) en son telemetriyle çizilir (bkz. "Hız ve akıcılık").
- Altında: telemetri hızı (Hz), çerçeve sayısı, **SEQ boşluğu**, CRC hatası, son paketin yaşı; 5002'de
  son 1 s'de heartbeat gelen robot sayısı ve E-STOP çerçevesi sayısı.
- 3 s telemetri gelmezse nedeni yazılır: `TELEMETRY_ENABLE` kapalı, port başka programda, ya da
  Modbus bağlı olduğu hâlde UDP gelmiyorsa güvenlik duvarı komutları.
- `UdpDinleyici` (Hangar.Core): 5001 ve 5002'yi arka planda dinler; Modbus bağlantısından bağımsızdır.
- **Mod / Güvenlik:** "Ayarları karta yaz" artık yalnızca holding 0–1'i yazar; tohum ayrı **"Filoyu bu
  tohumla yeniden üret"** düğmesiyle (holding 2–3, FC16). Böylece telemetri periyodunu değiştirmek
  filoyu yeniden üretmez.

NUnit (F3 eklemeleri): `CerceveTestleri` (9: CRC vektörü, dokümandaki E-STOP baytları, altın robot
kaydı, 430 baytlık telemetri, bozuk çerçeve türleri, dinleyicinin SEQ boşluğu / taşması ve tutulan
port bildirimi), `SimulatorUdpTestleri` (1: tohum 73 → 16 robot, 8–12 Hz, SEQ kaybı yok, 16 robottan
heartbeat, E-STOP'tan sonra hepsi STOPPED), tohumla yeniden üretim testi (1); `IcdUyumTestleri`
çerçeve, UDP ve dünya sabitlerini ve `HNG_TIP_*` kodlarını da C başlıklarıyla karşılaştırır. Robot
konum denetimi sabit değerden aralığa çevrildi (robotlar artık hareket ediyor). Bu bilgisayarda
HIL dışındaki **44 testin 44'ü geçti**, art arda üç çalıştırmada sonuç aynı.

### Host testleri (F3 eklemeleri)

Dört yeni dosya, 28 test: `test_kinematik.c` (6: ivme ve hız sınırı birçok uzunluk / hızda, hedefe
tam varış, süre ideal + 3 adımı geçmez, E-STOP ve devam), `test_yol.c` (6: en kısa yollar, A → C
koridordan, engeller, en kötü durum 33 düğüm), `test_davranis.c` (10: tip sınırları, çatal ve drone
yüksekliği, MOVE'suz robotlar, E-STOP aynı adımda, FAULT, batarya, belirlenimcilik, bütün filo),
`test_telemetri.c` (6: altın kayıt, 430 bayt, hatalar, yönlendirme maskeleri, dokümandaki E-STOP
baytları, heartbeat). Toplam 11 dosya, 99 test. `firmware/App` satır kapsaması %99,1 (yeni
modüller: `yol.c`, `telemetri.c`, `bus.c` %100; `kinematik.c` ve `davranis.c` %96,9).

### Kart testi (F3)

1. Firmware'i yükleyin (Debug). Kablo PC'ye takılı, GUI kapalı.
2. Bir kez, yönetici PowerShell'de (arayüz adı için "PC kurulumu"):

   ```powershell
   Set-NetConnectionProfile -InterfaceAlias "Ethernet 2" -NetworkCategory Private
   ```

   ```powershell
   New-NetFirewallRule -DisplayName "HANGAR-3 UDP 5001-5003" -Direction Inbound -Protocol UDP -LocalPort 5001-5003 -Action Allow -Profile Private
   ```

3. Telemetri kabulü (kartı 16 robotlu tohuma geçirir):

   ```powershell
   python tools/telemetri_test.py --tohum 73
   ```

   `--estop` eklenirse E-STOP da denenir; sonra kartı resetleyin.
4. Wireshark'ta Lua dissector'la yakalayın: `hangar` filtresiyle 5001'de telemetri (açılışta 500 Hz;
   F3'te 10 Hz idi), 5002'de robot başına 10 Hz heartbeat; `hangar.crc.bad || hangar.len.bad` boş kalmalı.
5. GUI'yi açın: **Harita** sekmesinde 16 robot hareket ediyor, telemetri ~500 Hz, SEQ boşluğu 0.

Live Watch'a ekleyin:

| Değişken | Beklenen |
|---|---|
| `g_net_tx.telemetri` | saniyede ~500 artar (`TELEM_PERIOD_MS` 2; F3'te 100 ms ile ~10) |
| `g_net_tx.ayna` | saniyede ~160 artar (16 robot × 10 Hz heartbeat) |
| `g_net_tx.gonderme_hatasi`, `tur_siniri`, `gelen_atilan` | 0 |
| `g_bus.alinan`, `g_bus.heartbeat` | saniyede ~160 artar |
| `g_bus.inbox_dolu`, `g_bus.ayna_dusen` | 0 |
| `g_robot_sayac[k].adim` | saniyede 20 artar |
| `g_robot_sayac[k].gecikme`, `hb_dusen` | 0 |
| `...en_az_yigin` (üçünde de) | 0'a yaklaşmamalı; değerleri not edin (F6 zamanlama raporu) |

### Kartta alınan sonuçlar (F3, 11.12.2026)

GUI v1 açıkken üç Wireshark yakalaması (dosyalar PC'nin MAC adresini ve adını içerdiği için repoda yok):

| | Deney 1 | Deney 2 | Deney 3 |
|---|---|---|---|
| Süre, paket | 62 s, 15.707 | 82 s, 19.075 | 83 s, 17.206 |
| Robot (tohuma göre) | 16 | 15 | 13 |
| Telemetri | 627 çerçeve, 100 ms, SEQ kaybı 0 | 300 çerçeve, 100 → 500 ms, kayıp 0 | 369 çerçeve, 100 → 250 ms, kayıp 0; aralık 100,000 / 250,002 ms |
| Heartbeat | 16 × 10 Hz, kayıp 0 | 15 × 10 Hz, kayıp 0 | 13 × 10 Hz, kayıp 0 |
| CRC / LEN hatası | 0 | 0 | 0 |
| Modbus | 1.554 istek, 0 exception, cevap medyan 0,39 ms | 1.957 istek, 0 exception | 1.816 istek, 0 exception, medyan 0,33 / en çok 0,85 ms |
| E-STOP (coil 0) | — | 5002'de 8,4 ms sonra; 15 robot STOPPED | 5002'de 3,2 ms sonra; 13 robot STOPPED, konumlar donuk |
| Kart saati | **+%0,87** (ST-LINK MCO 8 MHz, RC) | +%0,22 (HSI yedeği) | **−%0,001** (ST-LINK HSE/5 = 5 MHz) |
| ARP duyurusu (nominal 30 s) | 29,74 s | 29,93 s | 30,000 s |

- Deney 1'de robot robot denetlendi: bütün konumlar sınırlar içinde, hızlar tip sınırlarında, sıçrama
  yok; YÜKLEYİCİ'ler yalnızca z'de hareket eder, KONTROL durur. Üç yakalamada da TCP yeniden gönderimi,
  RST ve ICMP yok.
- E-STOP'un 5002 aynası 3–8 ms gecikir: NetTx aynayı 10 ms'lik turlarla boşaltır (`NET_TX_TUR_MS`).
  Robotlar E-STOP'u iç otobüsten alır; yazmadan sonraki ilk heartbeat'lerinin hepsi STOPPED.
- Tablodaki saat sapması yakalamadaki ilk ve son SEQ'ten, PC'nin saatine göre hesaplandı.
  `tools/saat_olcumu.py` ile ayrı zamanlarda NTP'ye karşı canlı da ölçüldü: +%0,843 → +%0,226 →
  +%0,006 ± %0,054 (bkz. "ST-LINK saat çıkışı"). İlk aşamadaki %0,03'lük fark büyük olasılıkla
  ST-LINK'in RC osilatörünün sıcaklıkla oynamasından.

## F4: Sipariş ve paylaşılan kaynaklar

Kabul ölçütü (yol haritası): **50 sipariş sonuçlanıyor, Envanter tutarlı.** Siparişler Modbus'tan
(GUI ya da test betiği) verilir; kartta `Dispatcher` her siparişi karar ağacından geçirip işlere
böler ve robotlara atar; robotlar işleri yürütürken paylaşılan tablolara yalnızca sıra denetimli
kilitlerle dokunur. Register'lar ve otobüs yükleri: [docs/icd.md](docs/icd.md#dispatcher-özeti-600647-f4).

```
GUI / siparis_test.py ── FC16 HR 10-12 ──► ModbusSrv (8) ── CmdQueue (16 × 64 B) ──► Dispatcher (5, 50 ms)
         ▲                                     │ kopya (kilitli, sırayla)              │ karar ağacı, robot seçimi
         └─ FC04 600–1584 ◄────────────────────┘                                       │ TASK_ASSIGN (bloklamadan)
                                                                                       ▼
JobTable (1) ─► Reservation (2) ─► Inventory (3)        BusQueue ──► BusRouter (7) ──► robot inbox'ı
     ▲               ▲                  ▲                                                │
     └───────────────┴──────────────────┴──── Robot10 .. Robot1F (4): iş yürütme, epoch denetimli yazma
ChargeSem[A, B, C] (2'şer), DockSem (2): robotlar bloklamadan dener   ACK / PROGRESS / MOVE_PKG / DONE ─► 5002
```

### F4: dünya modeli

Dokümandaki 6 × 6 hücrelik (4 m) ayrı depolar ve y = −4000'deki transfer koridoru, siparişlerin
depolar arasında taşınabilmesi için **üç bitişik depolu tek bir haritayla** değiştirildi
(`firmware/App/fleet/harita.c`; GUI'de `Hangar.Core/Harita.cs`, eşitliğini `IcdUyumTestleri` denetler):

- A, B, C yan yana, her biri 25 m × 25 m, **hücre 2500 mm** (depo başına 10 × 10). Depolar arasında
  duvar; A|B'de 3, B|C'de 2 geçit. Depoların içi raflardan bir labirent; dış halkada üç GİRİŞ kapısı
  (A'nın solunda satır 2, 5 ve 8; ürünler buradan gelir, kapı başına en fazla 30 ürün) ve iki yuvalı
  TESLİM yeri (C'nin altı, iki YÜKLEYİCİ burada).
- Kontrol istasyonu K (B'nin ortası, KONTROL robotu), iade rafı, C'de iki rampa, her depoda 2 şarj
  istasyonu ve park yerleri. Park ve şarj yerleri cep hücrelerdir: bekleyen robot yol kesmez.
- Raf seviyeleri 0 / 1500 / 3000 / 4500 mm; ağır (> 25 kg) ve tehlikeli ürün en fazla 3000 mm'ye konur.
- Yer robotları koridorlardan, drone raf üstünden (z 6000 mm, ayrı rezervasyon katmanı) geçer.
- Filo kuralları F4'e göre: 3 TAŞIYICI, 2 YÜKLEYİCİ (TESLİM'de), 1 KONTROL (K'da), GEZGİN / AĞIR /
  HAZMAT / SAYIM'dan birer tane, kalanlar rastgele; hareketliler rastgele koridor hücrelerinde.

### F4: siparişler

**Karar ağacı** (`dispatch/siparis_agaci.c`, saf fonksiyon; dokümandaki ağaç):

1. Stokta uygun ürün var mı? Yoksa: `AUTO_RESTOCK` açıksa sipariş stok bekler (en çok 5 dk, bu sırada
   kapıya o çeşitten 2 ürün gelir), kapalıysa hemen **STOK_YOK** ile biter.
2. Ürün paketli değilse **PICK** (raf → K) ve **INSPECT** (KONTROL robotu, 2 s). Bozuk çıkarsa ürün
   **IADE** rafına gider, başka ürün aranır (sipariş yeniden kuyrukta).
3. **TRANSFER** (K ya da raf → C'deki rampa; rampa yuvası DockSem ile, son 3 hücrede ayrılır).
4. **LOAD**: YÜKLEYİCİ ürünü rampadan alır; **≤ 50 km ArdaKargo**, uzağı diğer kargo. Ürün envanterden silinir.

Her sipariş sonlu sürede biter (HNG-F-03): bir adımın işi 5 kez başarısız olursa **DENEME**, stok
5 dakikada gelmezse yine **STOK_YOK** nedeniyle başarısız sayılır.

**Robot seçimi** (`dispatch/dispatcher.c`, dokümandaki kural): `(eff_caps & req_caps) == req_caps`,
robot boşta, batarya ≥ tahmini enerji + %20; puan = mesafe (m) + (100 − batarya) / 2 + (başka depo
ise 50), en düşük kazanır. Ağır ürün HEAVY, tehlikeli ürün HAZMAT ister. Uygun robot yoksa iş
PENDING bekler (bekledikçe önceliği yükselir, gerekirse daha düşük öncelikli bir işin robotu alınır;
bkz. "F4: öncelik, yaşlanma ve askıya alma"); 30 s'den uzun bekleyen iş **alarm** sayılır. TASK_ASSIGN'a 500 ms'de ACK gelmezse
yeniden gönderilir (en çok 4 kez), sonra iş beklemeye döner ve başka robota verilebilir.

**İş tablosu ve fencing** (`dispatch/is_tablosu.c`, `g_jobs[64]`): durumlar PENDING → ASSIGNED →
IN_PROGRESS → DONE / FAILED; askıya alınan iş IN_PROGRESS → SUSPENDED → ASSIGNED. Robot yalnızca kendi işinin durumunu, TASK_ASSIGN'daki **epoch**'la
yazar; iş başka robota devredilince epoch artar ve eski sahibin geç kalan yazması reddedilir.

**Envanter** (`dispatch/envanter.c`): 100 ürün yuvası (15.12.2026'ya kadar 32), 6 çeşit (Elektronik, Gıda, Kimyasal-tehlikeli,
Makine parçası-ağır, Tekstil, Yedek parça); açılışta 16 ürün (2'si bozuk), her rafta en fazla bir
ürün, K tablasında en fazla 4, her giriş kapısında en fazla 30 (eskiden tek kapı, 4). Ürünün gerçek bozukluğu arayüze gitmez; bozukluk ya
gezen robotun taraması (DETECT / COUNT yetenekli robot geçtiği hücrenin yanındaki rafları tarar, bozuk
görürse INVENTORY bildirir) ya da kontrol istasyonu ile öğrenilir. Bilinen bozuk ürün için Dispatcher
IADE işi açar. **Tutarlılık:** gelen = aktif + sevk (ArdaKargo + diğer) + iade; raf / K / rampa /
giriş tabloları ürünlerle bire bir (`env_tutarli`, Modbus 630).

Boştaki işler: kapıya gelen ürünü rafa **YERLEŞTİR**, bilinen bozuk ürünü **İADE**, boşta kalan
tarayıcılara **devriye** (COUNT, aynı anda en çok 2). Bataryası %30'un altındaki boş robot şarja gider.

### F4: öncelik, yaşlanma ve askıya alma

Dokümandaki öncelikler TAHLIYE 0, HAZMAT 1, NORMAL 2, SAYIM 3 (küçük olan önce). Önceki sürümde
öncelik yalnızca sıralamaydı: düşük öncelikli iş robot bulamazsa süresiz bekleyebiliyor, robotlar uzun
işlerle doluyken HAZMAT siparişinin işi de sırasını bekliyordu ve `IS_SUSPENDED` kodda tanımlı olduğu
halde hiç kullanılmıyordu. Şimdi (`dispatch/dispatcher.c`, `fleet/davranis.c`, `fleet/robot_gorevi.c`):

- **Yaşlanma:** PENDING / SUSPENDED iş oluşturulduğundan beri her **30 s**'de bir öncelik kademesi
  kazanır: `etkin = temel − min(bekleme / 30 s, temel − HAZMAT)`. En çok HAZMAT (1) kademesine
  çıkar; TAHLIYE (0) güvenliğe ayrıldığı için yaşlanmayla ulaşılmaz, HAZMAT ve TAHLIYE yaşlanmaz.
  Böylece SAYIM işi en geç 60 s, NORMAL iş 30 s sonra HAZMAT kademesinde sıraya girer.
- **Atama sırası:** etkin öncelik → eşitse **temel öncelik** (yaşlanıp HAZMAT kademesine çıkan normal
  iş, gerçek HAZMAT işinin önüne geçmez) → nadir yetenek isteyen iş → siparişe bağlı iş (yaşlı işlerde
  atlanır; bekleyen yerleştirme işi sipariş işlerinin arkasında kalmasın) → en eski.
- **Preemption** (dokümanın 3. kuralı): bekleyen iş için uygun robot yoksa ve işin temel önceliği
  süren bir işinkinden yüksekse, Dispatcher en düşük öncelikli kurbanı seçer ve robotuna FreeRTOS
  **task notification** ile "işini bırak" der (bildirim JobTable kilidi bırakıldıktan sonra gider).
  Kurban şartları: IN_PROGRESS, bekleyen iş sırada ondan önce, robotu bekleyen işe uygun, daha önce en
  fazla 1 kez askıya alınmış, sabit istasyon işi değil (INSPECT, LOAD) ve ürünü henüz robotta değil.
- **Robot tarafı (checkpoint):** robot isteği bir sonraki **güvenli noktada** uygular: hücre
  merkezinde, hareket parçası bitmiş, çatal aşağıda (drone için uçarken de olur) ve bir işlemin
  ortasında değil. Hücre rezervasyonlarını bırakır, TASK_DONE'u **ASKIYA (7)** sonucuyla gönderir;
  iş SUSPENDED olur, robotun kaldığı işlem (checkpoint) iş kaydında saklanır, epoch artar (eski
  sahibin geç kalan mesajı fencing ile reddedilir) ve iş yeni robota atanır; ürün henüz alınmadığı
  için yeni robot işe baştan başlar. Ürün robottaysa ya da rampa yuvası (DockSem) alınmışsa robot
  isteği **reddeder** ve işine devam eder.
- **Geri alma:** robot 15 s içinde bırakmazsa, kurban IN_PROGRESS değilse ya da bekleyen iş bu arada
  başka robot bulduysa istek geri alınır. Robotun işi bırakması isteğin durduğunu aynı JobTable
  kilidi içinde denetler: istek geri alındıysa robot bırakmaz, işine devam eder.
- **Kayıt:** SUSPENDED iş her yerde bekleyen sayılır (30 s alarmı, en uzun bekleme, kapı / iade
  denetimleri). Modbus: 639 askıya alınan, 646 yaşlanma kademesi, 647 en uzun HAZMAT bekleme; iş
  tablosunda öncelik baytı `temel << 4 | etkin`. GUI'de iş satırı "NORMAL → HAZMAT (yaşlandı)" gösterir.

**HAZMAT bekleme sorunu ve sonucu.** 12 robotluk filolarda tek HAZMAT robotu vardır; kapıdan gelen
kimyasal ürünü rafa koyan YERLEŞTİR işi de HAZMAT ister ve önceden siparişin işiyle aynı sıradaydı.
Önce / sonra (`test_senaryo`, 50 sipariş, simülasyon zamanı; "HAZMAT işi" = HAZMAT siparişinin işleri):

| Tohum | HAZMAT işi bekleme ort / en uzun | Bütün işler ort / en uzun | > 300 s bekleyen iş | Alarm | Toplam süre |
|---|---|---|---|---|---|
| 12345 | 32,6 / 112 s → **4,3 / 55 s** | 17,0 / 1037 s → 15,4 / 408 s | 2 → 2 | 73 → 53 | 3486 → 2928 s |
| 73 | 30,1 / 152 s → **1,7 / 7 s** | 7,0 / 213 s → 6,9 / 310 s | 0 → 1 | 38 → 29 | 2532 → 2252 s |
| 1 | 24,7 / 131 s → **10,1 / 45 s** | 9,1 / 293 s → 10,0 / 438 s | 0 → 4 | 49 → 54 | 2691 → 2876 s |
| 999 | 72,6 / 204 s → **41,7 / 147 s** | 16,7 / 346 s → 17,2 / 700 s | 3 → 5 | 66 → 56 | 2910 → 2922 s |

HAZMAT siparişlerinin ortalama süresi 753 / 525 / 559 / 756 s'den 596 / 443 / 567 / 671 s'ye indi;
4 tohumun 3'ünde 30 s alarmı azaldı. 50 koşuda askıya alma isteği 34, hepsi kabul edildi.

**Bilinçli ödünler:**

- Kapıdan gelen kimyasalın YERLEŞTİR işi temel öncelik olarak **NORMAL** alır (ürün kapıda güvende
  bekler; siparişe HAZMAT önceliği yeter). Denendi: YERLEŞTİR'e HAZMAT önceliği verince bekleme kuyruğu
  kısaldı ama tohum 1 ve 999'da HAZMAT siparişleri yeniden uzadı.
- Tek HAZMAT robotlu filolarda bu YERLEŞTİR işleri HAZMAT siparişlerinin arkasında kalır; "en uzun
  bekleme" kuyruğu tohum 1 ve 999'da uzadı (438 / 700 s). Bu bir kapasite sınırı: robot sayısı
  artmadan biri bekler, öncelik HAZMAT siparişinden yana seçildi. Açlık eşiği (120 s'yi geçen işe
  öncelik) de denendi; HAZMAT siparişlerini kötüleştirdiği için alınmadı.

### F4: paylaşılan kaynaklar

Dokümandaki "Kilitlenme türleri ve önlemler" ve "Çalışma zamanı kilit sırası kontrolü"
(`firmware/App/diag/kilit.c/.h`):

| Kaynak | Tür | Koruduğu | Kural |
|---|---|---|---|
| `JobTableMutex` | mutex, sıra 1 | iş ve sipariş tablosu | Dispatcher tablonun tamamına; robot yalnızca kendi işine |
| `ReservationMutex` | mutex, sıra 2 | hücre rezervasyon tablosu (yer + hava katmanı) | F8'den beri yalnızca durulan yerler: robotun gidip duracağı park / şarj hücresi, drone'un katman değişimi |
| `InventoryMutex` | mutex, sıra 3 | ürünler, raf / K / rampa / kapı tabloları | bu tutulurken başka kilit alınmaz |
| `ChargeSem[3]` | sayan semafor, başlangıç 2 | her depoda 2 şarj istasyonu | alma bloklamaz; robot sonraki adımda yeniden dener |
| `DockSem` | sayan semafor, başlangıç 2 | iki rampa yuvası | TRANSFER rampaya 3 hücre kala ayırır |

- **Global sıra** JobTable (1) → Reservation (2) → Inventory (3): büyük numaralı kilit tutulurken
  küçük ya da eşit numaralı alınamaz. Her görevin tuttuğu kilitlerin maskesi FreeRTOS thread-local
  storage'ındadır (`configNUM_THREAD_LOCAL_STORAGE_POINTERS = 1`); ihlal sayılır (`g_kilit.sira_ihlali`,
  Modbus 635) ve Debug'da `configASSERT` ile durur. Testlerde ve simülatörde hep 0.
- Mutex'ler **priority inheritance**'lı FreeRTOS mutex'leri (binary semafor değil). Bekleme en çok
  **10 ms**; zaman aşımı sayılır ve işlem başarısız olur (HNG-R-01, sonsuz bekleme yok).
- **Mutex tutarken bloklama yok:** bloklayan her kuyruk / semafor beklemesinden önce
  `kilit_bekleme_denetimi()`; TASK_ASSIGN'lar kilit içinde hazırlanır, kilit bırakıldıktan sonra
  beklemeden gönderilir. ModbusSrv tabloları tek tek, kendi kilitleriyle kopyalar.
- **Çarpışma ve kilitlenme (F4–F7):** robot girmeden önce hücreyi rezerve eder; 2 s alamazsa başkalarının
  hücrelerini engel sayıp yeniden planlar. Karşılıklı bekleme döngüsünde sıra kimliğe göredir: en büyük
  kimlik çevre yol arar, yoksa diğerinin yolu dışındaki en yakın boş hücreye çekilip 1–3 s bekler.
  **F8'de kaldırıldı:** robotlar birbirinin üzerinden geçer (bkz. "F8: Hareket modeli").

### Firmware (F4)

| Dosya | İçerik |
|---|---|
| `App/fleet/harita.c/.h` | F4 haritası: 384 düğüm, hücre türleri, geçitler, raflar, cep hücreleri |
| `App/fleet/yol.c/.h` | BFS en kısa yol yer ve hava için; engel listesi, en yakın serbest hücre |
| `App/fleet/rezervasyon.c/.h` | hücre rezervasyonu (iki katman); F8'den beri yalnızca park / şarj yeri ve drone katmanı |
| `App/fleet/davranis.c/.h` | iş yürütme (işlem programı: git, z, al, bırak, kontrol, sevk, şarj), şarj ve park, tarama (F8 öncesi: geri çekilme) |
| `App/dispatch/siparis_agaci.c/.h` | sipariş karar ağacı (saf fonksiyon) |
| `App/dispatch/is_tablosu.c/.h` | iş ve sipariş tabloları, fencing (epoch) |
| `App/dispatch/envanter.c/.h` | ürünler, raf doluluğu, sayaçlar, tutarlılık |
| `App/dispatch/dispatcher.c/.h` | Dispatcher çekirdeği: 50 ms tur, atama, yaşlanma, preemption, ACK takibi, otomatik giriş, devriye |
| `App/dispatch/dispatcher_gorevi.c/.h` | `Dispatcher` görevi (öncelik 5, 768 kelime), CmdQueue |
| `App/diag/kilit.c/.h` | sıra denetimli mutex'ler, sayan semaforlar |
| `App/net/bus.c/.h` | F4 iş mesajlarının kodlanması (TASK_ASSIGN / ACK / DONE / PROGRESS / MOVE_PKG / INVENTORY / ORDER_STATUS) |
| `App/net/regmap.c/.h`, `modbus_srv.c` | sipariş komutu (HR 10–12), `AUTO_RESTOCK` (coil 3), 600–1584 blokları |

- **Robot kaydında ürün ve hedef** (Modbus robot bloğu +14 / +15) artık dolu; telemetri kaydı
  26 baytta kaldı.
- IAR: Debug ve Release **0 hata / 0 uyarı**. Kod 97.073 / 82.706 bayt (F3'te 72.182 / 60.200).

**Testlerde bulunup düzeltilen hatalar (F4):**

- **Varış hatası** (`davranis.c`): robot hücre sınırına girer girmez "vardı" sayılıyordu; hareket
  parçası bitmeden tam hızdan tek adımda duruyor, sonraki hareket hücre merkezinin dışından (çapraz)
  başlıyordu. Yeni `test_davranis` her adımda ivme sınırını denetleyince yakalandı. Artık varış için
  hareket parçasının bitmesi gerekiyor: robotlar hücre merkezine kadar gidiyor (50 sipariş %3–8 uzadı,
  en uzun iş beklemeleri çoğunlukla kısaldı).
- **Drone şarj boşluğu:** devriye eşiği (%40) şarj eşiğinden (%30) büyüktü; bataryası %30–39 olan boş
  drone ne devriyeye ne şarja gidiyordu (kartta, haritada "sadece duran" robotlar). Eşik %30'a indi;
  `_Static_assert(DSP_DEVRIYE_BATARYA <= DV_SARJ_ESIGI)` ile bir daha açılamaz; `test_senaryo`'da test var.
- **Rampa kavşağında kilitlenme** (`davranis.c`): DockSem bekleyen robot rampa girişindeki kavşak
  hücresinde duruyor, rampadan çıkmak isteyen robot da o hücreyi bekliyordu; karşılıklı bekleme
  "kimi bekliyorum" kayıtlarına girmediği için çözülmüyordu (tohum 73, preemption denemesinde 7200 s'de
  27 teslimle kaldı; eski kodda da gizli duran hata). Artık rampa yuvası bekleyen robot bekleme kaydını
  siler ve kendi hücresini bekleyen biri 2 s geçerse geri çekilip yolu açar.

### PC simülatörü (F4)

`modbus_sim` aynı Dispatcher, envanter ve robot kodunu çalıştırır; otobüs mesajları 5002'ye aynalanır.
Yeni argüman **`--hiz N`** (1–100): her robot adımında (2 ms) N adım. Robotlar, Dispatcher ve sipariş
süreleri N kat hızlanır; uptime, telemetri periyodu ve Modbus hız sınırı gerçek zamanda kalır.
Kartta ~1 saat süren 50 sipariş böylece birkaç dakikada denenir (CI'da da).

```powershell
build\host\modbus_sim.exe 1502 12345 --hiz 20 --tlm 0 --bus 0
```

Başka bir pencerede:

```powershell
python tools/siparis_test.py --ip 127.0.0.1 --port 1502 --hiz 20
```

`tools/siparis_test.py` siparişleri `test_senaryo.c` ile aynı kuralla verir (en az 2 s arayla,
aynı anda en çok 12 aktif sipariş; sku ve km aynı xorshift dizisinden, `--tohum`), Dispatcher
özetini ve sipariş tablosunu izler. 11 denetim: hepsi kabul edildi, hepsi sonuçlandı, otomatik giriş
açıkken hepsi teslim, teslim = ArdaKargo + diğer, kargo seçimi km'ye göre doğru, envanter her
örnekte tutarlı, gelen = aktif + teslim + iade, kilit sırası ihlali 0, CmdQueue kaybı 0, semaforlar
başlangıç değerini aşmadı, K tablasında en çok 4 ürün. `--oto-stok kapali` ile stoksuz siparişlerin
STOK_YOK ile bittiği de denenir. Sayaçlar farkla ölçülür; test sırasında arayüzden sipariş vermeyin.

Bu bilgisayarda simülatöre karşı (20×, tohum 12345, 12 robot): **11 denetimin 11'i geçti**,
50 siparişin 50'si teslim edildi (21 ArdaKargo, 29 diğer) — 147 s gerçek, ~2950 s robot zamanı;
sipariş süresi en az 76 / medyan 601 / en çok 1206 s; 45 ürün otomatik geldi, 4 bozuk ürün iade
edildi, 2 bozukluğu robotlar taradı; 764 örneğin hepsinde envanter tutarlı. 11 iş askıya alındı,
yaşlanma 56 kademe, en uzun HAZMAT beklemesi 46 s. `--oto-stok kapali`: 14 teslim + 36 STOK_YOK,
10/10 denetim.

### Wireshark (F4 eklemeleri)

`wireshark/hangar.lua` F4 iş ve sipariş mesajlarını alanlarına ayırır: TASK_ASSIGN (iş, epoch, tür,
öncelik, ürün, kaynak / hedef düğüm — (sütun, satır) olarak da —, z'ler, sipariş, req_caps, km),
TASK_ACK, TASK_DONE, PROGRESS, MOVE_PKG, INVENTORY, ORDER_STATUS. Bilgi sütununda örneğin
`is 233 TRANSFER (15, 5) -> (24, 0)` ya da `siparis 4 TESLIM_EDILDI BITTI`. Kısa yük uzman uyarısı
olur (`hangar.payload.short`).

Örnek filtreler: `hangar.is.id == 233` (bir işin atama, ACK, ilerleme ve bitişi), `hangar.is.tur == 3`
(TRANSFER atamaları), `hangar.is.sonuc != 0` (reddedilen / başarısız işler), `hangar.is.sonuc == 7`
(askıya alınan işler, preemption), `hangar.env.olay == 1`
(robotların bozuk ürün bildirimleri), `hangar.sip.durum == 4` (teslim edilen siparişler).

`test_dissector.py` 9 F4 çerçevesi ekledi (sonuncusu TASK_DONE ASKIYA): **38 denetimin 38'i geçti**
(tshark 5.0.0). Kartın
F4 deneme yakalamasındaki 31.058 HANGAR çerçevesinde (35 TASK_ASSIGN, 47 ORDER_STATUS, 129 PROGRESS,
29 MOVE_PKG, 5 INVENTORY…) kısa yük, CRC ya da LEN hatası yok. Test, Wireshark'ın eklenti klasöründe
eski bir `hangar.lua` kopyası olsa da depodakini yükler (`WIRESHARK_PLUGIN_DIR` boş bir klasöre
yönlendirilir); kurulu kopyayı güncellemeyi unutmayın.

### GUI (F4 eklemeleri)

- **Harita** F4 haritasını çizer: duvarlar ve geçitler, raflar, şarj / park yerleri, K, iade rafı,
  rampalar, GİRİŞ ve TESLİM. Ürünler hücrelerinde çeşidine göre renkli kare; taşınan ürün robotun
  üstünde; robotun gittiği hücre kesikli çizgiyle. Fare bir hücrenin üstündeyken bilgisi alt satırda.
- **Siparişler** sekmesi: çeşit ve km seçip **Sipariş ver** / **Girişe ürün getir** (HR 10–12, tek
  FC16), `AUTO_RESTOCK` kutusu, son komutun sonucu; sipariş, iş ve ürün tabloları ile Dispatcher
  özeti (2 Hz). Tablolar sanal modda, çift tamponlu (`KayitTablosu`). İş tablosunda yaşlanan iş
  "NORMAL → HAZMAT (yaşlandı)" diye görünür; özette askıya alınan iş / yaşlanma / en uzun HAZMAT
  beklemesi satırı (30 s'yi geçince turuncu).
- **Telemetri kaynak filtresi:** UDP yalnızca IP kutusundaki adresten kabul edilir (bağlanınca da
  o adres seçilir); başka adresten gelen paketler sayılıp durum satırında yazılır. Kart ve
  `modbus_sim` aynı anda yayın yaptığında GUI'deki robotlar artık karışmaz (bkz. "Notlar").
- Okuma planı: hızlı / yavaş okumalara 2 Hz F4 okumaları eklendi, toplam ~35–40 istek/s (sınır 100).

NUnit: HIL dışındaki **61 testin 61'i geçti** (6 HIL testi kart ister, atlanır). F4 eklemeleri:
harita testleri (`HaritaTestleri`), sipariş / ürün / iş çözücüleri, worker'ın F4 okumaları ve komutu,
simülatörde sipariş verme, kaynak filtresi; `IcdUyumTestleri` F4 adreslerini, kodlarını ve haritayı
C başlıklarıyla karşılaştırır.

### Host testleri (F4 eklemeleri)

| Dosya | Test | Ne denetler |
|---|---|---|
| `test_harita.c` | 9 | düğüm hesabı, özel hücreler, depo / mesafe, dış duvar ve kapılar, cep hücreleri, yer grafiği bağlı, her iş hücresine ulaşılır, raf seviyeleri |
| `test_yol.c` (yeniden) | 7 | geçitler dışında depo değişmez, bütün çiftler (yer ve hava) ulaşılır ve sınıra sığar, drone dışarı çıkmaz, engeller |
| `test_davranis.c` (yeniden) | 11 | siparişli dünyada her robot, her adımda: geçilebilir hücre, z ve hız sınırı, ivme, adım boyu (2 tohum, 600 s); E-STOP, arıza, MOVE'suz robot, batarya, şarj, belirlenimcilik; askıya alma: güvenli noktada bırakır, ürün robottayken reddeder, geri alınan istekte devam eder |
| `test_dispatcher.c` | 8 | Dispatcher tek başına, yapay robot ve işlerle: robot seçimi (9 satırlık tablo), yaşlanma kademeleri (11 satır), atama sırası (7 satır), preemption akışı (istek → SUSPENDED → yeni robot, epoch, fencing), kurban şartları (11 satır), isteğin geri alınması (4 durum), HAZMAT bekleme ölçümü |
| `test_fleet_gen.c` (yeniden) | 8 | F4 filo kuralları, hareketliler üç depoya dağılır |
| `test_rezervasyon.c` | 7 | iki katman, parça ayırma, bırakma, engellenen sayacı, kilit sırası |
| `test_envanter.c` | 11 | başlangıç envanteri, SKU tablosu, teslim akışı, 50 km kargo eşiği, taramada bulunan bozuk ürün, bozuk ürün teslim edilemez, K ve rampa kapasitesi, giriş ve yerleştirme, üç kapı × 30 (15.12.2026) |
| `test_siparis_agaci.c` | 7 | karar ağacının bütün dalları |
| `test_kilit.c` | 6 | sıra ihlali, zaman aşımı, semaforlar; 15 dk siparişli dünyada kilit sızıntısı yok |
| `test_senaryo.c` | 3 | **F4 kabulü:** 4 tohumda 50/50 teslim; otomatik giriş kapalıyken STOK_YOK; boş tarayıcı beklemede kalmaz. İş bekleme dağılımını (> 60 / 120 / 300 s), HAZMAT işlerini ve askıya alma sayaçlarını yazar |

`test_modbus.c` coil 3 artık geçerli olduğu için coil 4'ü dener. Toplam **18 dosya, 154 test**, hepsi
geçiyor. `firmware/App` satır kapsaması (gcov) **%95,7**: `harita.c`, `siparis_agaci.c` %100,
`rezervasyon.c` %98,2, `envanter.c` %95,8, `is_tablosu.c` %94,6, `dispatcher.c` %92,7, `davranis.c` %91,8.

`test_senaryo` sonuçları (simülasyon zamanı, otomatik giriş açık):

| Tohum | Robot | Süre | ArdaKargo / diğer | Atama | Alarm (> 30 s bekleyen iş) | En uzun bekleme |
|---|---|---|---|---|---|---|
| 12345 | 12 | 2928 s | 21 / 29 | 417 | 53 | 409 s |
| 73 | 16 | 2252 s | 17 / 33 | 446 | 29 | 310 s |
| 1 | 16 | 2876 s | 20 / 30 | 597 | 54 | 439 s |
| 999 | 12 | 2922 s | 15 / 35 | 421 | 56 | 700 s |

Darboğaz taşıyıcı sayısı: 12 robotluk filolarda işler daha uzun bekliyor (alarm sayısı yüksek); hiçbir
sipariş başarısız olmuyor.

`tools/modbus_test.py` ve `tools/telemetri_test.py` da F4'e uyarlandı: robot konumları F4 haritasının
sınırlarıyla, hızlar F4 tip tablosuyla denetleniyor; `modbus_test.py` F4 bloklarını okuyor, sipariş
komutunun değer denetimlerini (sku 6, km 0 / 2001, COMMAND 3 → exception 03) ve `AUTO_RESTOCK`'u
deniyor (**60/60**). `telemetri_test.py` yalnızca `--ip` adresinden gelen paketleri sayıyor (GUI'deki
filtre gibi; **27/27**).

### Kart testi (F4)

1. Yeni firmware'i yükleyin (Debug). Güvenlik duvarı ayarı yapılmadıysa "Kart testi (F3)" adım 2.
2. Telemetri ve Modbus F4 denetimleri:

   ```powershell
   python tools/telemetri_test.py --tohum 73
   ```

   ```powershell
   python tools/modbus_test.py
   ```

3. **F4 kabulü** (gerçek zamanda ~45–60 dk; GUI açık kalabilir ama arayüzden sipariş vermeyin):

   ```powershell
   python tools/siparis_test.py
   ```

4. Wireshark'ta `hangar.type == 0x11` ile siparişlerin durum değişimleri, `hangar.is.sonuc != 0` ile
   reddedilen / başarısız işler görülür.

Live Watch'a ekleyin:

| Değişken | Beklenen |
|---|---|
| `g_dsp_gorev.tur` | saniyede 20 artar |
| `g_dsp_gorev.gecikme`, `durak` | 0 (durak yalnızca tohum yazılınca artar) |
| `g_dsp_gorev.en_uzun_tur_ms` | birkaç ms; 50'ye yaklaşmamalı |
| `g_dsp_gorev.en_az_yigin` | 0'a yaklaşmamalı (768 kelimeden kalan) |
| `g_kilit.sira_ihlali`, `g_kilit.zaman_asimi` | 0 |
| `g_is.fencing_red` | çoğunlukla 0; iş devredildiğinde artabilir |
| `g_env.gelen` | `aktif + sevk_arda + sevk_baska + iade` ile eşit |

## F5: Arıza yönetimi, log ve güvenlik

Kabul ölçütü (yol haritası): **6 fault tipi doğru tip + dosya:satır ile görünüyor; HANG / döngü /
meşgul / deadlock ≤ 500 ms'de doğru görev adıyla resetliyor; 3 fault → SAFE; buton E-STOP gecikmesi
≤ 5 ms (PE13/PE14); mod matrisi dokümandaki gibi; fault'tan sonra kara kutu kayıtları görünüyor.**
Register'lar, olay kataloğu ve çerçeveler: [docs/icd.md](docs/icd.md#fault-kaydı-400431-f5-fault_record).

```
fault isleyicisi / configASSERT / yigin tasmasi / WdgMgr ──► .noinit_dtcm: fault_record_t (magic + CRC)
                                                                 │ NVIC_SystemReset ya da IWDG
acilis: fault_acilis() ── kayit gecerli ──► Modbus 400-431, LAST_BOOT_WAS_FAULT, BOOT + FAULT_RECORD logu
                          ardisik >= 3 ──► SAFE: robotlar ve Dispatcher baslatilmaz

log_olay() (timeout 0) ─► LogQueue 128 ─► Logger (2, 100 ms) ─► kara kutu halkasi (DTCM, 256) ─► UDP 5003
                              dolu: LOG_DROPS++                    onceki calismanin halkasi KORUNAN
                                                                   └─ BLACKBOX_DUMP ─► REPLAY cerceveleri

PC13 EXTI ─► sem ─┐
SafetyQueue ──────┴► Safety (13, queue set) ─► motion_enable, SysEvents, BusQueue E-STOP / MODE_SET, log
     ▲ ModbusSrv: HR 20-22 (MODE_SET, CAPS_OVERRIDE, ESTOP_RELEASE, BLACKBOX_DUMP, FAULT_INJECT)
```

### F5: fault kaydı

- `SHCSR`'de MemManage, BusFault ve UsageFault ayrı açılır, `CCR.DIV_0_TRP` ile sıfıra bölme
  UsageFault olur (`main.c`, saatten hemen sonra). Dört işleyici (`fault_isleyiciler.s`, IAR
  assembler) EXC_RETURN bit 2'ye bakıp MSP ya da PSP'yi seçer ve `fault_capture(sp, exc_return, tip)`'i
  çağırır. Kayıt: istisna çerçevesi (R0–R3, R12, LR, PC, xPSR), CFSR, HFSR, MMFAR, BFAR, tick, görev
  adı, ardışık sayaç, CRC; ardından `NVIC_SystemReset`.
- `configASSERT(x)` → `fault_assert(__FILE__, __LINE__)` (ASSERT, satır kayıtta);
  `vApplicationStackOverflowHook` → STACK_OVF (`configCHECK_FOR_STACK_OVERFLOW = 2`, görev adı).
  IWDG kaydını WdgMgr ya da açlık denetçisi reset gelmeden **önce** yazar.
- Kayıt DTCM'in son 64 KB'ının sonundaki `.noinit_dtcm` bölümündedir (boot sayacı ve kara kutu ile
  birlikte). Açılışta geçerliyse 400–431'e kopyalanır ve magic silinir; aynı kayıt ikinci kez görünmez.
  `LAST_RESET_CAUSE` bu durumda SW değil **FAULT** olur.
- **Kayıt yalnızca 32 bit yazmalarla:** kayıt önce normal RAM'de hazırlanıp mühürlenir, `.noinit`'e
  kelime kelime kopyalanır ve geri okunur. Kartta (14.12.2026) ilk sürümde kayıt reset sonrası hep
  geçersizdi: ST-LINK ile hot-plug okumada görev adının bayt bayt yazılan iki karakteri (`Dispatcher` →
  `Dispatc\0e\0`) yoktu, 32 bit yazılan alanların hepsi duruyordu ve CRC tutmuyordu. DTCM ECC'lidir;
  tam kelime olmayan yazma oku-değiştir-yaz ile tamponlanır ve `DSB`'ye rağmen resette kaybolabildi.
  Düzeltmeden sonra kartta ASSERT (tip 5, `Dispatcher`, satır 170, reset nedeni FAULT) ve NULL yazma
  (tip 2, CFSR `0x82` DACCVIOL + MMARVALID) doğru geldi.
- **Dosya:satır:** register'larda yalnızca adresler var. GUI, seçilen ELF üzerinde
  `arm-none-eabi-addr2line -e nefes_led.out -f -C <adres>` çalıştırır (STM32CubeCLT'deki araç IAR'ın
  ELF/DWARF çıktısını okuyor; ayrıca araç kurulmadı). ASSERT'te PC dönüş adresidir, bir eksiği sorulur;
  NULL fonksiyon çağrısında PC 0'dır, çağıran satır LR'den bulunur. Yanlış ELF ile yanlış satır
  çıkmasın diye **BUILD_HASH**: IAR'ın derleme öncesi adımı (`firmware/EWARM/build_info.bat`)
  `git rev-parse --short=8 HEAD`'i `firmware/Core/Inc/build_info.h`'ye yazar (repoda yok, `.gitignore`);
  değer input 20–21'de ve flash'taki `hng_build_hash` sembolünde. GUI ikisini karşılaştırır.
  IAR hangi dosyaları derleyeceğine bu adımdan **önce** karar verdiği için, commit'ten sonraki ilk
  derleme bir önceki özeti gömüyordu (kartta 14.12.2026'da görüldü). Bu yüzden özet değişince
  `build_info.bat` derlemeyi "bir kez daha derleyin" mesajıyla **durdurur**; ikinci derleme doğru
  özetle yapılır. Temiz klonda (dosya yokken) durdurmaz.
- **Boot döngüsü:** ardışık fault / IWDG reseti `.noinit`'teki sayacı artırır; 3'te kart **SAFE**
  modda açılır (`SYSTEM_STATE` 3, `SAFE_MODE` logu): robotlar ve Dispatcher başlatılmaz, Modbus,
  telemetri, log ve E-STOP çalışır. 60 s başarılı çalışma (Monitor) ya da POR / RESET düğmesi sayacı
  sıfırlar.

### F5: log ve kara kutu

- `log_rec_t` 32 bayt (dokümandaki yapı; little-endian kablo düzeni). `log_olay()` kaydı doldurur ve
  LogQueue'ya **timeout 0** ile yazar; kuyruk doluysa `LOG_DROPS` artar, çağıran hiç beklemez (görev ve
  kesme bağlamında çağrılabilir). seq her olayda artar: PC'deki boşluk kaybın kendisidir.
- Logger (öncelik 2) 100 ms'de bir en çok 128 kaydı alır, kara kutuya yazar, 40 kayıtta bir (ya da en
  geç 1 s'de) LOG_RECORD (0x90) çerçevesini NetTx ile 5003'e yollar. Çerçeve 1300 bayta kadar olduğu
  için TxQueue'ya (128 B) sığmaz: Logger'ın iki çerçevelik havuzu var, kuyruğa yalnızca indeks gider.
- **Kara kutu** iki halka × 256 kayıt (`.noinit_dtcm`, başlıkta magic + CRC). Açılışta önceki
  çalışmanın halkası geçerliyse KORUNAN olur ve yeni kayıtlar öteki halkaya yazılır; böylece fault'tan
  önceki son saniyeler açılıştan sonraki POS kayıtları arasında kaybolmaz. GUI `BLACKBOX_DUMP` gönderince
  REPLAY bayraklı çerçevelerle gelir, son çerçevede SON; ardından halka bırakılır.
- Kaynaklar: Safety (E-STOP, mod, CAPS), sistem (BOOT, FAULT_RECORD, SAFE_MODE, LINK_UP/DOWN,
  FAULT_INJECT), WDG (WDG_STUCK), Logger (BLACKBOX_DUMP), Dispatcher (ORDER_NEW/DONE, JOB_ASSIGN/
  DONE/FAIL, PREEMPT, STALE_EPOCH) ve robotlar (**POS, robot başına 1 Hz**: kara kutuda fault'tan
  önceki ~15 s'lik konumlar kalır). `LOG_LEVEL` (HR 1) altındakiler hiç kuyruğa girmez.

### F5: watchdog

- 24 check-in slotu: 8 görev (Safety, TmrSvc, ModbusSrv, BusRouter, NetTx, Dispatcher, Logger,
  Monitor) + 16 robot. Her görev döngüsünün her turunda `wdg_checkin()`; olay güdümlü görevler kuyruğu
  sonlu süreyle bekler, böylece "boşta" ile "takıldı" ayrılır. Zaman aşımları periyodun 2–3 katı
  (50 ms'lik görevlerde 150 ms). Slot ilk check-in'den sonra izlenir (SAFE'te başlatılmayan robotlar
  izlenmez).
- **WdgMgr** (öncelik 3) 100 ms'de bir tarar; takılan yoksa IWDG1'i besler. Takılan varsa beslemeyi
  **kalıcı olarak** bırakır (görev kendine gelse de reset gelir), fault kaydına IWDG tipi, maske ve ilk
  takılanın adını yazar, `WDG_STUCK` loglar. IWDG son beslemeden en erken 222 ms sonra resetlediği için
  bir tur daha tarar ve o turda takılan yeni görevleri maskeye ekler: deadlock'ta ikinci taraf bir tur
  geç görülür (kartta ilk denemede maske yalnızca Dispatcher çıkmıştı). Önceliği bilerek düşük: CPU'yu yiyen bir görev WdgMgr'ı
  çalıştırmazsa IWDG de beslenmez.
- **Açlık denetçisi:** meşgul döngüde suçlu WdgMgr değil, o an çalışan görevdir. TIM2 CC1 kesmesi
  (25 ms, NVIC 4: FreeRTOS kritik bölümleri maskelemez, API çağırmaz) WdgMgr 150 ms'dir çalışmadıysa
  kayda o an çalışan görevin adını (`xTaskGetCurrentTaskHandle`) yazar. WdgMgr sonra yine çalışırsa kayıt iptal edilir.
- **IWDG1: LSI / 32, reload 249 → nominal 250 ms.** En kötü durum: 50 ms'lik görev son check-in'inden
  sonra takılır; tarama değişimi en geç 100 ms'de görür, takılma 200 ms'de tespit edilir, IWDG son kez
  ≤ 200 ms'de beslenmiştir; LSI 28 kHz'de 286 ms sonra reset: **≤ 486 ms** (kabul ≤ 500 ms). Dokümandaki
  IWDG süresi bu hesapta 500 ms'yi aşırdığı için 250 ms seçildi. Reset nedeni RCC_RSR'den okunur ve
  bayraklar RMVF ile temizlenir. Debugger çekirdeği durdurunca IWDG de durur (`DBGMCU APB4FZ1`).
- **`HNG_IWDG_ENABLE`** (IAR proje tanımı): 0 iken IWDG hiç başlatılmaz (adım adım hata ayıklama);
  takılma yine tespit edilir, loglanır ve kayda yazılır ama reset olmaz. F5 sonunda Debug ve Release'te
  **1** yapıldı.

### F5: Safety, E-STOP butonu ve modlar

- **Safety** (öncelik 13, 256 kelime) `configUSE_QUEUE_SETS = 1` ile buton semaforunu ve SafetyQueue'yu
  (8 öğe) birlikte, en çok 50 ms bekler. PC13 (mavi B1) EXTI kesmesi semaforu verir ve kendini kapatır;
  50 ms'lik tek atımlık zamanlayıcı geri açar (sekme bastırma).
- `estop_engage` sırası: `g_motion_enable = 0` (tek bayt) → SysEvents ESTOP biti → otobüse FF hedefli
  E-STOP (timeout 0) → `ESTOP` logu (kaynak: buton / Modbus). **Gecikme ölçümü:** PE13 (D3) EXTI
  kesmesinin başında, PE14 (D4) `motion_enable = 0` yazılınca tersine döner.
- **E-STOP kaldırma** F5'te düz bir sistem komutuydu (`ESTOP_RELEASE`, HR 20 = 2). **F7'den beri**
  yalnızca güvenli posta kutusundan, kimliği doğrulanmış `ESTOP` (7F) işlem 0 olarak gelir; HR 20–22
  düz yoldan yazılamaz. Coil 0'a 0 yazmak hâlâ exception 03.
- **Modlar:** `MODE_SET` Modbus → ModbusSrv → SafetyQueue → Safety → SysEvents (9 mod biti) + otobüste
  MODE_SET. Robotlar her adımda `eff_caps = caps & caps_override & mode_mask[depo modu]` hesaplar;
  Dispatcher atamada aynı maskeyi kullanır. Mod matrisi ICD'de; `test_modlar.c` dokümandaki tabloyu
  satır satır, `test_davranis.c` ve `test_dispatcher.c` davranışı denetler:
  - **YANGIN:** taşıyıcı ürünü bulunduğu hücreye bırakır (ürün durumu YERDE), işi MOD sonucuyla keser ve
    çıkışa gider. Çıkış olarak robota en yakın GİRİŞ kapısı kullanılır (haritada ayrı çıkış yok). Her
    kapı tek hücre olduğu için **sadeleştirme:** 10 s tıkalı kalan robot olduğu yerde bekler. YANGIN kalkınca yerdeki ürün
    YERLEŞTİR işiyle rafa döner.
  - **SIZINTI:** HAZMAT olmayanlar MOVE'u kaybeder. Parça ortasındaki robot a_max ile yavaşlayıp durur
    (anlık durma yok), işini güvenli noktada bırakır; Dispatcher işi uygun robota yeniden atar.
  - **BAKIM:** depoya iş atanmaz, depodaki robotlar durur ve başka depoya geçemez.
- **CAPS_OVERRIDE** (HR 20 = 4): `caps_valid(uint16_t)` (CARRY → MOVE, HEAVY → CARRY, HAZMAT → CARRY,
  PC'de test edilir) **maskeye** uygulanır. Bozuksa RED (NACK), `CAPS_RED` artar, `CAPS_NACK` loglanır,
  otobüse ACK(NACK) çıkar. Fabrika yetenekleri tablodaki gibi kalır: YÜKLEYİCİ (CARRY | LOAD, MOVE'suz)
  rampadaki sabit istasyondur; F2'den beri açık olan doküman tutarsızlığı böyle kapandı.

### F5: FAULT_INJECT (yalnızca Debug)

`HNG_FAULT_INJECT=1` yalnızca IAR Debug yapılandırmasında tanımlı; Release'te ve simülatörde komut
exception 03 ile reddedilir (`ENJEKSIYON`, 455 = 0). Türler ve beklenen sonuçlar ICD'de; hata hedef
görevin kendi bağlamında üretilir (fault'lar ve sonsuz döngü Dispatcher'da, HANG Robot10'da, meşgul döngü
öncelik 10'daki ayrı `Mesgul10` görevinde, deadlock Dispatcher ile Robot10 arasında sıra denetimi
atlanarak). Takılma türlerinde (6, 7, 8, 10) enjeksiyon anında PE13 (D3) 1 olur: PE13'ün yükselen
kenarı ile NRST'nin düşen kenarı arası takılmadan resete geçen süredir.

### Firmware (F5)

- Yeni modüller: `App/diag/` fault, fault_kayit, log_kayit, logger, wdg, wdg_mgr, monitor, zaman (TIM2
  1 MHz serbest sayaç: log zaman damgası ve FreeRTOS çalışma süresi istatistiği), enjeksiyon, surum;
  `App/safety/` modlar, safety. Saf C olanlar (fault_kayit, log_kayit, wdg, modlar, reset_nedeni)
  PC'de test edilir; donanıma dokunanlar (fault, logger, wdg_mgr, safety) ince sarmalayıcıdır.
- **IAR uyarlamaları:** dokümandaki `__attribute__((section(".noinit_dtcm")))` + GNU ld `NOLOAD` yerine
  `__no_init ... @ ".noinit_dtcm"` ve ICF'de `do not initialize { section .noinit_dtcm }`. DTCM ICF'de
  iki aralıklı bir bölge (`DTCMR1 | DTCMR2`); `place at end of` tek aralık istediği için kayıt bloğu
  `DTCMR2_region`'ın (DTCM'in ikinci 64 KB'ı) sonuna konur. Fault işleyicileri GCC'nin `naked`
  fonksiyonu yerine IAR assembler dosyasıdır (`fault_isleyiciler.s`). Derleme öncesi adım `.ewp`'de
  (Build Actions, pre-build) iki yapılandırmada da `build_info.bat`'ı çağırır.
- `FreeRTOSConfig.h`: `configUSE_QUEUE_SETS 1`, `configCHECK_FOR_STACK_OVERFLOW 2`,
  `configGENERATE_RUN_TIME_STATS 1` (TIM2), `configASSERT` → `fault_assert`.
- Monitor (öncelik 1, 1 s): CPU yükü (IDLE payından, `CPU_LOAD_PERMILLE`), en az yığın, 60 s'de boot
  sayacı sıfırlama. Plus-TCP ağ olayı `LINK_UP` / `LINK_DOWN` olarak loglanır.
- Ölçüm pinleri: PE13 (D3), PE14 (D4), Arduino başlığında.

### PC simülatörü (F5)

`modbus_sim` firmware'in modlar, log_kayit ve regmap kodunu kullanır: sistem komutları (MODE_SET,
CAPS_OVERRIDE, ESTOP_RELEASE, BLACKBOX_DUMP) kartla aynı sonuç kodlarını verir, FAULT_INJECT exception 03
(simülatörde fault üretilmez). Log UDP 5003'e gider (`--log PORT`, 0: kapalı; zaman damgası çalışma
süresi). Kartsız GUI denemesi için `--fault TIP` (1–7): açılışta o tipte örnek bir kayıt ve 51 kayıtlık
korunan kara kutu (iş atamaları, POS, sonda FAULT_RECORD).

```powershell
.\build\host\modbus_sim.exe 1502 12345 --fault 5
```

### Wireshark (F5 eklemeleri)

`hangar.lua` MODE_SET (0x40), CAPS_OVERRIDE (0x41), ACK/NACK (0x80) ve LOG_RECORD'u (0x90) çözer.
LOG_RECORD'da her kayıt ayrı bir alt ağaçtır: zaman, seq, kaynak, seviye, olay ve katalogdaki biçimle
açıklama (ör. `#102 ROBOT_1A INFO POS (42000, -4000, 1500) mm MOVING %87 is 233`); her kaydın kendi CRC'si
denetlenir (`hangar.log.crc.bad`). Örnek filtreler: `hangar.log.event == 0x0012` (iş atamaları),
`hangar.log.replay == 1` (kara kutu dökümü), `hangar.mod.yeni == 1` (YANGIN), `hangar.ack.kabul == 0`
(NACK). `test_dissector.py` **63/63**.

### GUI (F5 eklemeleri)

- **Mod ve güvenlik:** büyük E-STOP düğmesi, durum, E-STOP kaynağı / sayısı, `ESTOP_RELEASE` (yalnızca
  ESTOP'ta açık; F7'den beri posta kutusundan), SAFE uyarısı; depo başına mod seçimi + "Uygula (MODE_SET)";
  CAPS_OVERRIDE (robot seçimi, 9 yetenek kutusu, uygula / kaldır, fabrika / kısıtlama / etkin
  yetenekler); son sistem komutunun sonucu. NACK bir uyarı penceresiyle gösterilir.
- **Fault ve kara kutu:** kaydın bütün alanları çözülmüş olarak (CFSR bitleri adlarıyla, MMFAR/BFAR
  geçerliliği, EXC_RETURN, WDG maskesi görev adlarıyla, reset nedeni, SAFE, kart / ELF BUILD_HASH
  karşılaştırması); ELF ve addr2line yolu + "Satırları çöz" (arka planda, sonuç önbellekte); kara kutu
  tablosu ve "Kara kutuyu dök"; FAULT_INJECT (onay penceresiyle, yalnızca kart izin veriyorsa açık).
- **Log:** UDP 5003 canlı tablo (son 5000 kayıt, sanal liste), seviye filtresi, "POS kayıtlarını gizle",
  "Sona kaydır"; **SEQ boşluk göstergesi** (kayıp kayıt sayısı, son boşluk, kartın LOG_DROPS'u; boşluktan
  sonraki satır renkli), kart yeniden başlaması (seq geri gider) ayrı sayılır. **SQLite:** her kayıt
  `%LOCALAPPDATA%\HANGAR-3\hangar_log.db`'ye (`log` tablosu: alınma zamanı, ts, seq, kaynak, seviye,
  olay, args, replay, önceki kayıp, metin; WAL). Ayarlar `%LOCALAPPDATA%\HANGAR-3\gui.json`'da.
- Yeni paket: **Microsoft.Data.Sqlite 10.0.16** (+ SQLitePCLRaw 2.1.14), nuget.org, kilit dosyalarında.
- Eski "Güvenlik" sekmesi **Ayarlar** oldu (telemetri / log seviyesi, filo tohumu, coil'ler).

### Host testleri (F5 eklemeleri)

| Dosya | Test | Ne denetler |
|---|---|---|
| `test_fault_kayit.c` | 6 | CRC-32, mühür ve geçerlilik, görev adı, 400–431 kodlaması (2 karakter / register), boş kayıt ve doyma, SW → FAULT kesinleştirme |
| `test_log_kayit.c` | 7 | kayıt düzeni ve CRC (0x29B1), argüman paketleme, ilk açılış, fault sonrası koruma ve döküm (REPLAY / SON), bozuk başlık, LOG_RECORD yükü, sel: kayıp ve seq |
| `test_modlar.c` | 6 | `caps_valid`, dokümandaki mod matrisi, override ve sınırlar, SysEvents mod bitleri, Safety E-STOP ve MODE_SET / CAPS akışı |
| `test_wdg.c` | 9 | zaman aşımları, sayaç 0'a dönmez, hiç gelmeyen izlenmez, düzenli check-in takılmaz, **takılma ≤ 500 ms'de reset** (hesap), deadlock'ta iki görev de maskede (ilk tespitten sonraki tarama), maske okuma durumu değiştirmez, slot adları, boot döngüsü (3 → SAFE, 60 s, POR) |
| `test_davranis.c` (+2) | 13 | YANGIN: ürünü bırakır, tahliye; SIZINTI: HAZMAT dışı durur |
| `test_dispatcher.c` (+3) | 11 | modlara göre atama kuralları, CAPS_OVERRIDE ile atama, mod kesintisinde işin yeniden kuyruğa girmesi |
| `test_regmap.c` (+2) | 17 | fault ve güvenlik blokları, sistem komutu doğrulaması |

Toplam **22 dosya, 189 test**, hepsi geçiyor. NUnit **83 geçti, 6 atlandı** (kart gerektiren HIL
testleri); F5 için ICD uyumu (`FREG_*`, `REG_GV_*`, olay ve kaynak kodları, WDG slot adları `wdg.c` ile),
fault / CFSR çözümü, addr2line çıktısı, gerçek IAR ELF'inde BUILD_HASH, log kaydı / SEQ boşluğu / SQLite
ve simülatöre karşı uçtan uca (fault kaydı, döküm, MODE_SET, NACK). `tools/modbus_test.py` F5 bloklarını
ve sistem komutlarını deniyor (**65/65**; `--estop` ile E-STOP kurma ve `ESTOP_RELEASE` dahil **69/69**).
Betik güvenlik bloğundaki `ENJEKSIYON` (455) değerine bakar: Debug derlemeli kartta geçerli bir
FAULT_INJECT göndermez (kartı resetler, ardışık fault sayacını artırır), yalnızca tür 0 ve 12'nin
reddini dener; kartta Debug ile 66 denetim çıkar.

### Kart testi (F5)

1. **Derle ve yükle (Debug).** `HNG_IWDG_ENABLE=1`, `HNG_FAULT_INJECT=1`. Yükledikten sonra debug
   oturumunu kapatın (**Stop Debugging**, Ctrl+Shift+D): IWDG çekirdek durunca durduğu ve fault reseti
   debugger'ı kopardığı için testler serbest çalışan kartla yapılır.
2. GUI'yi bağlayın. **Fault ve kara kutu** sekmesinde BUILD_HASH (kart) ile ELF aynı olmalı ("kartla
   aynı"). `python tools/modbus_test.py` → 66/66 (Debug kart).
3. **6 fault tipi:** FAULT_INJECT ile 1 NULL yazma, 2 sıfıra bölme, 3 NULL fonksiyon, 4 yığın taşması,
   5 assert, 9 ters kilit. Her birinde kart resetlenir; GUI yeniden bağlanınca "Satırları çöz": tip ve
   satır ICD'deki tabloyla aynı olmalı (1–3 `enjeksiyon.c`, 5 `enjeksiyon.c` satırı kayıtta, 9 `kilit.c`;
   4'te görev adı Dispatcher). Her resette "Ardışık fault" artar: **üçüncüden sonra kart SAFE açılır**
   (Sistem durumu SAFE, robot ve Dispatcher yok) — kabulün bir maddesi. SAFE'te Dispatcher çalışmadığı
   için kart enjeksiyonu reddeder (exception 03, GUI'de düğme kapalı): kartın **RESET** düğmesine basın
   (sayaç sıfırlanır), kalan türlerle devam edin. Arada elle reset gerekmez; fault kartı kendisi
   resetler. SAFE'e düşmeden sürdürmek için iki enjeksiyon arasında 60 s bekleyin (başarılı çalışma
   sayacı sıfırlar) ya da RESET'e basın.
4. **Takılmalar (≤ 500 ms):** lojik analizörü PE13 (D3) ve NRST'ye (Arduino güç başlığındaki RESET)
   bağlayın, NRST düşen kenarında tetikleyin. 6 HANG robot, 7 sonsuz döngü, 8 meşgul döngü, 10 deadlock:
   PE13 ↑ → NRST ↓ ≤ 500 ms (beklenen 300–490 ms), kayıtta tip IWDG ve görev adı sırasıyla Robot10,
   Dispatcher, Mesgul10, "Dispatcher, Robot10" (WDG maskesi). Her ikisinden sonra RESET düğmesi (SAFE'e
   düşmesin).
5. **Buton E-STOP gecikmesi (≤ 5 ms):** PE13 (D3) ve PE14 (D4); mavi B1 düğmesine basın: iki kenar arası
   beklenen ~0,1 ms. GUI'de E-STOP kaynağı "buton"; Wireshark'ta `hangar.type == 0x7f`. Kaldırmak için
   **Mod ve güvenlik → E-STOP'u kaldır**.
6. **Mod matrisi:** her depo için YANGIN, SIZINTI, BAKIM'ı uygulayın; Robotlar sekmesinde etkin
   yetenekler ICD'deki tabloyla aynı, Harita'da YANGIN'daki taşıyıcılar ürünü bırakıp GİRİŞ'e gider,
   SIZINTI'da HAZMAT dışı robotlar yavaşlayıp durur, BAKIM deposuna iş atanmaz. Geçersiz CAPS maskesi
   (ör. yalnızca CARRY) → NACK penceresi, Log'da `CAPS_NACK`.
7. **Kara kutu:** bir fault'tan sonra "Kara kutuyu dök": fault'tan önceki son kayıtlar (POS, iş
   atamaları) REPLAY ile gelir, sonuncuları FAULT_INJECT; Log'da `BOOT` ve `FAULT_RECORD`. Wireshark'ta
   `hangar.log.replay == 1`.
8. **Log seli (11):** LOG_DROPS artar (Log sekmesindeki gösterge kırmızı, SEQ boşluğu), kart resetlenmez,
   WDG_STUCK yok.

Live Watch'a ekleyin:

| Değişken | Beklenen |
|---|---|
| `g_wdg_mgr.besleme` | saniyede 10 artar; `takilan`, `aclik` 0 |
| `g_logger.yazilan`, `g_logger.kayip` | yazılan artar, kayıp 0 (log seli hariç) |
| `g_monitor.cpu_binde`, `en_az_yigin` | yük birkaç yüz binde; yığın payı 0'a yaklaşmamalı |
| `g_motion_enable` | 1; E-STOP'ta 0 |

## F6: Arıza devri

Kabul ölçütü (yol haritası, doküman HNG-F-06 / HIL-03): **devir ≤ 500 ms; her iş tam bir kez
bitiyor.** Register'lar, olaylar ve FAULT_REPORT: [docs/icd.md](docs/icd.md#arıza-devri-f6).

Dokümanın ötesinde (F6 eki): arızalı robot yerinde kalmaz. İLETİŞİM ve TAKILI kendini toparlar;
MOTOR, BATARYA ve kalıcı arızayı, ortak hattı (CAN hattı gibi) dinleyen **3 servis robotu** onarır.

```
robot gorevi: ariza_denetle (Modbus ROBOT_ARIZA) ─► COMM: susar (HB yok, filo kaydi donar)
                                                   MOTOR / BATARYA: FAULT + FAULT_REPORT (0x51)
                                                   TAKILI: program donar, HB surer, kira yenilenmez
Dispatcher turu (50 ms) basinda ariza_devri():
   HB yasi > 300 ms ─┐
   kayit FAULT ──────┼─► robot arizali (aday degil) ─► sahibi oldugu her is: devret()
   kira doldu ───────┘        epoch++, sahip 0
                              urun robotta  ─► urun ARIZADA, is RESCUE (kaynak: robotun hucresi)
                              urun hedefte  ─► is DONE (tam bir kez), JOB_DONE
                              3. devir      ─► FAILED (sonuc DEVIR), siparis BASARISIZ
                              diger         ─► SUSPENDED ─► atamalar(): ilk uygun robot, FAILOVER logu
onarilan robot: eski epoch'la PROGRESS ─► RED (STALE_EPOCH) ─► urunu hucresine birakir, IDLE, yeniden aday

ortak hat (BusRouter): HEARTBEAT 01, FAULT_REPORT 51, SERVIS 52 ─► butun SERVIS robotlarina da (gonderen haric)
servis robotu (parkta): talep (rapor / FAULT HB / 12 s sessizlik) ─► mesafe/250 ms bekle ─► USTLEN (52)
   ─► arizali robotun komsu hucresine git ─► BASLA ─► onarim (MOTOR 20 s, BATARYA 10 s, diger 5 s) ─► BITTI ─► park
```

### F6: tespit ve kira

- **Heartbeat:** BusRouter her robotun son heartbeat zamanını tutar; Dispatcher turundan önce yaşlar
  alınır (`dispatcher_hb_yaslari`). 300 ms (3 heartbeat) gelmezse robot arızalıdır. Tespit en geç
  100 + 300 + 50 ms (son heartbeat, eşik, tur).
- **Rapor:** robot kaydı FAULT ise (MOTOR, BATARYA) bir sonraki turda.
- **Kira:** her atamada `lease_deadline = şimdi + 1000 ms`. Robot IN_PROGRESS işinde en geç 500 ms'de bir
  PROGRESS gönderir (adım bitmese de); her PROGRESS kirayı 1000 ms uzatır. Heartbeat'i süren ama
  programı donmuş robot (TAKILI) böyle yakalanır: 500–1050 ms.
- Arızalı robot `robot_puani`'nda elenir (`ARIZALI_MASKE`). Durumu FAULT değil, heartbeat'i taze ve
  kaydında iş yoksa geri alınır (`ROBOT_FAULT` tespit 0, `ROBOT_DONEN`).

### F6: devir ve tam bir kez

- Devirde işin epoch'u artar: arızalı robotun geç kalan ACK / PROGRESS / DONE'u reddedilir
  (`STALE_EPOCH`, F4 fencing'i). İş silinmişse (RESCUE bitti) de reddedilir ve loglanır.
- Ürün arızalı robotun üstündeyse yeni ürün durumu **ARIZADA** (7): robotun rezerve ettiği hücrede,
  tutan o robot. İş **RESCUE** olur: kurtarıcı robot o hücrenin komşusuna yanaşır, ürünü alır ve işin
  asıl hedefine (rampa, kontrol istasyonu, iade ya da raf) götürür; sipariş akışı sürer.
- Ürün zaten işin hedefindeyse (robot bıraktı, DONE'u gönderemeden arızalandı) iş **DONE** sayılır:
  ikinci kez yapılmaz. Böylece her iş tam bir kez biter.
- Aynı iş üçüncü kez devredilecekse FAILED (sonuç DEVIR 9) ve sipariş BASARISIZ (neden DEVIR 4): bir
  işin robotları art arda bozuluyorsa sonsuz devir yerine alarm.
- **Zombi robot:** onarılan robot eski işine eski epoch'la bir PROGRESS yazar; red alınca işi bırakır,
  ARIZADA ürünü bulunduğu hücreye indirir (YERDE; Dispatcher yerleştirme işi açar), rampa yuvasını ve
  rezervasyonlarını bırakır.
- Sahipsiz ARIZADA ürün (iş ve sipariş yok) için Dispatcher kendisi RESCUE işi açar (rafa, bozuksa iade
  rafına).
- **Devir süresi** Dispatcher'ın ölçtüğü tespitten yeni atamaya geçen süredir (`FAILOVER` logunda ve
  1607 / 1608'de). Boşta uygun robot varsa devir tespitle aynı turda olur (0 ms); filo doluysa iş
  dokümandaki gibi PENDING bekler ve süre o kadar uzar (`test_devir`'de 4650 ms: kabul ölçütü boşta
  robot varken ölçülür). Kurtarma işinin (RESCUE) önceliği **0 (tahliye)**: ürün arızalı robotun
  üstünde beklerken sipariş işleri onu geçemez, gerekirse askıya alınır.
- Kartta ilk tam koşu 43/44 idi: BATARYA senaryosunda devir 3650 ms. Arızalanan 0x1A bir HAZMAT robotuydu
  ve tehlikeli ürün (Kimyasal) taşıyordu; ürünü yalnızca HAZMAT robotu alabilir, diğer iki HAZMAT robotu
  (0x18, 0x1B) meşguldü. İş dokümandaki gibi (s.12 adım 6) PENDING bekledi. `failover_test.py` artık
  500 ms sınırını yalnızca enjeksiyon anında işi alabilecek boş robot varken uygular; yoksa bekleme
  süresini yazar.

### F6: onarım (ortak hat, servis robotları, kendini toparlama)

Dokümanda arızalı robotun onarımı yok: robot arızalandığı yerde kalır. Bu ek onu kapatır.

- **Ortak hat:** Robotlar CAN hattındaki düğümler gibi tek bir hattı (BusQueue → BusRouter) paylaşır.
  BusRouter HEARTBEAT (01), FAULT_REPORT (51) ve SERVIS (52) mesajlarını Dispatcher'a ek olarak bütün
  servis robotlarına da iletir (gönderen hariç; CAN kabul filtresi gibi). UDP 5002 aynası her çerçeveyi
  bir kez gösterir. Heartbeat artık 6 bayt: durum, batarya, arıza kodu, 0, bulunduğu hücre (`dugum`).
  Böylece heartbeat yükü `04 50 01 00 00 9C` (FAULT, %80, MOTOR, 0, hücre 156) olan bir çerçeveden,
  başlıktaki SRC ile, hangi robotun hangi hücrede neden durduğu anlaşılır.
- **Servis robotları:** filonun son üç kimliği SERVIS tipidir (`HNG_ROBOT_SERVIS` 7, yetenek
  `HNG_CAP_SERVIS` 0x200). Robotlar her deponun son park hücresinde (servis parkı, haritada **S**)
  bekler ve iş almaz. Filo 12–13 işletme robotu ve 3 servis robotu: tohum 73 → 16, 12345 → 15.
- **Talep:** Servis robotu kendi tablosunda her robotun durumunu tutar. Talep üç yoldan açılır:
  - kodu sıfırdan farklı bir FAULT_REPORT,
  - durumu FAULT ve kodu sıfırdan farklı bir heartbeat,
  - 12 s sessizlik (2 × 5 s toparlama + pay).

  Heartbeat ya da raporda kodun 0 olması ya da SERVIS BITTI talebi kapatır. FAULT'taki robot,
  servis gelip BASLA diyene kadar raporunu 1 s'de bir tekrarlar (J1939 DM1 gibi). Bu sayede raporu
  kaçıran servis robotu da arızayı öğrenir.
- **Üstlenme (dağıtık):** Boştaki (parkta ya da BOS, batarya ≥ %30) servis robotu `mesafe_mm / 250` ms
  bekler ve hatta USTLEN yayınlar. En yakın robot önce konuşur. Aynı anda iki robot üstlenirse küçük
  kimlik kazanır, öteki BIRAK der. Merkezî bir atama yok: Dispatcher servis robotlarını bilmez.
- **Onarım:** Servis robotu arızalı robotun komşu hücresine yanaşır, BASLA yayınlar ve beklenen süre
  kadar çalışır: MOTOR 20 s, BATARYA 10 s (batarya %100), diğer 5 s. Ardından BITTI yayınlar; arızalı
  robot onarılır (`ROBOT_ARIZA` logunda onaran SERVİS) ve Dispatcher onu geri alır. Servis robotu parka
  döner.
- **Kendini toparlama:** İLETİŞİM arızasında iletişim birimi 5 s sonra yeniden başlar. TAKILI robotu
  3 s sonra robotun kendi watchdog'u kurtarır. Onaran KENDİ olarak loglanır, servis gerekmez. Kalıcı
  arızada (`ROBOT_ARIZA` arg2 | 0x40) iki deneme başarısız olur:
  - TAKILI robot FAULT'a geçer ve rapor gönderir,
  - İLETİŞİM robotu sessiz kalır; servis robotları 12 s sessizlikten sonra gelir.
- **Hareketsiz robot (F8'de kaldırıldı: robotlar birbirinin üzerinden geçer, arızalı robot engel değil):** Arızalı robotun hücreleri rezervasyonda kalıcı engel sayılır. Diğer robotlar
  arızalı robotun çekilmesini beklemez, etrafından dolaşır. Arızalı robot yalnızca bulunduğu hücreyi
  (ve yarım kalan adımın önündeki hücreyi) tutar. Yol bulamayan servis robotu o talebi 10 s atlar;
  haritada sağ taraf sola yalnızca 2. satırdan bağlanır ve o koridordaki arızalı robot yolu kesebilir.
- **Sayaçlar:** 1612 kendini toparlayan, 1613 servis üstlenme, 1614 servis onarımı, 1615 en uzun servis
  süresi (0,1 s, talepten onarıma). Log olayı `SERVIS` (0x0025): işlem, robot, kod, talepten bu yana
  süre, servis robotunun hücresi.

**WCET ile ilişkisi:** WCET bir kod parçasının (Dispatcher turu, bir mesajın işlenmesi, robot adımı)
en kötü yürütme süresidir (C). Görevin cevap süresi (R) bunun üstüne öncelikli görevlerin kesmesini
ekler. Boş robotu beklemek, servis robotunun yolu ve onarım süresi (MTTR) ise kuyruk ve iş gecikmesidir,
WCET değildir. WCET'e giren şunlardır:
- Dispatcher'ın arıza devri döngüsü (16 robot × iş tablosu, sınırlı),
- BusRouter'ın dinleyicilere kopyalaması (en çok 3 servis robotu),
- servis robotunun talep taraması (16 robot) ve yol araması (A*, sınırlı düğüm).

"Devir ≤ 500 ms" ancak tespit anında uygun boş robot varsa geçerli bir zamanlama sözüdür. Yoksa iş
dokümandaki gibi PENDING bekler. İki arıza aynı anda (iki servis robotu, `test_devir`
`iki_ariza_iki_servis`) dokümandaki WCS #5'in ("E-STOP kaldırılırken 2 robotun aynı anda arızaya
geçmesi") girdisidir: o turda Dispatcher iki devri birden yapar.

### Firmware (F6)

- `dispatch/dispatcher.c`: `ariza_devri`, `tespit_et`, `devret`, `devir_logu`; özet sayaçları ve
  `ARIZALI_MASKE`. `dispatch/is_tablosu`: `t_devir_ms`, `devir`, `devreden`, `kira_yeni`;
  `is_ilerleme` / `is_bitir` RED / TAMAM / KILIT döndürür. `dispatch/envanter`: ARIZADA,
  `env_arizaya_al`, `env_arizadan_indir`.
- `fleet/davranis.c`: arıza türleri, kira yenileme, RESCUE programı (`teslim_ekle` ile PICK / TRANSFER
  / İADE / YERLEŞTİR ortak teslim adımları), zombi temizliği. `fleet/robot_gorevi.c`: Modbus'tan gelen
  arıza isteği `volatile` bir baytla robot görevine geçer, robot kendi bağlamında uygular; COMM'da
  heartbeat ve filo kaydı yazılmaz, gelen mesajlar atılır.
- Modbus: sistem komutu 6 `ROBOT_ARIZA` (arg1 robot *k*, arg2 arıza kodu, 0 = onar, | 0x40 kalıcı),
  FAULT_INJECT gibi yalnızca `HNG_FAULT_INJECT=1` derlemesinde (Debug); 1600–1631 arıza devri bloğu
  (1612–1615 onarım sayaçları).
- Onarım (F6 eki): `net/bus_router.c` dinleyici kopyası (HEARTBEAT, FAULT_REPORT, SERVIS → servis
  robotları); `fleet/davranis.c` servis robotu (talep tablosu, üstlenme, yanaşma, onarım) ve kendini
  toparlama; `fleet/rezervasyon.c` hareketsiz robot engelleri; `fleet/harita.c` servis parkı;
  `fleet/fleet_gen.c` son üç kimlik SERVIS; `dispatch/dispatcher.c` RESCUE önceliği 0.
- Yeni görev, kuyruk ya da kilit yok: devir Dispatcher'ın 50 ms turunda, kilit sırası F4'teki gibi
  (JobTable → Reservation → Inventory).

### PC simülatörü (F6)

`modbus_sim` aynı kodu `dunya_host` üzerinden çalıştırır; robot arızası simülatörde hep açıktır (1611 = 1)
ve hemen uygulanır. COMM'daki robotun heartbeat'i kesilir ve Modbus robot kaydı donar (kartta filo
tablosu gibi). Kabul betiği:

```powershell
.\build\host\modbus_sim.exe 1502 12345 --tlm 0 --bus 0
```

```powershell
python tools\failover_test.py --ip 127.0.0.1 --port 1502
```

Betik her arıza türü (COMM, MOTOR, BATARYA, TAKILI; isteğe bağlı KALICI_COMM, KALICI_TAKILI) için iki
sipariş verir, siparişi taşıyan (tercihen ürünü üstündeki) robota arızayı enjekte eder, tespit süresini
(PC'den, 20 ms yoklama) ve Dispatcher'ın ölçtüğü devir süresini denetler. 500 ms sınırı, enjeksiyon
anında işi alabilecek boş robot varsa uygulanır. Ardından onarımı bekler: COMM / TAKILI kendini toparlar
(1612), MOTOR / BATARYA / kalıcı arızayı servis robotu onarır (1613–1614; beklerken servis robotlarının
durumu yazılır). `--elle` ile robotu betik onarır. Sonra zombi reddi, geri alınma ve siparişlerin tam
bir kez teslimi denetlenir.

```powershell
python tools\failover_test.py --ip 127.0.0.1 --port 1502 --turler COMM,MOTOR,BATARYA,TAKILI,KALICI_COMM,KALICI_TAKILI
```

Simülatörde (tohum 12345, 12 + 3 servis robotu, altı senaryo) **70/70**:

| Arıza | Tespit (PC'den) | Devir (Dispatcher) | Onarım | Enjeksiyondan onarıma | Siparişler |
|---|---|---|---|---|---|
| İLETİŞİM | 323 ms heartbeat | < 50 ms | kendini toparladı | 5,0 s | RESCUE, 2/2 teslim, STALE |
| MOTOR | 58 ms rapor | < 50 ms | servis robotu | 39,6 s | RESCUE, 2/2, STALE |
| BATARYA | 59 ms rapor | < 50 ms | servis robotu | 36,1 s | RESCUE, 2/2, STALE |
| TAKILI | 860 ms kira | < 50 ms | kendini toparladı | 3,1 s | RESCUE, 2/2, STALE |
| kalıcı İLETİŞİM | 358 ms heartbeat | < 50 ms | servis (12 s sessizlikten sonra) | 59,9 s | RESCUE, 2/2, STALE |
| kalıcı TAKILI | 895 ms kira | 50 ms (boş uygun robot yoktu, PENDING) | servis | 67,8 s | RESCUE, 2/2, STALE |

Envanter her örnekte tutarlı, devirde başarısız iş yok, altı robot da geri alındı, sonda arızalı robot
yok. `modbus_test.py` simülatörde **72/72**.

Önceki sürüm (onarım yokken, betik elle onarıyordu) **44/44**:

| Arıza | Tespit (PC'den) | Yol | Devir (Dispatcher) | Sonuç |
|---|---|---|---|---|
| İLETİŞİM | 362 ms | heartbeat | 0 ms | ürün robottaydı → RESCUE, 2/2 sipariş teslim, zombi STALE |
| MOTOR | 57 ms | rapor | 0 ms | RESCUE, 2/2 teslim, STALE |
| BATARYA | 92 ms | rapor | 0 ms | RESCUE, 2/2 teslim, STALE |
| TAKILI | 906 ms | kira | 0 ms | RESCUE, 2/2 teslim, STALE |

Envanter her örnekte tutarlı, devirde başarısız iş yok, onarılan dört robot da geri alındı.

### Wireshark (F6 eklemeleri)

`hangar.lua` FAULT_REPORT'u (0x51) çözer (`hangar.ariza.kod`, batarya, iş, epoch, ürün, düğüm) ve log
olaylarını açıklar: `ROBOT_FAULT robot 1A HEARTBEAT COMM hb 350 ms is 233`, `FAILOVER is 233/2 robot 1A ->
11 150 ms RESCUE devir 1`, `ROBOT_ARIZA ONARILDI (KENDI)`. Sonuç DEVIR ve sipariş nedeni DEVIR eklendi.
Onarım: SERVIS mesajı (0x52, `hangar.servis.islem`, `.robot`, `.kod`, `.dugum`), heartbeat'te arıza adı
ve hücre (`hangar.hb.dugum`, Info `COMM (3, 4)`), `SERVIS` olayı (`BITTI robot 12 MOTOR 46.1 s (19, 5)`).
Filtre örneği: `hangar.type == 0x52 || hangar.ariza.kod`. `test_dissector.py` **76/76**.

### GUI (F6 eklemeleri)

- **Arıza devri** sekmesi: robot ve arıza türü seçimi, "Arızayı uygula" / "Onar" (yalnızca kart izin
  veriyorsa açık); 1600–1631 sayaçları (son / en uzun devir 500 ms sınırına göre yeşil / kırmızı); robot
  başına kendi durumu, Dispatcher'ın görüşü (aday / ARIZALI), tespit yolu, iş, dönem, heartbeat yaşı.
- **Harita:** Dispatcher'ın arızalı saydığı robot kırmızı ve kırmızı halkalı (COMM / TAKILI robotun kendi
  durumu FAULT olmadığı için halka ayırt eder). **Robotlar** tablosunda satırı kırmızı.
- Log ve tablolarda yeni adlar: `ROBOT_ARIZA` olayı, `ROBOT_FAULT` / `FAILOVER` açıklamaları, iş
  sonucu adları (DEVİR dahil), ürün durumu "arızalı robotta", sipariş nedeni "robot 3 kez arızalandı".
- Okuma planına 2 Hz'de 1600–1631 eklendi (~37 istek/s).
- Onarım: **Kalıcı** kutusu (arg2 | 0x40), dört yeni sayaç (kendini toparlayan, servis üstlenme / onarım,
  en uzun servis süresi), arıza türü açıklamalarında onarım yolu. Son / en uzun devir 500 ms'yi aşarsa
  turuncu (boş robot yoktu, iş bekledi olabilir; kart bunu ayırt etmez).
- Harita: servis robotu **kare**, servis parkı **S**; log'da `SERVIS` olayı ve `ROBOT_ARIZA`'da onaran
  (elle / kendini toparladı / servis robotu). Yeni tip SERVİS, yetenek `Servis`, mesaj tipi 0x52.

### Host testleri (F6 eklemeleri)

| Dosya | Test | Ne denetler |
|---|---|---|
| `test_devir.c` (yeni) | 11 | tam simülasyon (HIL-03 karşılığı): COMM ürün taşırken (tespit ≤ 450 ms, devir ≤ 500 ms, RESCUE önceliği 0, sipariş tam bir kez teslim, zombi STALE, 5 s sonra kendini toparlar), MOTOR + elle onarım (FAULT_REPORT, ürün ARIZADA → YERDE), MOTOR servis robotuyla (46 s), TAKILI (kira, 3 s sonra toparlar), BATARYA servisle %100 (37 s), kısa kesinti devir değil (200 ms), ürün alınmadan arıza, dolu filoda bekleme (4650 ms), kalıcı COMM (12 s sessizlik → servis, 35 s), kalıcı TAKILI (117 s), aynı anda iki arıza iki ayrı servis robotu; devir ≤ 500 ms boş uygun robot varken; her adımda envanter tutarlı ve çarpışma yok |
| `test_rezervasyon.c` (+1) | 8 | hareketsiz robot: yarım adımın önü dahil iki hücre dışında bırakma, kalıcı engel maskesi, sıfırlama |
| `test_harita.c` (+1) | 10 | servis parkları (330, 335, 347; GUI ile aynı) |
| `test_fleet_gen.c`, `test_telemetri.c`, `test_modlar.c` | | son üç kimlik SERVIS, 6 baytlık heartbeat, SERVIS yetenek satırı |
| `test_dispatcher.c` (+5) | 16 | üçüncü arızada FAILED (sonuç DEVIR, maske), kira dolunca devir (süre 150 ms), heartbeat kesilince devir, ürün robottayken RESCUE, ürün hedefteyse iş tamam |
| `test_regmap.c` (+1) | 18 | 1600–1631 kodlaması ve doyma (1612–1615 dahil), ROBOT_ARIZA doğrulaması (izin, robot, kod, kalıcı bayrağı) |
| `test_senaryo.c` | 3 | normal çalışmada hiç arıza / kira / devir yok, fencing reddi değişmedi; F4 sonuçları birebir aynı |

Toplam **23 dosya, 209 test**, hepsi geçiyor. NUnit **86 geçti, 6 atlandı** (F6: ICD uyumu `REG_DV_*`,
`HNG_ARIZA_*`, `DSP_TESPIT_*`, `IS_SONUC_*`, `HNG_SERVIS_*`, `HNG_ONARIM_*`; devir bloğu çözümü; olay
açıklamaları; 2 Hz okuma planı; servis parkları; simülatör filosu 12 + 3 servis).
`tools/modbus_test.py` F6 bloğunu ve geçersiz ROBOT_ARIZA komutlarını dener (simülatörde **72/72**).

### Kart testi (F6)

1. **Derle ve yükle (Debug)** (`HNG_FAULT_INJECT=1`: ROBOT_ARIZA yalnızca bu derlemede açık), debug
   oturumunu kapatın. GUI'de **Arıza devri** sekmesinde düğmeler açık olmalı (1611 = 1).
2. `python tools\failover_test.py`: dört arıza türü; her biri için tespit, devir ≤ 500 ms (boş uygun robot
   varken), onarım (COMM / TAKILI kendini toparlar, MOTOR / BATARYA servis robotu), zombi reddi, geri
   alınma ve siparişlerin tam bir kez teslimi. Kalıcı arıza için `--turler KALICI_COMM,KALICI_TAKILI`.
   Test sırasında GUI'den sipariş vermeyin.
3. GUI'de elle: Harita'da ürün taşıyan bir robotu seçip **İLETİŞİM** arızası verin: robot kırmızı halkalı
   olur, ~0,4 s içinde başka bir robot o hücreye yönelir (RESCUE); Log'da `ROBOT_FAULT`, `FAILOVER`.
   **Onar**: robot ürünü bırakmışsa yeniden aday olur, Log'da `STALE_EPOCH` ve `ROBOT_FAULT ... geri döndü`.
   Onar'a basmazsanız robot 5 s sonra kendini toparlar.
4. **MOTOR** arızası verin ve Onar'a basmayın: en yakın servis parkındaki kare robot yola çıkar, arızalı
   robotun yanında durur, 20 s sonra robot onarılır ve servis robotu parka döner. Log'da `SERVIS`
   ÜSTLENDİ / BAŞLADI / BİTTİ, `ROBOT_ARIZA onarıldı (servis robotu)`; sayaçlar 1613 / 1614 artar.
5. Wireshark: `hangar.type == 0x51` (MOTOR / BATARYA raporları), `hangar.type == 0x52` (servis),
   `hangar.log.event == 0x0021`.

Live Watch'a ekleyin:

| Değişken | Beklenen |
|---|---|
| `g_is.fencing_red` | onarımdan sonra artar (zombi yazması) |
| `g_robot_sayac[k].sessiz_atilan` | COMM'daki robot *k*'nin attığı mesajlar artar, onarımdan sonra durur |
| `g_robot_sayac[k].dinlenen` | servis robotu *k*: hattan dinlenen HEARTBEAT / FAULT_REPORT / SERVIS, sürekli artar |
| `g_robot_sayac[k].toparlama` | COMM / TAKILI robot *k* kendini toparladıkça artar |
| `g_robot_sayac[k].servis_onarim` | servis robotu *k*'nin onardığı robot sayısı |

### Kartta alınan sonuçlar (F6, 14.12.2026)

Debug derlemesi, filo 13 + 3 servis robotu (16). `failover_test.py` **49/49**, `modbus_test.py` **73/73**
(RTT medyan 0,53 ms).

| Arıza | Robot | Tespit (PC'den) | Devir (Dispatcher) | Onarım | Enjeksiyondan onarıma | Siparişler |
|---|---|---|---|---|---|---|
| İLETİŞİM | 0x12 | 330 ms heartbeat | < 50 ms | kendini toparladı | 5,0 s | RESCUE (0x18), 2/2 teslim, STALE |
| MOTOR | 0x12 | 92 ms rapor | < 50 ms | servis 0x1D | 39,5 s | RESCUE (0x18), 2/2, STALE |
| BATARYA | 0x12 | 93 ms rapor | < 50 ms | servis 0x1E | 71,9 s | RESCUE (0x10), 2/2, STALE |
| TAKILI | 0x11 | 904 ms kira | < 50 ms | kendini toparladı | 3,1 s | RESCUE (0x10), 2/2, STALE |

Her senaryoda enjeksiyon anında işi alabilecek boş robot vardı; dört devir de tespitle aynı turda oldu
(ilk kart koşusundaki HAZMAT beklemesi bu koşuda yaşanmadı). BATARYA'da servis robotu 0x1E B deposundan
hücre 247'ye ~60 s yol aldı; MTTR'nin çoğu yol. Envanter her örnekte tutarlı, devirde başarısız iş yok,
sonda arızalı robot yok.

## F7: Kriptolu haberleşme

Kabul ölçütü (doküman HNG-SEC-01..03): **kritik komutlar AES-128-GCM ile şifrelenir ve doğrulanır;
tekrarlanan mesajlar ve reset öncesi yakalanmış mesajlar reddedilir; UDP telemetri bütünlük korumalıdır
(GMAC), içerik Wireshark'ta okunur kalır.** Çerçeve biçimi, komutlar ve register'lar:
[docs/icd.md](docs/icd.md#güvenli-posta-kutusu-f7).

```
acilis:   RNG -> SESSION_ID (8 B, IN 14-17) ─► oturum anahtari = HKDF-SHA-256(PSK, SESSION_ID, "HANGAR-3 oturum v1")
          CRYP oz testi (4 vektor) ─► gecti: GCM donanimda | kaldi: yazilimda (TF-PSA-Crypto) ─► iki arka ucun olcumu (IN 2096-2127)

GUI / betik                                              kart (ModbusSrv)
  FC04 2080-2081: son kabul edilen sayac
  CTR = son + 1, nonce = SID[0..6] | 01 | CTR
  AES-GCM(TYPE + yuk), AAD = VER DIR CTR Unit SID
  FC16 HR 1000.. [boy, cerceve] ───────────────────────►  bicim ─► etiket ─► CTR > son? ─► komut (olagan yol)
                                 ◄─── exception 03 ────  (biri tutmazsa: sayac + SEC_TAG_FAIL / SEC_REPLAY logu)
  FC04 IN 2000.. ◄──────────────────────────────────────  ACK(80) + tip + sonuc, DIR 02, ayni CTR ile muhurlu
  yanit acilir (etiket, CTR esit mi)

telemetri (NetTx, 10 Hz): FLAGS.AUTH, CRC'den sonra 16 B GMAC etiketi (AAD = butun cerceve), nonce DIR 03 + 32 bit sayac
```

### F7: oturum ve posta kutusu

- **Düz yollar kapalı:** HR 2–3 (tohum), 10–12 (sipariş) ve 20–22 (sistem komutu) düz Modbus'tan
  yazılamaz (exception 02). Aynı işler posta kutusunun altı komutuyla gider: `ESTOP` (7F, yalnızca
  kaldırma kimlik ister), `MODE_SET` (40), `CAPS_OVERRIDE` (41), `ORDER_NEW` (10), `SISTEM` (A0:
  kara kutu dökümü, FAULT_INJECT, ROBOT_ARIZA), `FILO_URET` (A1). E-STOP **kurmak** bilerek düz kalır
  (coil 0 = 1, buton): HNG-S-02 gereği güvenliği durdurmak kimlik beklemez.
- **Sıra:** etiket doğrulanmadan çözülen metne göre hiçbir şey yapılmaz. Biçim, etiket ya da sayaç
  tutmazsa FC16 exception 03 döner ve yanıt bloğu değişmez; komut reddi (TIP, DEGER, IZIN) ise
  doğrulanmış yanıttadır.
- **Replay:** istek sayacı son kabul edilenden büyük olmalı (32 bit, oturum başına). Reset yeni
  SESSION_ID, dolayısıyla yeni anahtar demektir: önceki oturumdan yakalanmış bir isteğin etiketi tutmaz
  (`SEC_TAG_FAIL`), aynı oturumdaki tekrar `SEC_REPLAY` olur. Log kaydının argümanı reddedilen isteğin
  CTR'ıdır; toplamlar 2084–2087'de.
- **Nonce tekrar etmez:** üç yön (istek 01, yanıt 02, telemetri 03) aynı anahtarı paylaşır, nonce'taki
  DIR baytı onları ayırır. Yanıt yalnızca doğrulanmış bir isteğin sayacıyla mühürlenir. Telemetri sayacı
  gönderim başarısız olsa da artar.
- **Kart ve PC aynı kuralları uygular:** simülatör, GUI (`PostaKutusu.cs`, .NET `AesGcm` / `HKDF`) ve
  Python (`hangar_guvenli.py`) aynı test vektörleriyle denenir (`test_posta.c`, `PostaTestleri.cs`).

### F7: telemetri GMAC

Telemetri şifrelenmez (Wireshark'ta robot konumları okunur), yalnızca etiketlenir: CRC'den sonra 16
baytlık GMAC etiketi, `FLAGS.AUTH` = 1, 16 robotluk çerçeve 446 bayt. SEQ sayacın alt 16 bitidir, üst
kısmı IN 2091–2092'de. GUI etiketi tutmayan, etiketsiz ya da oturum bilinmeden gelen çerçeveyi
göstermez, ayrı ayrı sayar. Otobüs aynası (5002) ve log (5003) etiketsizdir (doküman yalnızca
telemetriyi ister).

### F7: kripto arka ucu (CRYP) ve ölçüm

STM32H753'ün CRYP birimi register seviyesinde sürülür (`kripto_cryp.c`, HAL yok): GCM'in init, header,
payload ve final evreleri, eksik son blok için `NPBLB`. Bütün beklemeler sınırlıdır, her işlemden sonra
birim kapatılır ve anahtar register'ları sıfırlanır. HKDF ve anahtar yönetimi TF-PSA-Crypto'da kalır.

Açılışta, zamanlayıcıdan önce:

1. **Öz test:** dört vektör (NIST GCM test durumu 2 ve 4, posta yanıtı biçiminde 3 baytlık eksik blok,
   yalnızca AAD'li 30 baytlık GMAC), her biri için şifreleme, çözme ve bozuk etiketin reddi. Vektörler
   Python `cryptography` ile doğrulandı. Hepsi geçerse GCM donanıma geçer (IN 2093 = 1). Biri kalırsa
   yazılımda kalınır ve kalan denetimin numarası IN 2097'ye yazılır. Bu, revizyon Y'de eksik son blokta
   yanlış etiket üreten CRYP hatasına karşı da bir güvencedir; kart rev V (0x2003).
2. **Ölçüm:** iki arka uç üç işte DWT `CYCCNT` ile, her biri 16 deneme. Soğuk denemede L1 veri ve
   komut önbellekleri her denemeden önce boşaltılır (en kötüsü alınır), sıcak denemede en iyisi alınır.
   Kesmesiz ölçülür: bu C'dir, R değil (F8'in WCET bütçesine girer).

| İş | Yazılım soğuk / sıcak | CRYP soğuk / sıcak | Hızlanma (soğuk) |
|---|---|---|---|
| posta çözme 118 B (en uzun istek) | 105,9 / 94,1 µs | 11,2 / 9,5 µs | 9,5× |
| posta şifreleme 3 B (MODE_SET yanıtı) | 46,3 / 35,0 µs | 4,7 / 3,4 µs | 9,8× |
| telemetri GMAC 446 B (16 robot) | 182,6 / 171,9 µs | 15,2 / 13,6 µs | 12,0× |

NUCLEO-H753ZI rev V, 480 MHz, IAR Debug. Donanım arka ucu `HNG_KRIPTO_CRYP` = 0 ile derlemede kapatılabilir
(öz test yine koşar, IN 2096 = 3).

### F7: anahtar yönetimi (dürüst sınırlar)

Doküman bu sınırların raporda açıkça yazılmasını ister:

- **PSK nerede:** 128 bit, `firmware/App/sec/secrets.h` (`.gitignore`, repoda yalnızca
  `secrets.example.h`). Kart derlemesi `secrets.h` olmadan durur. Host derlemesi (CI) herkese açık örnek
  anahtarı alır ve uyarır. GUI ve betikler aynı dosyayı okur (`HANGAR_PSK_DOSYA` ortam değişkeniyle
  başka bir yol verilebilir). Örnek anahtar kullanılıyorsa GUI bunu "örnek anahtar (herkese açık)"
  diye gösterir.
- **Trafikte PSK yok:** her oturumun anahtarı HKDF(PSK, SESSION_ID) ile türetilir. Bir oturum anahtarı
  ele geçse de PSK'ya ve diğer oturumlara ulaşılamaz.
- **Kart RDP Level 0'da:** PSK flash'ta sabit olarak durur. SWD (ST-LINK) bağlanabilen biri flash'ı ve
  RAM'i (oturum anahtarının TF-PSA-Crypto anahtar yuvasındaki ve CRYP için tutulan kopyası) okuyabilir.
  CRYP'in anahtar register'ları her işlemden sonra sıfırlanır, ama RAM'deki kopya oturum boyunca durur.
- **RDP Level 1** debugger bağlıyken flash'a erişimi kapatır (PSK okunamaz). Geri Level 0'a dönmek
  flash'ı siler, anahtar da gider. RAM'deki oturum anahtarını tam korumaz. Geliştirme SWD ile yükleme ve
  Live Watch istediği için bu projede uygulanmadı. Level 2 geri dönüşsüzdür, kullanılmaz.
- **Gerçek çözüm secure element:** STSAFE-A110 ya da ATECC608 gibi bir çip anahtarı kendi içinde
  tutar, dışarı vermez. Bu kartta yok.
- **Tek ortak anahtar:** PSK'ya sahip her istemci her komutu verebilir. Kullanıcı kimliği, yetki
  ayrımı ya da anahtar iptali yok. PSK değişince kart yeniden yüklenir, PC'deki dosya güncellenir.
- **Korunmayanlar (bilerek):** Modbus okumaları (FC01–04), HR 0–1'e (telemetri periyodu, log seviyesi)
  düz yazma, E-STOP kurma, otobüs aynası ve log akışı. Telemetri gizli değildir (HNG-SEC-03). Biçimsiz
  ya da sahte istekler komut yürütmez, ama sayaçları artırır ve log üretir (hız sınırı F2'deki
  policer'dır).

### Firmware (F7)

- `sec/kripto`: PSA sarıcısı (`crypto_gcm_seal` / `crypto_gcm_open`, HKDF, sabit süreli karşılaştırma),
  arka uç seçimi, öz test, ölçüm. `KILIT_KRIPTO` (sıra denetimli mutex, en sonda: JobTable →
  Reservation → Inventory → Crypto). `sec/kripto_cryp`: CRYP sürücüsü, DWT döngü sayacı, önbellek
  boşaltma. `sec/kripto_rng`: TF-PSA-Crypto'nun entropi kaynağı (donanım RNG).
- `sec/oturum`: SESSION_ID, oturum anahtarı, nonce ve AAD, telemetri GMAC. `sec/posta_kutusu`:
  istek doğrulama, replay, komut çözme, yanıt mühürleme, sayaçlar.
- `net/regmap`: korumalı register'lar (`korumali()`), 2000–2071, 2080–2095, 2096–2127 blokları.
  `net/modbus_pdu`: HR 1000'e FC16 → posta kutusu. `net/net_tx`: telemetri etiketi.
- `hng_kripto_config.h`: TF-PSA-Crypto'da yalnızca AES, GCM, SHA-256 ve HMAC açık (HKDF `kripto.c`'de,
  RFC 5869: PSA'nın kendisi girdileri `calloc` ile kopyalar). Anahtar yuvaları statik, entropi dışarıdan
  (`kripto_rng.c`); kütüphanenin `calloc`'u hiç bellek vermez ve sayar (sıfır kalmalı, testler denetler).
- Debug: 142.369 bayt kod, 296.608 bayt RW.

### PC simülatörü (F7)

Simülatör firmware'in `sec/` kodunu derler: aynı posta kutusu, düz yol kuralları ve telemetri GMAC.
Simülatörde CRYP yoktur: GCM yazılımda, IN 2096 = 0 (YOK), ölçüm bloğu boş. `secrets.h` yoksa örnek
anahtarla derlenir (CMake uyarır); GUI de aynı dosyaya düşer.

```powershell
python tools\modbus_test.py --ip 127.0.0.1 --port 1502
```

```powershell
python tools\guvenlik_deneyi.py kurcala --sim --her 5
```

`kurcala` (deney 12, ortadaki adam): simülatörü kendisi başlatır, telemetriyi alıp GUI'ye (127.0.0.1:5001)
iletir, her N. çerçevede bir robotun x konumunu değiştirip CRC'yi yeniler. CRC tutar, GMAC tutmaz: GUI
çerçeveyi göstermez ve "GMAC hatası"nı sayar. Kartla yapılamaz: GUI yalnızca 192.168.10.2'den gelen
telemetriyi kabul eder, Windows da sahte kaynak adresli UDP göndermez.

### Wireshark (F7 eklemeleri)

`hangar.lua` telemetride `FLAGS.AUTH` ve 16 baytlık etiketi gösterir. Yeni `hangar_posta` katmanı Modbus
TCP'nin üstünde çalışır: HR 1000'e giden FC16 isteğini ve IN 2000 yanıtını VER / yön / CTR / şifreli metin /
etiket olarak çözer. Aynı istek ikinci kez görülürse `[TEKRAR]` ve bir güvenlik uyarısı ekler, ilk
görüldüğü çerçeveyi söyler (deney 11). `SEC_TAG_FAIL` / `SEC_REPLAY` kayıtları reddedilen isteğin CTR'ıyla
açıklanır. Filtre örnekleri: `hangar_posta.tekrar`, `modbus.exception_code == 3`,
`hangar.log.event == 0x0041`. `test_dissector.py` **85/85**.

- Simülatörü izlerken: `-o mbtcp.tcp.port:1502` (Modbus TCP 1502'de).
- `C:\Program Files\Wireshark\plugins\` altında eski bir `hangar.lua` kopyası varsa yenisiyle
  değiştirin: aynı adlı iki protokol yüklenemez.

### GUI (F7 eklemeleri)

- Bütün kritik komutlar (Siparişler, Mod ve güvenlik, Fault ve kara kutu, Arıza devri sekmeleri) posta
  kutusundan gider. Önce son sayaç okunur, istek mühürlenir, yanıt doğrulanır. Etiket ya da replay reddi
  bir açıklamayla gösterilir ("etiket doğrulanamadı: PSK karttakiyle aynı mı?").
- **Güvenlik (F7)** sekmesi:
  - **Güvenli oturum:** SESSION_ID, `SECURE_SESSION_READY`, kripto arka ucu, CRYP öz testi
    ("geçti (rev 0x2003)" / KALDI / kapalı / "CRYP yok (simülatör)"), PSK kaynağı.
  - **Posta kutusu:** son kabul edilen sayaç, kabul / etiket / replay / biçim sayaçları, son sonuç ve
    komut.
  - **Telemetri GMAC:** doğrulanıp gösterilen, GMAC hatası, etiketsiz ve oturum beklenirken gelen
    çerçeveler, karttaki telemetri sayacı.
  - **Kripto arka uçları:** açılış ölçümü tablosu (µs, hızlanma).
- Okuma planı: 1 Hz'de FC04 2080–2095. FC04 2096–2127 ise SESSION_ID başına bir kez okunur (açılışta
  dolar).

### Host testleri (F7 eklemeleri)

| Dosya | Test | Ne denetler |
|---|---|---|
| `test_kripto.c` (yeni) | 11 | NIST GCM şifreleme / çözme, etiket / şifreli metin / AAD / nonce'ta tek bit değişince red, gidiş-dönüş, geçersiz çağrılar, anahtar değişimi, HKDF (RFC 5869 vektörleri), sabit süreli karşılaştırma, öz test (PC'de "denenmedi"), öz testin anahtarı silmesi, ölçüm bloğu kodlaması |
| `test_posta.c` (yeni) | 11 | SESSION_ID → anahtar / nonce, Python'un mühürlediği istek ve yanıtı (bayt bayt aynı), replay, kurcalama, biçim ve oturum yok, altı komut ve sonuçları, azami boy (140 B), düz yolların kapalı olması, telemetri GMAC ve imzalı çerçeve, sayaç bloğunun kodlanması |
| `test_modbus.c` (+1) | 17 | FC16 ile HR 1000 → posta kutusu, exception 03, yanıt bloğu |

Toplam **25 dosya, 232 test**, hepsi geçiyor. NUnit **117 geçti, 7 atlandı** (F7: HKDF / nonce / AAD
biçimi, kartla ortak istek ve yanıt vektörü, kurcalanan / yanlış yönlü çerçeve, PSK dosyası okuma,
telemetri GMAC, sayaç ve ölçüm bloklarının çözümü, okuma planı, simülatöre karşı replay ve kurcalama).
`tools/modbus_test.py` F7 denetimlerini de yapar: düz yollar, altı komut, replay, kurcalama, CRYP
durumu ve ölçüm (simülatörde **104/104**).

### Kart testi (F7)

1. `firmware/App/sec/secrets.example.h`'yi `secrets.h` adıyla kopyalayın, `HNG_PSK`'yi rastgele 16
   baytla değiştirin (komut dosyanın başında). **Derle ve yükle (Debug)**.
2. `python -m pip install cryptography` (betikler için, bir kez).
3. `python tools\modbus_test.py`: düz yolların kapalı olması (exception 02), posta kutusu komutları,
   replay ve kurcalama, CRYP öz testi ve ölçüm bloğu.
4. `python tools\telemetri_test.py`: her telemetri çerçevesinin GMAC'i tutmalı.
5. Deney 11 ve HNG-SEC-02: `python tools\guvenlik_deneyi.py replay --kaydet yakalanan.json`, kartı
   resetleyin, `python tools\guvenlik_deneyi.py oynat yakalanan.json`. Wireshark'ta
   `hangar_posta.tekrar` ve `modbus.exception_code == 3`.
6. `python tools\guvenlik_deneyi.py olcum`: öz test sonucu ve ölçüm tablosu.
7. GUI'de **Güvenlik (F7)** sekmesi: CRYP öz testi "geçti", arka uç "donanım (CRYP)", GMAC hatası 0.

### Kartta alınan sonuçlar (F7, 15.12.2026)

Debug derlemesi, CRYP etkin (öz test geçti, rev V 0x2003, 480 MHz).

| Deney | Sonuç |
|---|---|
| `modbus_test.py` | **107/107** |
| `telemetri_test.py` | **26/26**: her çerçevenin GMAC'i tuttu |
| Deney 11 `replay` | **7/7**: ilki kabul, tekrarı exception 03, REPLAY +1, kabul ve son sayaç değişmedi, log akışında `SEC_REPLAY` ve isteğin CTR'ı |
| HNG-SEC-02 `oynat` (reset sonrası) | **5/5**: SESSION_ID değişti, exception 03, ETİKET +1, `SEC_TAG_FAIL` |
| Deney 12 `kurcala` (simülatör) | 601 çerçevenin 120'si kurcalandı; 120'sinin de etiketi tutmadı, kalan 481'ininki tuttu; GUI hiçbir kurcalanmış konumu göstermedi |
| GUI | Güvenlik sekmesinde öz test "geçti (rev 0x2003)", arka uç "donanım (CRYP)", ölçüm tablosu kartla aynı |

## Hız ve akıcılık (F8 öncesi, 15.12.2026)

Gözlem: robotlar ağır ve kararsız görünüyordu, harita robotları ~10 cm'lik sıçramalarla
gösteriyordu; CPU yükü ise %2,5'ti. Ölçüm (PC'de, tam dünya, 50 sipariş, 3 tohum) kararların
yavaş olmadığını gösterdi: karar mikrosaniyeler sürer, işin atanmasından robotun harekete
geçmesine ortalama 0,2–0,3 s geçer. Robotun süresi hareket modelinde gidiyordu: robot her
parçanın (en çok 3 hücrelik düz yol) sonunda tam durup 0 hızdan yeniden hızlanıyordu.

### Yapılanlar

| Değişiklik | Önce | Sonra | Dokümandan sapma |
|---|---|---|---|
| Robot adımı (`KIN_ADIM_MS`) | 50 ms (20 Hz), adımda 10 cm | **2 ms (500 Hz)**, 2 m/s'de adımda 4 mm | Evet: doküman 50 ms der |
| Telemetri (`TELEM_PERIOD_MS`) | 100 ms (10 Hz), aralık 50–1000 | **2 ms (500 Hz)**, aralık 2–1000; 16 robotta 446 B × 500 ≈ 223 kB/s | Evet: HNG-F-02 10 Hz der |
| Düz yolda gidiş | her parça sonunda tam duruş | **duraksız:** robot fren yolu bitmeden önündeki hücreyi ayırır, parçayı uzatır, hız kesmez | Hayır: "girmeden önce ayır" kuralı korunur |
| GUI haritası | 10 Hz, her karede bütün harita | **~60 Hz** (ekran), duvar / hücre katmanı bitmapte, UDP alım tamponu 1 MB | — |

Değişmeyenler (doküman ve kullanıcı kararı): tiplerin v_max'ı, a_max 1000 mm/s² (hızlanma ve
frenleme; ayrı fren ivmesi eklenmedi), 2 s'de yeniden planlama, Dispatcher 50 ms turu,
heartbeat 100 ms, watchdog zaman aşımları.

**Duraksız düz gidiş ve güvenlik** (`davranis.c` `parca_uzat`, `kinematik.c` `kin_parca_uzat`,
`kin_uzatma_esigi_um`): parça sürerken kalan yol, robotun o anki hızından (+2 adım) a_max ile
durabileceği yola inince yoldaki sonraki hücre aynı doğrultudaysa ayrılmaya çalışılır. Alınırsa
parçanın sonu o hücrenin merkezine taşınır (katedilen yol ve hız korunur); alınamazsa robot
ayrılmış son hücrenin merkezinde a_max ile durur. Böylece robot **her an elindeki hücrelerde
durabilir**, ayrılmamış hücreye hiç girmez; önündeki hücre doluysa (başka robot) ya da MOVE kaldırılırsa
(F5: mod, CAPS_OVERRIDE, E-STOP dışında a_max ile) fren yolu içinde durur. Simülasyonda insan yok;
gerçek sistemde bir insanın girdiği alan da ancak bu yollardan biriyle (hücreyi kapatma, mod) robota
bildirilirse bu güvence geçerli olur. 2,5 m/s'de fren yolu ~3,1 m: robot önünden en çok ~2 hücre tutar.
Rampa hücresine yuva (DockSem) alınmadan uzatılmaz. Dönüşlerde robot hâlâ tam durur (köşe hızı yok).
F8'de hücre ayırma kalktı (robotlar birbirinin üzerinden geçer); parça uzatma ve ivme sınırı aynen
kaldı, yalnızca "önündeki hücre doluysa durur" güvencesi artık yok.

Kartta 2 ms'ye bağlı olanlar: robot görevleri 1 ms tick'te yarısı tek, yarısı çift tick'te uyanır;
heartbeat 50 adımda, POS log kaydı 500 adımda bir (`pos_sayac` uint8_t'den uint16_t'ye); yığın ölçümü
saniyede bir. PC'deki dünya (`dunya_host.c`) robotları her 2 ms'de, Dispatcher'ı kartta olduğu gibi
50 ms'de bir çalıştırır.

### Sonuçlar

PC, tam dünya (`davranis` + Dispatcher + rezervasyon), 50 sipariş, sipariş arası 2 s, en çok 12 aktif:

| Tohum | 50 ms, parça sonunda duruş | 2 ms + duraksız düz gidiş |
|---|---|---|
| 7 | 49,0 dk, yolda 4154 duruş | **46,0 dk**, 3316 duruş (1946 uzatma) |
| 73 (16 robot) | 46,5 dk, 4751 duruş | **45,3 dk**, 3905 duruş (2097 uzatma) |
| 12345 (15 robot) | 81,2 dk, 5161 duruş | **70,1 dk**, 3769 duruş (2567 uzatma) |

Robot zamanının dağılımı (sonra): tam hızda seyir %21–30, hızlanma / yavaşlama %21–31,
rezervasyon beklemesi %12–30, boşta ama bekleyen iş başka bir tip istiyor %16–24, boşta ve
yapabileceği iş bekliyor ~%0, işlem (al / bırak / denetim) < %1.

Kart (15.12.2026, Debug, tohum 73, 16 robot, 10–11 aktif iş):

| Ölçüm | Önce | Sonra |
|---|---|---|
| CPU yükü (IN 8, 150 s) | %2,5 | **ort %14,8, en çok %15,3** (F8 sınırı %60) |
| Telemetri (`telemetri_test.py`, 28/28) | 10 Hz | **499,98 Hz**, aralık 1,4–2,6 ms, sapma 0,1 ms, SEQ kaybı 0, GMAC hepsinde tuttu |
| Robot adımı (`g_robot_sayac`) | 20 / s | **500 / s**, 16 robotta periyot kaçırma (`gecikme`) **0** |
| Robot yığını en az boş | — | 242 / 384 kelime (%63; F8 sınırı %25) |
| En az boş ağ tamponu (IN 13) | — | 15 |

PC'de: host 25/25, NUnit 117 + 7 atlanan (500 Hz UDP testi 5 kez üst üste kayıpsız), simülatöre karşı
`modbus_test.py` 111/111, `telemetri_test.py` 32/32 (497,5 Hz), `siparis_test.py --hiz 20` 11/11
(50/50 teslim), IAR Debug / Release 0 hata / 0 uyarı.

**Kalanlar (F8'de bakılacak):** dönüşlerde tam duruş; rezervasyon beklemesi; işlerin birikmesi
(iş oluşmasından atanmaya ortalama 10–22 s, en kötü 5–14 dk) büyük ölçüde filo bileşiminden:
boşta robotlar var ama bekleyen işi yapabilecek tipte değiller. SystemView ile görev zamanlaması ve
WCET / RTA 2 ms periyoda göre yapılacak.

## Üç giriş kapısı, kapı başına 30 ürün (15.12.2026)

Kullanıcı isteği: "3 tane giriş kapısı olsun, giriş kapılarında sınır 30 olsun". Kararlar: üç kapı da
A'nın sol duvarında; sınır **kapı başına** 30.

| Konu | Önce | Şimdi |
|---|---|---|
| GİRİŞ kapısı | 1: (−1, 5) | **3:** G1 (−1, 2), G2 (−1, 5), G3 (−1, 8); `harita_giris(i)`, `harita_giris_indeksi(d)` |
| Kapıda bekleyebilen ürün | 4 (`ENV_GIRIS_KAPASITE`) | **kapı başına 30**, toplam 90 |
| Yeni ürün hangi kapıya | tek kapı | **en boş kapıya** (eşitlikte G1); üçü de doluysa ürün gelmez (komut sonucu DOLU) |
| Ürün yuvası (`ENV_URUN_AZAMI`) | 32 | **100** (Modbus IN 800–1199, 4 × 100 okuma) |
| Otomatik girişte bir çeşitten kapılarda en fazla | 2 | 15 (90 yer / 6 çeşit) |
| Kapı doluyor önceliği | tek kapı ≥ 3 ürün | her kapı ayrı: ≥ 29 ürünlü kapının YERLEŞTİR işleri sipariş işi kadar öncelikli |
| Rafa yerleştirme | kapıya en yakın boş raf | ürünün **kendi kapısına** en yakın boş raf |
| YANGIN tahliyesi | tek kapı | robota **en yakın** kapı |

**Sınırın pratikteki anlamı.** 100 ürün yuvası, 100 raf ile aynıdır; açılıştaki 16 ürün de bu yuvalardan
yer. Bu yüzden normal işleyişte kapılarda aynı anda en çok ~84 ürün olabilir ve en-boş-kapı kuralı
onları dengeli dağıttığı için (28 / 28 / 28) 30 sınırı ancak raftaki ürünler sevk edilip yuvalar
boşalınca dolabilir. Sınır yine de her eklemede denetlenir; `test_envanter.c` başlangıç ürünlerini
iadeye gönderip üç kapıyı 30'ar doldurur, 91. ürünün reddedildiğini ve boşalan kapının yeniden ürün
aldığını gösterir.

**Bellek.** Ürün tablosunun üç kopyası (envanter, Dispatcher, ModbusSrv) 3 × 1,8 KB; DTCM'de boş yer
~7,7 KB'tan ~3,6 KB'a indi. Modbus görüntüsü 544 B büyüdü. GUI 2 Hz'de ürün tablosunu 2 yerine 4
istekte okur (toplam ~43–49 istek/s; kartın sınırı 100/s).

**Sonuçlar.** Host 25/25 (yeni `test_uc_kapi_kapi_basina_otuz`), NUnit 117 + 7 atlanan, IAR Debug /
Release 0 hata / 0 uyarı. Simülatör: `modbus_test.py` 111/111, `siparis_test.py --hiz 20` 11/11
(50/50 teslim); E-STOP altında 110 ürün komutundan 84'ü kabul, kapılar 28 / 28 / 28, kalan 26 DOLU,
envanter tutarlı. Kart: `modbus_test.py --hiz` 111/111; aynı deneme 80 komut + 3 otomatik ürün,
kapılar 28 / 28 / 27, envanter tutarlı; CPU 60 s ortalama %17,1 (en çok %17,7).

## F8: Zamanlama analizi (WCET ve RTA)

Doküman (s. 26–27 ve WCS bölümü): ölçüme dayalı WCET + %20 pay, sabit öncelikli RTA, 30 dakikalık en
kötü durum koşusu (WCS). Bu bölüm ölçüm altyapısını, robot kontrolü ile yol planlamanın ayrılmasını,
hareket modelini ve kabul koşusunun sonuçlarını anlatır (bkz. "Kabul koşusu: 30 dakikalık WCS").

### Ölçüm (firmware)

- `App/diag/wcet_cekirdek.c` (donanımdan bağımsız, host'ta test edilir) ve `wcet.c` (DWT CYCCNT,
  FreeRTOS kancaları). Her görev `wcet_kaydet(h, slot)` ile kaydedilir; slot numarası görevin
  `uxTaskNumber`'ında durur (`configUSE_TRACE_FACILITY`).
- `FreeRTOSConfig.h` kancaları: `traceTASK_SWITCHED_IN/OUT` C'yi biriktirir (görev değişiminde durur),
  `traceMOVED_TASK_TO_READY_STATE` işin serbest bırakılma anını kaydeder. **C** = görevin kendi
  çalıştığı süre, **R** = hazır olmasından işin bitişine.
- İş sınırları: her görevin bloke çağrısından hemen önce `WCET_IS_BITIR`, hemen sonra `WCET_IS_BASLA`
  (robotlarda her mesaj ya da 2 ms adım bir iştir). Kütüphane görevleri (EMAC, IP-task, Tmr Svc)
  koda dokunulmadan "otomatik" ölçülür: iş, hazır olmasından bloke olmasına kadardır.
- C > dokümandaki bütçe: `BUDGET_OVERRUN` log olayı (görev öldürülmez; aynı görevin 1., 2., 4., 8. ...
  olayı yazılır). R > D: deadline kaçırma sayacı.
- Yığınlar: Monitor her 1 s turunda 4 görevin `uxTaskGetStackHighWaterMark`'ını okur (27 görev 7 s'de;
  hepsi birden okununca Monitor'un 300 µs bütçesi aşılıyordu).
- Sonuç Modbus'ta **IN 1700–1819** (`TIMING_TABLE`, ICD); sistem komutu 7 `ZAMANLAMA_SIFIRLA` (posta
  kutusundan) tabloyu sıfırlar.
- **Soğuk önbellek:** IAR'da yeni **WCET** yapılandırması (Debug + `HNG_WCET_SOGUK=1`, çıktı
  `EWARM/WCET/`). Her iş başında `SCB_InvalidateICache` + `SCB_CleanInvalidateDCache`; boşaltma C'ye
  sayılır (dışarıda kalırsa hiçbir görevin C'sinde görünmeyen yük olur, RTA tutmaz). Debug tabanlıdır:
  `FAULT_INJECT` / `ROBOT_ARIZA` açık, optimizasyon düşük (kötümser taraf).
- DTCM'de ~1 KB yer aldı (boş ~2,1 KB).

### Araçlar

| Araç | Ne yapar |
|---|---|
| `tools/rta.py --dokuman` | Doküman tablosunu yeniden üretir: R = 77 … 3334 µs, U = %30,5, kırılma çarpanı 3,39 ≈ 3,4 (en dar görev Logger). Kendi kendini denetler |
| `tools/rta.py --kart IP [--rapor X.md]` | Tabloyu okur; C_bütçe = ⌈1,2 × C_ölçülen⌉ + 3 µs bağlam değişimi ile RTA; robotlar tek grup (16 × C, T = D = 2 ms). Denetler: kaçırma 0, R_ölçülen ≤ R_RTA ≤ D, CPU ≤ %60, yığın payı ≥ %25, ≥ 10⁵ iş |
| `tools/rta.py --kart IP --sifirla` | Tabloyu sıfırlar |
| `tools/flood.py` | 1000 paket/s UDP seli (varsayılan kapalı port 5009) |
| `tools/wcs.py` | WCS koşusu: tabloyu sıfırlar; 100 Modbus istek/s (azami boy okumalar + saniyede 10 posta kutusu komutu), UDP seli, LOG DEBUG + log akışı, sipariş yükü, her 2 dk E-STOP + kaldırırken 2 robota arıza, istenen dakikada fiziksel buton çağrısı (her basış ekrana yazılır, 20 sayılır); sonda `rta.py` raporu (`build/wcs_rapor.md`). E-STOP kalkmazsa 1,5 s'de bir yeniden dener; kova reddini (06) sayar, çökmez. Konsolda QuickEdit'i koşu boyunca kapatır; PC 2 s'den uzun durursa yazar ve koşuyu geçersiz sayar, kaçan istekleri telafi etmeye çalışmaz |

GUI'de yeni **Zamanlama (F8)** sekmesi tabloyu gösterir (bütçe aşımı turuncu, R > D ve yığın payı
< %25 kırmızı) ve "Tabloyu sıfırla" düğmesi vardır. Log sekmesinde `BUDGET_OVERRUN` açıklanır.

### Testler

Host 27/27 (yeni `test_wcet.c`: C ve R ayrımı, araya giren görev, otomatik görev, bütçe aşımı ve
kaçırma, robot satırı, sıfırlama, sayaç taşması, tablo kodlaması; yeni `test_plan_is.c`: iş
aşamaları, çerçeve sınırı b, döngüsel adalet, bayat sonucun atılması; `test_regmap` ve `test_posta`
genişletildi), NUnit 118 + 7 atlanan, IAR Debug / Release / WCET 0 hata / 0 uyarı.

### Robot kontrolü ile yol planlamanın ayrılması

İlk kart ölçümlerinde (aşağıda) robotun en kötü adımı 400–700 µs'ydi: BFS yol aramaları kontrol
adımının içindeydi (bir adımda 8'e kadar arama) ve E-STOP kalkınca 16 robot aynı anda yeniden
planlıyordu. Çözüm, kontrol ile planlamayı ayırmak:

- **Robot (öncelik 10, 2 ms):** BFS yapmaz. Yol gerektiğinde kendi yuvasına istek bırakır, sonuç
  gelene kadar hücre merkezinde durur (yol isteği yalnızca robot dururken doğar).
- **Planlayıcı (`App/fleet/planlayici.c`, öncelik 8):** `xTaskDelayUntil` ile 2 ms'de bir uyanan
  periyodik görev; iş olmasa da uyanır, RTA'da sıradan bir periyodik görevdir. Her çerçevede yuvaları
  kaldığı yerden döngüsel tarar, **en çok b = 4 arama** yapar; sığmayan iş bir sonraki çerçevede
  kaldığı aşamadan sürer. Kuyruk ve bekleme yok (0 tick).
- **Yuva (`App/fleet/plan_is.h`):** robot başına bir tane, tek yazan / tek okuyan; durum baytı
  BOŞ → İSTEK (robot) → HAZIR (planlayıcı) → BOŞ (robot), her geçişten önce `__DMB()`. Yol tamponu
  çifttir: planlayıcı robotun kullanmadığı tampona yazar, robot sonucu alınca tamponunu değiştirir
  (kopya yok). Her isteğin sıra numarası vardır; arada program değiştiyse (iptal, arıza, mod) gelen
  sonuç atılır ve **bayat** sayılır.
- **Tek aramayla yanaşma:** `yol_agac` tam BFS ağacını kurar, `yol_cikar` yolu ağaçtan çıkarır;
  yanaşma hedefi 4 arama yerine 1 aramayla seçilir. Bir planlama işi en çok 2 arama.
- **Sınır, derlemede denetlenir:** en uzun bekleme W ≤ φ + (⌈U / b⌉ − 1) × T, φ ≤ T. En kötüsü 16
  robotun hepsinin 2 aramalık iş istemesi: U = 32, W ≤ 2 + 7 × 2 = **16 ms** (`_Static_assert`, sınır
  dokümandaki eski robot periyodu 50 ms). b, kartta ölçülen tek arama en kötüsüne göre seçildi
  (125 µs, soğuk önbellek): 4 × 125 = 500 µs = T'nin %25'i (kural: ≤ %30).
- **Sayaçlar (sessiz kayıp yok):** planlanan, en uzun bekleme (µs), en büyük birikme, bayat, yolsuz,
  geç (W sınırı aşıldı); Modbus zamanlama tablosunda (IN 1700–1819), `rta.py` raporunda görünür.

**Öncelikler deadline-monotonic** sıraya dizildi (gerekçe ve tablo: "Görevler ve kesmeler"):
dokümandaki tablo robotu 50 ms periyotla 4'e koyuyordu; 2 ms'lik robot daha uzun D'li TmrSvc,
Modbus, BusRouter, NetTx ve Dispatcher'ın altında kalıyordu.

**Bellek yerleşimi:**

- Robot kontrol yolu ve planlayıcı kodu (`robot_gorevi`, `davranis`, `kinematik`, `rezervasyon`,
  `harita`, `yol`, `plan_is`, `planlayici`) **ITCM**'den çalışır: ICF'te `KONTROL_KODU` bloğu,
  açılışta flash'tan kopyalanır (WCET derlemesinde 0x505E bayt, ~20 KB / 64 KB). ITCM önbellek
  dışıdır, WCET derlemesindeki I-cache boşaltmasından etkilenmez.
- Robot bağlamları ve planlayıcı yuvaları **DTCM**'de (`.dtcm_ram`; BFS çalışma alanı robottan
  planlayıcıya geçince robot bağlamları küçüldü). DTCM'de ~5,4 KB boş kalır.
- Düşük öncelikli servislerin yığınları ve tamponları (Logger, Monitor, Dispatcher, ModbusSrv,
  UDP echo) **AXI SRAM**'e taşındı (`.axi_bss`, açılışta sıfırlanır).

### Hareket modeli: robotlar birbirinin üzerinden geçer

Kullanıcı kararı: "robotlar birbirinin üzerinden geçebilsin çünkü biz burada robotların nasıl
davranması gerektiğinden çok gömülü bir sistemde rtos ile uğraşmaktayız". Tek hücre genişliğindeki
koridorlarda üç robot sıkışınca çıkış, doğru geri çekilme sırasının denk gelmesine kalıyordu; ürün
gecikmesini bu belirliyordu.

- **Kaldırılanlar:** yol boyunca hücre ayırma (`rez_yol_al`), "kimi bekliyorum" kayıtları ve bekleme
  zinciri, 2 s'de yeniden planlama, tıkanma çözümü (çevre yol, geri çekilme, rastgele mola), arızalı
  robotun kalıcı engel sayılması. Planlayıcı işi en çok **2 arama** (yanaşma + yol; önce 5), işin
  aşamaları HEDEF → YOL. En kötü plan beklemesi ⌈16 × 2 / 4⌉ × 2 ms = **16 ms** (önce 40 ms; derlemede
  `_Static_assert`). `plan_calisma_t` 384 bayt küçüldü.
- **Kalanlar:** rezervasyon tablosu yalnızca durulan yerleri tutar (park ve şarj hücresi: iki boş
  robot aynı yeri seçmez; drone kalkış / inişte iki katmanda kendi hücresi). Rampa yuvası (DockSem) ve
  şarj (ChargeSem) semaforları aynen: yuvası olmayan robot rampa önünde bekler. Kilit sırası, mutex'ler,
  ivme sınırı ve duraksız düz gidiş değişmedi. Modbus 638 (rezervasyon engellenen) artık başka robotun
  ayırdığı park / şarj yerini alamayan denemeleri sayar.
- **Testler:** çarpışma denetimleri (`test_senaryo`, `test_devir`) kaldırıldı; `test_rezervasyon` 6
  test; `test_plan_is` 2 aramalık işle; `test_davranis`'taki senkron planlayıcı izi yeni davranışın izi
  (tohum 73: 0x8F61A592, 286 arama; tohum 1: 0x3C17E210, 302 arama).

PC trafik ölçümü (tam dünya, 16 robot, 20 dk, sürekli 12 açık sipariş, arıza yok; "yolda duran":
GIT işinde, plan beklemeden, hücre merkezinde durup ilerleyemeyen robot-saniye):

| Tohum | Teslim (önce → sonra) | Biten iş | Yolda duran robot-s | ≥ 10 s duruş | En uzun duruş |
|---|---|---|---|---|---|
| 73 | 19 → **31** | 196 → 261 | 1439 → **2** | 37 → 0 | 48,5 s → 4 ms |
| 1 | 20 → **28** | 238 → 279 | 714 → **8** | 9 → 0 | 14,8 s → 6,5 s (rampa yuvası) |
| 7 | 24 → **31** | 192 → 243 | 917 → **2** | 11 → 0 | 17,9 s → 4 ms |
| 2 / 3 / 4 / 5 | 21 / 16 / 22 / 17 → **27 / 22 / 25 / 25** | | | | |

En uzun PENDING süresi (işin atanmayı beklemesi) iki sürümde aynı ölçekte (ör. tohum 3'te ikisi de
1194 s): stok ve uygun tipte robot beklemesinden gelir, hareketten değil. Alarm sayısı teslimatla
birlikte artar.

### Geliştirme sırasındaki ilk kart ölçümleri (WCET derlemesi, kabul değil)

- Yüksüz, 40 s: kaçırma yok; Robot C_max ~400–700 µs (bütçe 40), R_max ~1,9 ms (D 2 ms); Monitor
  yığın taraması dağıtılınca 348 → ~105 µs. CPU %30–32 (soğuk önbellek; Debug sıcakta %17).
- `wcs.py --sure 90` (100 istek/s, 1000 paket/s, 2 E-STOP + 4 arıza): CPU en çok %40; **Robot 13
  deadline kaçırma** (R_max 2,8 ms), Dispatcher C_max 680 µs (bütçe 400), ModbusSrv R_ölçülen 873 µs >
  R_RTA 539 µs (sel paketleri 1 ms'de bir değil, kümeler hâlinde geliyor). Robot grubunun bütçe modeli
  U'yu %600'ün üstüne çıkarıyor: her robot işinin en kötü (yol planlamalı) süreyle her 2 ms'de
  geldiğini varsayan model geçemez. Bunlar F8 tartışmasının konusu.
- Planlayıcı ayrımı, deadline-monotonic öncelikler ve ITCM / DTCM yerleşiminden sonra
  `wcs.py --sure 300 --ariza-aralik 30 --buton-dk 0`: kaçırma 0, CPU en çok %38,1, Robot C_max 59 µs,
  en uzun plan beklemesi 1,5 ms.

### Kabul koşusu: 30 dakikalık WCS (16.12.2026)

WCET derlemesi (soğuk önbellek), 15 robot, `python tools/wcs.py` (varsayılanlar): 1800 s, ~100 Modbus
istek/s (saniyede 10'u posta kutusu komutu), 1000 paket/s UDP seli, LOG DEBUG, her 120 s E-STOP +
kaldırırken 2 robota arıza, 10. dakikada fiziksel E-STOP butonu. Rapor: `build/wcs_rapor.md`.

**Yük:** 180017 Modbus isteği (poliçe reddi 0, posta reddi 0, exception 0), 15827 sipariş komutu
(en çok 10 PENDING iş), 1.799.987 sel paketi, **38 E-STOP** (24'ü butondan), **28 arıza
enjeksiyonu**, PC duraklaması 0, kart yeniden başlamadı.

| Görev | C_ölç | C_bütçe | C_dok | R_ölç | R_RTA | D | İş | Kaçırma | Bütçe aşımı | Yığın payı |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Safety | 22 | 27 | 60 | 25 | 44 | 2000 | 36501 | 0 | 0 | %70 |
| EMAC | 33 | 40 | 60 | 53 | 87 | 1000 | 3420487 | 0 | 0 | %92 |
| IP-task | 87 | 105 | 60 | 162 | 195 | 1000 | 3558764 | 0 | 661 | %76 |
| TmrSvc | 13 | 16 | 10 | 442 | 79662 | 5000 | 18048 | 0 | 24 | %89 |
| ModbusSrv | 285 | 342 | 250 | 1472 | 168560 | 10000 | 180008 | 0 | 14002 | %79 |
| BusRouter | 66 | 80 | 50 | 1587 | 175219 | 10000 | 298186 | 0 | 38 | %77 |
| NetTx | 135 | 162 | 700 | 1255 | 21759 | 2000 | 900015 | 0 | 0 | %84 |
| Dispatcher | 755 | 906 | 400 | 3913 | 293540 | 20000 | 51828 | 0 | 34590 | %79 |
| Robot | 142 | 171 | 40 | 949 | 3468 | 2000 | 15158551 | 0 | 229 | %67 |
| WdgMgr | 27 | 33 | 20 | 3932 | 1815212 | 100000 | 18000 | 0 | 17 | %76 |
| Logger | 132 | 159 | 500 | 825 | 1039173 | 100000 | 18000 | 0 | 0 | %83 |
| Monitor | 125 | 150 | 300 | 921 | 17150903 | 1000000 | 1800 | 0 | 0 | %84 |
| Planlayıcı | 166 | 200 | 600 | 1305 | 23110 | 2000 | 900015 | 0 | 0 | %68 |

Süreler µs. Planlayıcı: 558 iş planlandı, en uzun bekleme **1709 µs** (sınır 16 ms), aynı anda en
çok 2 istek, bayat / yolsuz / geç 0; tek arama en kötü 133 µs, bir işte en çok 2 arama.

**Dokümandaki kabul ölçütleri:**

| Ölçüt | Sonuç | |
|---|---|---|
| Deadline kaçırma 0 | 24.560.203 işte 0 | geçti |
| R_ölç ≤ D | her görevde; en dar oranlar Planlayıcı 1305 / 2000, NetTx 1255 / 2000, Robot 949 / 2000 µs | geçti |
| R_ölç ≤ R_RTA | her görevde | geçti |
| R_RTA ≤ D | 10 görevde aşıyor; bütçe modeli U = %201,4 | **kaldı (analiz)** |
| CPU ≤ %60 (HNG-T-02) | ölçülen en çok **%37,2** | geçti (test) |
| Yığın payı ≥ %25 | en az %67 (Robot) | geçti |
| IWDG reset 0 | kart yeniden başlamadı | geçti |
| ≥ 10⁵ iş | 24,5 milyon | geçti |

**Wireshark ile bağımsız denetim.** Koşu boyunca PC'nin Ethernet arayüzünde alınan kayıt (1859 s,
3,58 milyon paket) wcs.py'nin sayaçlarından ayrı çözüldü: 180017 Modbus isteğinin hepsine yanıt
geldi (yanıtsız 0, exception 0); yanıt süresi medyan **0,63 ms**, p99 1,06 ms, p99,9 1,40 ms, en
kötü **2,57 ms**. Tek TCP bağlantısı, hiç RST yok. Kayıtta 1.799.987 sel paketi var: wcs.py'nin
saydığıyla aynı. Kayıt dosyası repoya konmadı.

**Sonuç: ölçüm geçti, dokümanın analiz modeli geçmedi.** HNG-T-02 "analiz + test" ister; test tarafı
(ölçülen CPU %37, sıfır kaçırma) tuttu, analiz tarafı dokümanın yöntemiyle tutmadı. Nedeni yazılımın
çalışma anı değil, modelin varsayımları ile F8'de bilerek kısaltılan periyotların birleşimi:

- **Periyotlar 25 kat kısaldı.** Dokümanın modeli robotu 50 ms, telemetriyi 10 Hz varsayar; robot
  artık 2 ms'de bir adım atar, telemetri 500 Hz'dir ve 2 ms'lik planlayıcı eklendi.
- **Robot grubu 16 × C_max, her 2 ms.** Model, 16 robotun her birinin her 2 ms'de en kötü süreyi aynı
  anda harcadığını varsayar: 16 × (171 + 3) / 2000 = **%139,2**; U'nun geri kalanı %62,2. Gerçekte
  15,2 milyon robot işinin yalnızca 229'u (yüz binde 1,5) 40 µs bütçesini aştı.
- **Her iş soğuk önbellekle ölçüldü** (WCET derlemesi) ve bu en kötü değer her periyoda yazılır.

Doküman da ölçüme dayalı WCET'in kesin üst sınır değil, güçlü bir tahmin olduğunu söyler. Modeli
ölçümle inceltmek (robot grubunun 2 ms penceredeki gerçek talebi, Dispatcher turu ile mesajlarının
ayrılması) ileriye kaldı.

**İleride düzeltilecekler** (kaçırmaya yol açmadı, ama bütçe aşımı):

1. **Dispatcher:** 51828 işin 34590'ında bütçeyi aştı (C_max 755 µs, bütçe 400). Kod hızlandırıldı
   ve bütçe ölçümle 650 µs'e güncellendi; aşağıya bakın.
2. **ModbusSrv:** isteklerin ~%8'inde aştı (C_max 285 µs, bütçe 250). Tutarlılık denetimi doğrusal
   hale getirildi, 5 dakikalık koşuda aşım 0; aşağıya bakın.
3. **Robot:** seyrek 142 µs tepesi (5 dakikalık, butonsuz koşuda 59 µs). Hangi yoldan geldiği henüz
   bilinmiyor; E-STOP butonuyla ilgili olabilir, doğrulanmadı.
4. **IP-task:** 661 aşım (C_max 87 µs, bütçe 60).

### Dispatcher bütçesinin güncellenmesi (16.12.2026)

**400 µs nereden geliyordu?** Tasarım dokümanının RTA tablosundaki (s. 26–27) C = 403 µs, yani
400 µs bütçe + 3 µs bağlam değişimi. Bu değer kod yazılmadan konmuş bir **başlangıç bütçesidir**;
doküman nasıl hesaplandığını vermez ve "ölçülen WCET geldiğinde aynı betik yeniden çalıştırılır"
der. Dokümanın kabul ölçütü bütçe değil, sıfır kaçırma ve R_ölçülen ≤ R_RTA ≤ D'dir.

**Önce kod hızlandırıldı** (davranış aynı: host testlerindeki davranış parmak izleri değişmedi):

- Dispatcher'ın turda aldığı üç envanter kopyası artık tutarlılık denetimi yapmıyor
  (`env_kopyala_hizli`). Denetim ürün sayısının karesiyle büyür (100 ürün: ~4950 karşılaştırma),
  Inventory kilidi tutulurken çalışır ve Dispatcher sonucunu okumaz; Modbus'un okuduğu
  `env_kopyala`'da kalır.
- Robot seçimi, her robot için iş tablosunu yeniden taramak yerine turun başında bir kez hesaplanan
  "meşgul robot" maskesine bakıyor.
- Kontrol tablası (4 yer) doluyken `env_k_ayir` hiç çağrılmıyor; aynı ürün `siparis_isle` içinde iki
  kez okunmuyor. Tur başına Inventory kilidi ortalama 30,4'ten 13,6'ya indi.

Kartta 5 dakikalık WCS (WCET derlemesi, 16 robot):

| Değişiklik | Dispatcher C_max | Bütçe aşımı (8591 işte) |
|---|---:|---:|
| Önce | 788 µs | 5971 |
| Kod ITCM'e (denendi, geri alındı) | 854 µs | 5979 |
| Kopyada denetim yok + meşgul maskesi | 537 µs | 274 |
| + tabla ön kontrolü (kilit yarıya) | 541 µs | 330 |

**Neden 400'ün altına inmedi?** Kilit sayısını yarıya indirmek C_max'ı değiştirmedi; PC'de turu
kısaltan değişiklikler kartta orantılı kazanç vermiyor. Dispatcher en düşük öncelikli
görevlerden biri olduğu için en uzun işi duvar saatinde ~3,7 ms'ye yayılıyor; WCET derlemesinde araya
giren her üst öncelikli iş cache'i boşalttığından Dispatcher her kesintiden sonra soğuk önbellekle
devam ediyor olabilir. Bu bir **varsayımdır, doğrulanmadı**. Doğrulamak için WCET derlemesine
Dispatcher evre profili eklendi (`firmware/App/dispatch/dsp_profil.h`, okuma: `tools/dsp_profil.py`;
her evre için kendi çalışma süresi, duvar saati ve kesinti sayısı).

**Yeni bütçe 650 µs** = ⌈1,2 × 541⌉, `rta.py`'nin ölçülen C_max'a koyduğu %20 payla aynı kural.
Dokümanın kendi modelinde (`rta.py --dokuman` tablosu, yalnız Dispatcher C = 653 µs):

| | Dispatcher R | U | Kırılma çarpanı |
|---|---:|---:|---:|
| Doküman (C = 403 µs) | 1683 µs | %30,5 | 3,39 (Logger) |
| Güncel (C = 653 µs) | 1933 µs | %35,5 | 2,89 (Logger) |

Bütün görevler yine son tarihlerini karşılıyor (Dispatcher D = 20 000 µs). Kartta ölçülen en
uzun yanıt süresi 3,7 ms ve kaçırma sıfır. Bütçe şu dosyalarda güncellendi: `wcet_cekirdek.c`
(aşım sayacı), `tools/rta.py`, `gui/Hangar.Core/Tani.cs`, `docs/icd.md`.

### ModbusSrv: tutarlılık denetimi doğrusal (16.12.2026)

ModbusSrv her istekte register görüntüsünü tazeler; bunun içindeki `env_kopyala` envanterin
tutarlılık denetimini Inventory kilidi tutulurken yapar. PC'de bir tazelemenin parçaları (çevrim,
ortalama): `env_kopyala` ~5500, denetimsiz kopya ~380, `regmap_f4_kodla` ~550, geri kalanı 100'ün
altında. Denetimin iki parçası ürün sayısının karesiyle büyüyordu: her kimliğin diğer bütün
kimliklerle karşılaştırılması (100 üründe ~4950) ve 128 rafın her biri için 100 ürünün taranması.

Denetim artık başta kimlikten yuvaya bir karma tablosu kurar (128 kova, açık adresleme, 384 bayt,
DTCM) ve iki kimlik kontrolünü bu tablodan birkaç yoklamayla yapar. Kurallar aynıdır; denetim
kaldırılmadı, Modbus'taki "envanter tutarlı" alanı aynı anlamı taşır. Eski ve yeni denetim,
simülasyon sırasında rastgele bozulan envanter durumlarında (kopya kimlik, olmayan raf / rampa
sahibi, silinen ürün, yanlış durum) karşılaştırıldı: 3 tohumda 1,44 milyon denemede fark 0, bunların
~%41'i tutarsızdı ve ikisi de yakaladı. PC'de `env_kopyala` 5500 → 1800 çevrim.

Kartta 5 dakikalık WCS (WCET derlemesi, 16 robot):

| | ModbusSrv C_max | Bütçe aşımı (30008 istekte) |
|---|---:|---:|
| Önce | 289–311 µs | 3267–4360 |
| Doğrusal denetim | **244 µs** | **0** |

Tahmin 220–260 µs ve 1500'ün altında aşımdı; ölçüm içinde kaldı. Pay dar (bütçe 250 µs): 30
dakikalık koşuda seyrek aşım olabilir. Aynı koşuda Dispatcher 508 µs (bütçe 650, aşım 0), kaçırma 0.
Bütçeyi aşmaya devam edenler: Robot 2,5 milyon işte 87 (C_max 132 µs, bütçe 40), IP-task 134
(81 µs, bütçe 60).

## Bellek haritası ve MPU

Tek kaynak `firmware/Core/Inc/mpu_config.h`; linker dosyası aynı adresleri kullanır.

| Adres | Boyut | Bellek | Kullanım | Önbellek |
|---|---|---|---|---|
| 0x0000'0000 | 64 KB | ITCM | ilk 1 KB **NULL koruması** (boş), sonrası `.textrw` | yok (TCM) |
| 0x0800'0000 | 2 MB | Flash | kod, sabitler, vektör tablosu | I + D |
| 0x2000'0000 | 128 KB | DTCM | değişkenler, **statik görev yığınları**, CSTACK; sonunda `.noinit_dtcm` (F5: fault kaydı, boot sayacı, kara kutu; resette silinmez) | yok (TCM) |
| 0x2400'0000 | 512 KB | AXI SRAM | FreeRTOS heap (64 KB), F3 kuyrukları ve robot bağlamları, ileride tablolar | WB-WA |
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
| F3 `.axi_sram`: robot inbox'ları, robot bağlamları, BusQueue, TxQueue | 0x2401'0000'dan | 0x2000 + 0x1640 + 0x1000 + 0x1000 (~21,5 KB) |
| DTCM toplam (değişken + yığınlar + CSTACK) | 0x2000'0000 | ~68 KB (Debug), ~64,5 KB (Release); F2'de ~34 / ~31 KB, artışın çoğu 16 robotun yığını (24 KB) |

Ethernet DMA (D2 alanı) DTCM'e erişemez; DMA'nın dokunduğu her şey SRAM1'dedir. Uygulama
tamponları (ör. echo tamponu) DTCM'de durabilir, çünkü Plus-TCP verilerini ağ tamponuna kopyalar.

## Görevler ve kesmeler

Yığınlar dokümandaki görev tablosundan, tek kaynak `firmware/Core/Inc/gorev_tablosu.h`
(`configMAX_PRIORITIES = 14`). Öncelikler F8'de **deadline-monotonic** sıraya dizildi: dokümandaki
tablo robotu 50 ms periyotla 4'e koyuyordu, robot artık 2 ms'de bir adım attığı için (D = 2 ms) kısa
D'li görevler üste toplandı; eşit D'de kritiklik sırası Robot > NetTx > Planlayıcı. F6 ve F7 yeni
görev eklemedi (GCM, çağıran `ModbusSrv` ve `NetTx` görevlerinde `KILIT_KRIPTO` altında çalışır):

| Ad | Tür | Öncelik | Yığın (kelime) | Görevi |
|---|---|---|---|---|
| `TIM3_IRQHandler` | kesme | NVIC 1 | — | LED PWM periyodu; FreeRTOS API'si çağırmaz |
| `ETH_IRQHandler` | kesme | NVIC 5 | — | Ethernet DMA, `EMAC_STM32`'yi uyandırır |
| `TIM2_IRQHandler` | kesme | NVIC 4 | — | açlık denetçisi, 25 ms (TIM2 CC1); FreeRTOS API'si çağırmaz (F5) |
| `EXTI15_10_IRQHandler` | kesme | NVIC 6 | — | PC13 E-STOP butonu → Safety semaforu, PE13 ölçüm kenarı (F5) |
| `Safety` | görev | 13 | 256 | E-STOP, depo modları, CAPS_OVERRIDE; queue set (buton + SafetyQueue), 50 ms (F5) |
| `EMAC_STM32` | görev | 12 | 1024 | Ethernet sürücüsü, PHY bağlantısını izler |
| `IP-task` | görev | 11 | 768 | Plus-TCP: ARP, IPv4, ICMP, UDP |
| `Robot10` .. `Robot1F` | görev × 16 | 10 | 384 | robot: 2 ms adım, 100 ms heartbeat (F3); F4'te iş yürütme, şarj, park; F8'de yol aramaz |
| `NetTx` | görev | 9 | 1024 | tek UDP soketi: telemetri 5001, otobüs aynası 5002 (F3) |
| `UdpEcho` | görev | 9 | 512 | UDP 5000 echo (yalnızca Debug) |
| `Planlayici` | görev | 8 | 256 | yol planlama: 2 ms çerçeve, çerçevede en çok 4 arama (F8) |
| `Tmr Svc` | görev | 7 | 384 | FreeRTOS yazılım zamanlayıcıları |
| `ModbusSrv` | görev | 6 | 1024 | Modbus TCP sunucusu, port 502, en fazla 2 istemci (F2) |
| `BusRouter` | görev | 5 | 384 | otobüs: DST'ye göre inbox'lara dağıtım, heartbeat kaydı, 5002 aynası (F3) |
| `Dispatcher` | görev | 4 | 768 | siparişler, karar ağacı, iş atama; 50 ms tur + CmdQueue (16 × 64 B) (F4) |
| `WdgMgr` | görev | 3 | 256 | 25 slotu 100 ms'de tarar, IWDG1'i besler (F5) |
| `Logger` | görev | 2 | 512 | LogQueue → kara kutu → UDP 5003, 100 ms (F5) |
| `Monitor` | görev | 1 | 256 | CPU yükü, en az yığın, boot sayacı sıfırlama, 1 s (F5) |
| `Mesgul10` | görev | 10 | 128 | yalnızca Debug: askıda; FAULT_INJECT 8 ile CPU'yu yer (F5) |
| `Nefes` | görev | 1 | 256 | LED nefes eğrisi, 1 ms |
| `IDLE` | görev | 0 | 256 | FreeRTOS |

- Bütün görevler zamanlayıcıdan **önce** ve **statik** oluşturulur (`xTaskCreateStatic`;
  idle/timer belleğini çekirdek sağlar: `configKERNEL_PROVIDED_STATIC_MEMORY`). IP ve EMAC görevlerini
  Plus-TCP oluşturur; `configSUPPORT_STATIC_ALLOCATION = 1` olduğu için onlar da statiktir.
- Heap (64 KB) yalnızca Plus-TCP'nin soketleri, TCP akış tamponları ve olay grupları için kullanılır (dokümandaki kural:
  dinamik bellek yalnızca Plus-TCP için açık).
- Soketlerde sonsuz bekleme yok (HNG-R-01): alma 1 s, gönderme 10 ms (`FreeRTOSIPConfig.h`).
  `UdpEcho` ağ hazır bildirimini de sonlu (1 s) beklemelerle bekler.
- **Kesme öncelik kuralı** (`configMAX_SYSCALL_INTERRUPT_PRIORITY = 5`, yani 0x50): NVIC 0–4
  FreeRTOS API'si çağıramaz (TIM3 ve açlık denetçisi TIM2 burada), NVIC 5–15 `...FromISR` çağırabilir
  (ETH ve E-STOP butonu burada).

## Ağ ayarları (`firmware/Core/Inc/ag.h`, `firmware/Core/Inc/FreeRTOSIPConfig.h`)

- IPv4, statik adres **192.168.10.2/24**, ağ geçidi 192.168.10.1 (PC), DNS yok; DHCP, IPv6, DNS kapalı.
  TCP açık (F2): yalnızca Modbus sunucusu, port 502.
- MAC **02:48:4E:47:00:01** (`02` = yerel yönetilen + tekil, `48 4E 47` = "HNG"). Aynı ağa ikinci
  kart bağlanırsa son baytı değiştirin.
- 24 ağ tamponu × 1568 bayt (4'ü sürekli RX tanımlayıcılarında), bir UDP soketi en fazla 8 paket biriktirir.
- Ağ olay hook'u açık; `ipconfigSUPPORT_NETWORK_DOWN_EVENT = 1` (varsayılanı kapalı): böylece kablo
  çıkınca sürücü "ağ koptu" bildirir, `g_ag_durumu.dusme_sayisi` artar ve `LINK_DOWN` loglanır (F5).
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

Dokümandaki depo yapısı (`hangar-3/`); bu depo onun ilk sekiz fazını (F0–F7) içerir.

```
.github/workflows/ci.yml                  CI: host testleri, kapsama, statik analiz, Modbus simülatörü + GUI, 50 sipariş (20×), Lua dissector
firmware/
  App/proto/                              HANGAR çerçevesi: frame, crc16, hangar_types.h (+ ICD durum kodları)
  App/net/                                Modbus: regmap (register haritası), modbus_pdu, policer, modbus_srv (görev)
                                          F3: bus (otobüs mesajı), bus_router (görev), telemetri, net_tx (görev)
  App/fleet/                              robot.h, fleet_gen (filo üretimi), filo (filo tablosu)
                                          F3: kinematik, yol (BFS), davranis, robot_gorevi (16 görev)
                                          F4: harita (üç bitişik depo), rezervasyon (hücre rezervasyonu)
  App/dispatch/                           F4: dispatcher (+ görev), siparis_agaci, is_tablosu, envanter
  App/safety/                             sys_olaylar (SysEvents olay grubu: ESTOP); F5: modlar (eff_caps, caps_valid), safety (görev, buton)
  App/diag/                               reset_nedeni (RCC_RSR -> LAST_RESET_CAUSE); F4: kilit (sıra denetimli mutex, semafor)
                                          F5: fault + fault_kayit + fault_isleyiciler.s, log_kayit + logger (kara kutu),
                                          wdg + wdg_mgr (IWDG, açlık), monitor, zaman (TIM2), enjeksiyon, surum (BUILD_HASH)
                                          F8: wcet_cekirdek (C / R hesabı, host'ta test), wcet (DWT, FreeRTOS kancaları, tablo)
  App/sec/                                F7: kripto (PSA sarıcısı, öz test, ölçüm), kripto_cryp (CRYP + DWT), kripto_rng,
                                          oturum (SESSION_ID, HKDF, nonce, telemetri GMAC), posta_kutusu,
                                          hng_kripto_config.h, anahtar.h, secrets.example.h (secrets.h git'e girmez)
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
  Middlewares/TF-PSA-Crypto/              TF-PSA-Crypto 1.3.0 (gereken alt küme, F7)
  EWARM/                                  IAR projesi + linker dosyası; build_info.bat (F5: BUILD_HASH, derleme öncesi adım)
tests/host/                               Unity testleri + CMakeLists.txt
tests/host/unity/                         Unity v2.7.0 (unity.c/.h, unity_internals.h, LICENSE.txt)
tests/host/sim/modbus_sim.c               kartsız simülatör: firmware'in Modbus, filo ve Dispatcher kodu + TCP / UDP soketleri (--hiz N)
tests/host/dunya_host.c, bus_host.c       F4: host dünyası (robotlar + Dispatcher + otobüs, 50 ms adım); kilit_host.c: PC'de kilitler
tests/host/log_host.c                     F5: log_olay()'in PC uygulaması (testler ve simülatör)
tests/host/kripto_cryp_host.c             F7: PC'de CRYP yok (öz test "denenmedi", ölçüm yok)
gui/Hangar.slnx                           GUI çözümü (.NET 10): Hangar.Core, Hangar.Gui, Hangar.Tests
gui/nuget.config, Directory.Build.props   yalnızca nuget.org; uyarılar hata; packages.lock.json kilitleri
tools/ping_test.py                        F0 kabul: N ping, kayıp sayımı
tools/udp_echo_test.py                    UDP isteği gönderip cevabı doğrular
tools/modbus_test.py                      F2 kabul: Modbus TCP denetimleri (kart veya simülatör)
tools/telemetri_test.py                   F3 kabul: UDP telemetri + heartbeat + E-STOP denetimleri (kart veya simülatör)
tools/siparis_test.py                     F4 kabul: 50 sipariş, envanter tutarlılığı, kilit / semafor denetimleri (kart veya simülatör)
tools/hangar_guvenli.py                   F7: posta kutusu istemcisi, telemetri GMAC doğrulama, ölçüm tablosu (cryptography)
tools/guvenlik_deneyi.py                  F7: deney 11 (replay), reset sonrası oynatma, deney 12 (kurcalama), CRYP ölçümü
tools/failover_test.py                    F6 kabul: dört arıza türü, devir süresi, tam bir kez teslim
tools/rta.py                              F8: RTA (doküman modeli ve karttan ölçülen WCET), rapor
tools/wcs.py, tools/flood.py              F8: en kötü durum koşusu (yük, sel, E-STOP, arıza) ve UDP seli
tools/saat_olcumu.py                      kart saatinin sapması: heartbeat SEQ'leri, yakalama zamanı ve NTP'ye karşı
wireshark/hangar.lua                      Wireshark Lua dissector (UDP 5001-5003; F7: Modbus TCP üstünde posta kutusu, hangar_posta)
wireshark/test_dissector.py               dissector testi: altın çerçevelerden pcap, tshark ile denetim
docs/icd.md                               Modbus register haritası ve UDP akışları (ICD; F8 zamanlama tablosu 1700–1819); MISRA sapmaları da buraya gelecek
```

## Kaynaklar (hepsi değiştirilmeden kopyalandı)

| Bileşen | Sürüm / kaynak |
|---|---|
| FreeRTOS-Kernel | V11.3.3, GitHub `FreeRTOS/FreeRTOS-Kernel` (`FreeRTOS-KernelV11.3.3.zip`, SHA-256 `dd728be9…8990f`, GitHub'ın yayınladığı özetle doğrulandı). CMSIS-RTOS sarmalayıcısı veya ST kopyası yok. |
| FreeRTOS-Plus-TCP | V4.4.2, GitHub `FreeRTOS/FreeRTOS-Plus-TCP` (`FreeRTOS-Plus-TCP-V4.4.2.zip`, SHA-256 `bea95f97…bf181`, GitHub özetiyle doğrulandı). `source/*.c` + `include/`, `BufferAllocation_1.c`, `Compiler/IAR`, `NetworkInterface/{include, Common/phyHandling.c, STM32/NetworkInterface.c, STM32/Drivers/H7}` |
| ST HAL | `STMicroelectronics/stm32h7xx-hal-driver` v1.11.7 (SHA-256 `df3184bb…efb360`): `hal.c`, `hal_rcc.c`, `hal_cortex.c` + gereken başlıklar |
| ARM CMSIS-Core | CMSIS 6.4.0 (Core(M) 6.4), GitHub `ARM-software/CMSIS_6` sürüm dosyası `ARM.CMSIS.6.4.0.pack` (8.052.954 bayt, SHA-256 `b43f0dc2…a4bfdb9`, GitHub'ın yayınladığı özetle doğrulandı; pack içindeki SHA-1 listesiyle 64 dosyanın hepsi doğrulandı). `CMSIS/Core/Include` klasörünün tamamı → `firmware/Drivers/CMSIS/Include`, `LICENSE` (Apache-2.0) → `firmware/Drivers/CMSIS/LICENSE` |
| Unity | v2.7.0 (16.07.2026), GitHub `ThrowTheSwitch/Unity` kaynak arşivi `Unity-2.7.0.zip` (410.879 bayt, SHA-256 `aa43b05e…f0cf3275`; GitHub kaynak arşivleri için özet yayınlamadığından `unity.c`, `unity.h`, `unity_internals.h` ve `LICENSE.txt`, etiketin işaret ettiği commit `b6763fb`'deki git nesne özetleriyle karşılaştırıldı). MIT lisansı → `tests/host/unity/LICENSE.txt` |
| NuGet paketleri (GUI) | nuget.org'dan; depoya kopyalanmaz. Sürümler ve içerik özetleri `gui/*/packages.lock.json`'da sabit, CI kilitli modda geri yükler: EasyModbusTCP 5.6.0 (Stefan Roßmann, MIT), System.IO.Ports 10.0.16 (Microsoft, MIT), NUnit 5.0.0, NUnit3TestAdapter 6.4.0, Microsoft.NET.Test.Sdk 18.13.0 (hepsi MIT); F5: Microsoft.Data.Sqlite 10.0.16 (Microsoft, MIT) ve bağımlılığı SQLitePCLRaw 2.1.14 (bundle_e_sqlite3, core, lib.e_sqlite3, provider.e_sqlite3; Eric Sink, Apache-2.0; içindeki SQLite kamu malı) |
| TF-PSA-Crypto | 1.3.0 (16.11.2026), GitHub `Mbed-TLS/TF-PSA-Crypto` sürüm dosyası `tf-psa-crypto-1.3.0.tar.bz2` (5.523.187 bayt, SHA-256 `857ce5a1…98ee26`, sürümle yayınlanan `sha256sum.txt` ile doğrulandı). `core/`, `dispatch/`, `drivers/builtin` + `drivers/pqcp` (gereken alt küme), `include/`, `platform/`, `utilities/`, `extras/` → `firmware/Middlewares/TF-PSA-Crypto` (215 dosya, arşivle bayt bayt aynı). Apache-2.0 veya GPL-2.0-or-later. Yapılandırma depodaki `firmware/App/sec/hng_kripto_config.h` ile (`TF_PSA_CRYPTO_CONFIG_FILE`); kütüphane dosyalarına dokunulmadı |
| Python `cryptography` (PC) | pip'ten (`pip install cryptography`); depoya kopyalanmaz. Yalnızca test betikleri: AES-GCM, HKDF |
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

- **Saat:** LDO, VOS0; HSE **5 MHz** (ST-LINK MCO HSE/5, bypass) → PLL1 M1 × N192 / P2 = **480 MHz
  SYSCLK**; HCLK 240 MHz, APB'ler 120 MHz, flash 4 bekleme. Açılışta HSE ölçülür; 4,5–5,5 MHz değilse
  ya da hiç gelmezse HSI 64 MHz / 4 × 60 ile yine 480 MHz (`g_saat_kaynagi`, `g_hse_olculen_hz`;
  bkz. "ST-LINK saat çıkışı"). RNG saati HSI48.
- **PWM:** zamanlayıcı saati 240 MHz, PSC 23 → 10 MHz, ARR 9999 → **1 kHz**, 10000 adım.
- **Nefes:** `((1 - cos 2πt) / 2) ^ 2.2`, 1000 elemanlı tablo, `Nefes` görevi her 1 ms'de bir adım →
  **1 Hz**. Ayarlar `firmware/Core/Inc/nefes_led.h`'de (`NEFES_FREKANS_HZ`, `PWM_FREKANS_HZ`, `PWM_COZUNURLUK`,
  `NEFES_GAMMA`); öncelik/yığın `gorev_tablosu.h`'de.
- **480 MHz doğrulama:** `MCO2_CIKISI_AKTIF 1` iken **PC9**'dan SYSCLK / 15 = 32 MHz çıkar;
  Live Watch'ta `SystemCoreClock` = 480000000.

## Notlar

- **Kartın saati %0,84 hızlıydı (F3 kart testinde bulundu).** Wireshark yakalamasında telemetri ve
  heartbeat'ler 10,00 yerine 10,09 Hz geliyordu; Plus-TCP'nin 30 s'lik ARP duyurusu da 29,74 s'de bir
  gidiyordu. İki bağımsız zamanlayıcının aynı oranda kayması sorunun kodda değil zaman tabanında
  olduğunu gösterdi. PC'nin saati NTP'ye karşı −16 ppm çıktı; kart NTP'ye karşı +%0,843. Neden
  ST-LINK'in fabrika ayarındaki 8 MHz MCO'sunun RC osilatöründen gelmesi; çözüm "ST-LINK saat
  çıkışı" bölümünde. Açılıştaki HSE denetimi eklenip ST-LINK henüz 8 MHz'deyken kart HSI yedeğine
  geçti ve sapma +%0,226'ya indi (kartın kendi RC osilatörü; ikinci yakalama ve canlı NTP ölçümü
  aynı sonucu verdi). ST-LINK HSE/5'e alınınca `g_saat_kaynagi` = 0, sapma −%0,001.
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
  `configMAX_PRIORITIES - 1` (= 13) ile oluşturur (`#ifndef` koruması yok). 13 Safety'nin
  olduğu için `ag.c`, sürücünün `pfInitialise` fonksiyonunu sarmalar ve görev oluştuğu çağrı biter
  bitmez önceliği 12'ye indirir. Kütüphane değiştirilmedi; `pfInitialise` Plus-TCP'nin açık arayüzüdür.
- **"Kart bağlı değilken robotlar neden hareket ediyor?" (F4 sırasında görüldü).** Arka planda
  unutulmuş bir `modbus_sim` 127.0.0.1:5001'e telemetri gönderiyordu; GUI kaynağa bakmadan her paketi
  kabul ettiği için haritada simülatörün robotları göründü. Kartın paketleri ise gelmiyordu: "Ethernet 2"
  ağı Ortak (Public) profildeydi ve HANGAR kuralı yoktu ("Kart testi (F3)" adım 2). Artık GUI ve
  `telemetri_test.py` yalnızca seçilen adresten gelen UDP'yi kabul eder, başka adresten geleni sayıp
  yazar. Karar her zaman kartta verilir (Dispatcher, robot görevleri); GUI yalnızca izler ve komut gönderir.
- **F4, dokümandan farklar:** dünya modeli üç bitişik depolu tek haritaya çevrildi ("F4: dünya
  modeli"); F4 haritasında tek rampa (C) olduğu için `DockSem` tektir (doküman depo başına düşünüyor).
  YÜKLEYİCİ'ler TESLİM yuvalarında sabit durur (MOVE yok); böylece "CARRY, MOVE gerektirir" kuralıyla
  tablodaki YÜKLEYİCİ yetenekleri arasındaki çelişki bu fazda sorun olmuyor (F5'te karara bağlandı:
  kural yalnızca CAPS_OVERRIDE maskesine uygulanır). Dokümanda olmayan ama eklenenler: ürün girişi (GİRİŞ kapısı, `AUTO_RESTOCK`),
  yerleştirme ve iade işleri, gezen robotların bozuk ürün taraması.
- **Doküman ile farklar / tutarsızlıklar:**
  - "FreeRTOSIPConfig kritik ayarlar" listesi `ipconfigIP_TASK_PRIORITY 9` diyor, görev tablosu ve
    RTA ise IP = 10, Tmr Svc = 9. RTA'nın dayandığı görev tablosu esas alındı (IP 10).
  - EMAC yığını sürücüde sabit `4 × configMINIMAL_STACK_SIZE` = 1024 kelime (doküman 512).
  - Bellek haritası D2'nin tamamını (288 KB) Ethernet'e veriyor; burada yalnızca SRAM1 (128 KB)
    önbelleksiz DMA bölgesi yapıldı, SRAM2/3 önbellekli genel bellek olarak kaldı (Ethernet ~38 KB kullanıyor).
  - Dokümandaki kod örnekleri GCC sözdizimiyle (`__attribute__((section))`, `.ld` + `NOLOAD`). IAR
    karşılıkları: `@ "bolum"` / `#pragma location`, `__no_init`, ICF'de `do not initialize`.
- Fault işleyicileri F4'e kadar startup dosyasındaki boş döngülerdi; F5'te kayıt + reset ("F5: fault
  kaydı").
- 480 MHz (VOS0) yalnızca **rev V** STM32H753'te desteklenir; güncel NUCLEO-H753ZI kartları rev V'dir.
- **Kartta test (11.12.2026):** F0 kabulü geçti (yukarıdaki tablo). Wireshark gözlemleri:
  - Kart ping ve ARP cevaplarında isteğin 4 baytlık Ethernet CRC'sini (FCS) sona ekli geri
    gönderiyor (ping isteği 74, cevabı 78 bayt). Sebep Plus-TCP STM32 sürücüsünün
    `CRCStripTypePacket = DISABLE` ayarı ve bu cevapların alınan tampon yeniden kullanılarak
    gönderilmesi; cevaptaki 4 baytın isteğin FCS'iyle aynı olduğu hesaplanarak doğrulandı. IP başlığı
    gerçek boyu taşıdığı için zararsız; UDP echo cevaplarında yok.
  - Kartın kendiliğinden ARP duyurusu yaklaşık 30 s'de bir (Plus-TCP 10 s'de bir bakar, 20 s'den
    eski ise gönderir). Resetten sonra ilk duyuru 40 s'ye kadar gecikebilir.
- **F2, dokümandan farklar:** GUI .NET 8 yerine **.NET 10 (LTS)** hedefler: .NET 8 ve 9'un desteği
  10.11.2026'da bitti; net10.0 hedefi Visual Studio 2026 ister. Dokümandaki `Hangar.Gui` ve
  `Hangar.Tests`'e arayüzden bağımsız `Hangar.Core` eklendi (worker ve çözücüler Linux CI'da test
  edilebilsin diye). Kartsız simülatör (`tests/host/sim`) dokümanda yok. Dokümanda yalnızca adı geçen
  kodların sayısal değerleri `docs/icd.md`'de sabitlendi. YUKLEYICI'nin yetenekleri (CARRY | LOAD,
  MOVE yok) dokümandaki "CARRY, MOVE gerektirir" kuralıyla çelişiyor; tablo dokümandaki gibi bırakıldı
  (F5 kararı: "F5: Safety, E-STOP butonu ve modlar").
- **Depo yapısı, dokümandan farklar:** yapılandırma başlıkları henüz `firmware/App/config/` yerine
  `firmware/Core/Inc/`'te; linker dosyası GCC `.ld` yerine IAR `.icf`; `Core/` CubeMX üretimi değil, elle
  yazıldı. IAR projesindeki yollar `$PROJ_DIR$`'e göreli olduğu için `firmware/` altına taşımada
  değişmedi; derlenen imaj taşımadan önceyle aynı boyda (Debug 41.936, Release 33.152 bayt kod).
