-- hangar.lua - HANGAR-3 otobus cercevesi icin Wireshark dissector'u
--
-- UDP 5001 (telemetri), 5002 (otobus aynasi) ve 5003 (log, F5) uzerindeki
-- HANGAR-3 cercevelerini cozer (docs/icd.md, firmware/App/proto/frame.h):
--
--   SYNC A5 5A | VER 02 | TYPE | SRC | DST | FLAGS | RSV | SEQ (2) | LEN (2)
--   | PAYLOAD (LEN) | CRC-16/CCITT-FALSE (2, VER..PAYLOAD) | TAG (16, AUTH ise)
--
-- CRC yeniden hesaplanir; uyusmazsa "hangar.crc.bad" uzman bilgisi eklenir.
-- TELEMETRY (0x02) yuku robot basina 26 baytlik alt agaclara ayrilir.
-- F4 is ve siparis mesajlari (TASK_ASSIGN/ACK/DONE, PROGRESS, MOVE_PKG,
-- INVENTORY, ORDER_STATUS; firmware/App/net/bus.h) alanlarina ayrilir;
-- hucre dugumleri (sutun, satir) olarak da gosterilir (harita.h).
-- F5: MODE_SET, CAPS_OVERRIDE, ACK/NACK ve LOG_RECORD (UDP 5003). LOG_RECORD
-- kayitlari 32 baytlik little-endian log_rec_t'dir (firmware/App/diag/
-- log_kayit.h); her kaydin kendi CRC'si denetlenir, olay argumanlari
-- katalogdaki bicimle aciklanir.
-- F6: FAULT_REPORT (0x51), SERVIS (0x52), HEARTBEAT'te robotun hucresi ve
-- ariza devri log olaylari (ROBOT_FAULT, FAILOVER, ROBOT_ARIZA, SERVIS).
-- F7: telemetrinin TAG (GMAC) alani; ayrica "hangar_posta" postdissector'u
-- Modbus TCP'deki guvenli posta kutusunu cozer: HR 1000'e FC16 istegi ve
-- IN 2000'den okunan yanit (VER, DIR, CTR, sifreli metin, etiket). Icerik
-- sifrelidir (AES-128-GCM); Lua'da AES olmadigi icin etiket burada
-- dogrulanmaz. Ayni cerceve ikinci kez gorulurse "hangar_posta.tekrar"
-- uzman uyarisi eklenir (dokuman deney 11, replay).
--
-- Kurulum: Wireshark > Help > About > Folders > "Personal Lua Plugins"
-- klasorune kopyalayin ve Analyze > Reload Lua Plugins (Ctrl+Shift+L).
-- Ya da: tshark -X lua_script:wireshark/hangar.lua -r yakalama.pcapng
-- Ayni adli eski bir kopya baska bir eklenti klasorunde (ornegin Program
-- Files\Wireshark\plugins) kaldiysa "two protocols with the same
-- description" hatasi verir: eskisini silin ya da yenisiyle degistirin.
-- Simulator Modbus'u 1502'de dinler: posta kutusu icin Modbus/TCP'nin
-- portunu da verin (tshark -o mbtcp.tcp.port:1502; Wireshark'ta Modbus/TCP
-- protokol tercihleri), yoksa istek / yanit ayrilamaz.
--
-- Ornek filtreler:
--   hangar.type == 0x7f          E-STOP
--   hangar.src == 0x13           robot 0x13'un gonderdikleri
--   hangar.flags.auth == 1       kimlik dogrulamali cerceveler (F7)
--   hangar.crc.bad               CRC hatali cerceveler
--   hangar.robot.id == 0x1a && hangar.robot.z > 3000
--   hangar.is.id == 233          bir isin butun mesajlari (atama, ack, ilerleme, bitis)
--   hangar.is.tur == 3           TRANSFER atamalari
--   hangar.is.sonuc != 0         basarisiz biten / reddedilen isler
--   hangar.env.olay == 1         robotun bozuk urun bildirimleri
--   hangar.sip.durum == 4        teslim edilen siparisler
--   hangar.mod.yeni == 1         YANGIN'a gecis
--   hangar.ack.kabul == 0        NACK'ler (gecersiz CAPS_OVERRIDE)
--   hangar.log.event == 0x0012   JOB_ASSIGN log kayitlari
--   hangar.log.src == 0x1a       robot 0x1A'nin log kayitlari (POS)
--   hangar.log.replay == 1       kara kutu dokumu
--   hangar.log.crc.bad           CRC'si bozuk log kayitlari
--   hangar.ariza.kod == 1        MOTOR arizasi bildiren FAULT_REPORT'lar (F6)
--   hangar.log.event == 0x0021   FAILOVER (is devri) log kayitlari
--   hangar.servis.islem == 3     servis robotunun bitirdigi onarimlar (F6)
--   hangar.servis.robot == 0x12  robot 0x12 icin servis mesajlari
--   hangar_posta                 guvenli posta kutusu istek ve yanitlari (F7)
--   hangar_posta.yon == 1        yalnizca istekler (GUI -> MCU)
--   hangar_posta.tekrar          ayni istegin tekrari (replay denemesi)
--   modbus.exception_code == 3 && modbus.func_code == 16   reddedilen istekler
--   hangar.log.event == 0x0041   SEC_REPLAY log kayitlari
--
-- Lua 5.2 (Wireshark 4.2 ve oncesi) ve 5.4 (Wireshark 4.4+) ile calisir:
-- bit islemleri icin varsa "bit" / "bit32" kutuphanesi, yoksa 5.3+'in kendi
-- operatorleri kullanilir.

local hangar = Proto("hangar", "HANGAR-3 Bus")

---------------------------------------------------------------------------
-- Bit islemleri ve CRC
---------------------------------------------------------------------------
local band, bxor, lshift, rshift
if bit then
    band, bxor, lshift, rshift = bit.band, bit.bxor, bit.lshift, bit.rshift
elseif bit32 then
    band, bxor, lshift, rshift = bit32.band, bit32.bxor, bit32.lshift, bit32.rshift
else
    -- Lua 5.3+: operatorler; load ile derlenir ki 5.2 ayristiricisi takilmasin
    band = load("return function(a, b) return a & b end")()
    bxor = load("return function(a, b) return a ~ b end")()
    lshift = load("return function(a, n) return a << n end")()
    rshift = load("return function(a, n) return a >> n end")()
end

-- CRC-16/CCITT-FALSE tablosu (poly 0x1021); "123456789" -> 0x29B1
local crc_tablosu = {}
for i = 0, 255 do
    local c = lshift(i, 8)
    for _ = 1, 8 do
        if band(c, 0x8000) ~= 0 then
            c = band(bxor(lshift(c, 1), 0x1021), 0xFFFF)
        else
            c = band(lshift(c, 1), 0xFFFF)
        end
    end
    crc_tablosu[i] = c
end

local function crc16(bayt_dizisi)
    local crc = 0xFFFF
    for i = 0, bayt_dizisi:len() - 1 do
        local ind = band(bxor(rshift(crc, 8), bayt_dizisi:get_index(i)), 0xFF)
        crc = band(bxor(lshift(crc, 8), crc_tablosu[ind]), 0xFFFF)
    end
    return crc
end

---------------------------------------------------------------------------
-- Deger adlari (firmware/App/proto/hangar_types.h)
---------------------------------------------------------------------------
local TIP = {
    [0x01] = "HEARTBEAT", [0x02] = "TELEMETRY", [0x10] = "ORDER_NEW",
    [0x11] = "ORDER_STATUS", [0x20] = "TASK_ASSIGN", [0x21] = "TASK_ACK",
    [0x22] = "TASK_DONE", [0x23] = "PROGRESS", [0x30] = "MOVE_PKG",
    [0x40] = "MODE_SET", [0x41] = "CAPS_OVERRIDE", [0x50] = "HAZARD_REPORT",
    [0x51] = "FAULT_REPORT", [0x52] = "SERVIS", [0x60] = "INVENTORY", [0x7F] = "ESTOP",
    [0x80] = "ACK", [0x90] = "LOG_RECORD", [0xF0] = "STATS",
}

local DUGUM = { [0x00] = "PC", [0x01] = "STM32", [0xFA] = "DEPO_A",
                [0xFB] = "DEPO_B", [0xFC] = "DEPO_C", [0xFF] = "HERKES" }
for k = 0x10, 0x1F do
    DUGUM[k] = string.format("ROBOT_%02X", k)
end

local DURUM = { [0] = "IDLE", [1] = "MOVING", [2] = "WORKING", [3] = "CHARGING",
                [4] = "FAULT", [5] = "STOPPED" }

local ESTOP_KAPSAM = { [0x00] = "global" }

-- F4 (dispatch/is_tablosu.h, fleet/davranis.h, net/bus.h, dispatch/envanter.h)
local IS_TUR = { [1] = "PICK", [2] = "INSPECT", [3] = "TRANSFER", [4] = "LOAD", [5] = "COUNT",
                 [6] = "RESCUE", [7] = "CHARGE", [8] = "EVAC", [9] = "IADE", [10] = "YERLESTIR" }
local ONCELIK = { [0] = "TAHLIYE", [1] = "HAZMAT", [2] = "NORMAL", [3] = "SAYIM" }
local IS_SONUC = { [0] = "TAMAM", [1] = "HASARLI", [2] = "YOL_YOK", [3] = "URUN_YOK",
                   [4] = "KAYNAK_YOK", [5] = "MESGUL", [6] = "YETENEK", [7] = "ASKIYA",
                   [8] = "MOD", [9] = "DEVIR" }
local KABUL = { [0] = "RED", [1] = "KABUL" }
local ISLEM = { [1] = "GIT", [2] = "Z", [3] = "BEKLE", [4] = "AL", [5] = "BIRAK", [6] = "KONTROL",
                [7] = "SEVK", [8] = "SARJ", [9] = "KALK", [10] = "IN" }
local MOVE_EYLEM = { [1] = "AL", [2] = "BIRAK" }
local ENV_OLAY = { [1] = "BOZUK_BILDIRIM", [2] = "GIRIS", [3] = "SEVK_ARDA", [4] = "SEVK_BASKA",
                   [5] = "IADE", [6] = "KONTROL_BOZUK" }
local SIP_DURUM = { [0] = "BOS", [1] = "ALINDI", [2] = "STOK_BEKLIYOR", [3] = "HAZIRLANIYOR",
                    [4] = "TESLIM_EDILDI", [5] = "BASARISIZ" }
local SIP_ADIM = { [0] = "SEC", [1] = "PICK", [2] = "INSPECT", [3] = "TRANSFER", [4] = "LOAD",
                   [5] = "BITTI" }
local SIP_NEDEN = { [0] = "YOK", [1] = "STOK_YOK", [2] = "ZAMAN_ASIMI", [3] = "DENEME", [4] = "DEVIR" }
local KARGO = { [0] = "YOK", [1] = "ARDA", [2] = "BASKA" }
local SKU = { [0] = "Elektronik", [1] = "Gida", [2] = "Kimyasal", [3] = "Makine parcasi",
              [4] = "Tekstil", [5] = "Yedek parca" }

-- F5 (safety/modlar.h, diag/log_kayit.h, diag/fault_kayit.h)
local DEPO = { [0] = "A", [1] = "B", [2] = "C" }
local MOD = { [0] = "NORMAL", [1] = "YANGIN", [2] = "SIZINTI", [3] = "BAKIM" }
local ACK_KABUL = { [0] = "NACK", [1] = "ACK" }
local ACK_NEDEN = { [0] = "-", [1] = "yetenek bagimliligi (caps_valid)" }
local YETENEK = { "MOVE", "SCAN", "DETECT", "CARRY", "HEAVY", "HAZMAT", "COUNT", "INSPECT", "LOAD" }
local LOG_SEVIYE = { [0] = "ERROR", [1] = "WARN", [2] = "INFO", [3] = "DEBUG" }
local LOG_KAYNAK = { [0x01] = "SISTEM", [0x02] = "SAFETY", [0x03] = "MODBUS", [0x04] = "BUS",
                     [0x05] = "NETTX", [0x06] = "DISPATCHER", [0x07] = "WDG", [0x08] = "LOGGER",
                     [0x09] = "MONITOR", [0x0A] = "ISR" }
for k = 0x10, 0x1F do
    LOG_KAYNAK[k] = string.format("ROBOT_%02X", k)
end
local OLAY = { [0x0001] = "BOOT", [0x0002] = "LINK_UP", [0x0003] = "LINK_DOWN",
               [0x0004] = "MODE_CHANGE", [0x0005] = "ESTOP", [0x0006] = "ESTOP_RELEASE",
               [0x0007] = "SAFE_MODE", [0x0008] = "CAPS_OVERRIDE", [0x0009] = "CAPS_NACK",
               [0x000A] = "FAULT_RECORD", [0x000B] = "WDG_STUCK", [0x000C] = "FAULT_INJECT",
               [0x000D] = "BLACKBOX_DUMP", [0x0010] = "ORDER_NEW", [0x0011] = "ORDER_DONE",
               [0x0012] = "JOB_ASSIGN", [0x0013] = "JOB_DONE", [0x0014] = "JOB_FAIL",
               [0x0015] = "PREEMPT", [0x0020] = "ROBOT_FAULT", [0x0021] = "FAILOVER",
               [0x0022] = "STALE_EPOCH", [0x0023] = "POS", [0x0024] = "ROBOT_ARIZA",
               [0x0025] = "SERVIS", [0x0030] = "BUDGET_OVERRUN",
               [0x0031] = "LOCK_TIMEOUT", [0x0032] = "QUEUE_FULL", [0x0040] = "SEC_TAG_FAIL",
               [0x0041] = "SEC_REPLAY", [0x0042] = "NET_POLICED" }
local FAULT_TIP = { [0] = "YOK", [1] = "HARD", [2] = "MEM", [3] = "BUS", [4] = "USAGE",
                    [5] = "ASSERT", [6] = "STACK_OVF", [7] = "IWDG" }
local RESET = { [0] = "POR", [1] = "PIN", [2] = "IWDG", [3] = "SW", [4] = "FAULT" }
local ESTOP_KAYNAK = { [0] = "YOK", [1] = "BUTON", [2] = "MODBUS" }
-- F6 (proto/hangar_types.h HNG_ARIZA_*, dispatch/dispatcher.h DSP_TESPIT_*)
local ARIZA = { [0] = "YOK", [1] = "MOTOR", [2] = "BATARYA", [3] = "COMM", [4] = "TAKILI" }
local TESPIT = { [0] = "GERI_DONDU", [1] = "HEARTBEAT", [2] = "RAPOR", [3] = "KIRA" }
local SERVIS_ISLEM = { [1] = "USTLEN", [2] = "BASLA", [3] = "BITTI", [4] = "BIRAK" }
local ONARAN = { [0] = "ELLE", [1] = "KENDI", [2] = "SERVIS" }
local ENJEKSIYON = { [1] = "NULL_YAZ", [2] = "SIFIRA_BOL", [3] = "NULL_FONK", [4] = "YIGIN",
                     [5] = "ASSERT", [6] = "HANG_ROBOT", [7] = "SONSUZ_DONGU", [8] = "MESGUL_DONGU",
                     [9] = "TERS_KILIT", [10] = "DEADLOCK", [11] = "LOG_SELI" }

local function yetenekler(m)
    if m == 0xFFFF then
        return "kisitlama yok"
    end
    local t = {}
    for i, a in ipairs(YETENEK) do
        if band(m, lshift(1, i - 1)) ~= 0 then
            t[#t + 1] = a
        end
    end
    return #t > 0 and table.concat(t, "|") or "-"
end

-- Hucre dugumu (harita.h): dugum = (satir + 1) * 32 + (sutun + 1)
local function hucre(d)
    if d == 0xFFFF then
        return "-"
    end
    return string.format("(%d, %d)", (d % 32) - 1, math.floor(d / 32) - 1)
end

---------------------------------------------------------------------------
-- Alanlar
---------------------------------------------------------------------------
local f = hangar.fields
f.sync      = ProtoField.uint16("hangar.sync", "SYNC", base.HEX)
f.ver       = ProtoField.uint8("hangar.ver", "VER", base.HEX)
f.type      = ProtoField.uint8("hangar.type", "TYPE", base.HEX, TIP)
f.src       = ProtoField.uint8("hangar.src", "SRC", base.HEX, DUGUM)
f.dst       = ProtoField.uint8("hangar.dst", "DST", base.HEX, DUGUM)
f.flags     = ProtoField.uint8("hangar.flags", "FLAGS", base.HEX)
f.flags_auth   = ProtoField.bool("hangar.flags.auth", "AUTH", 8, nil, 0x01)
f.flags_ackreq = ProtoField.bool("hangar.flags.ack_req", "ACK_REQ", 8, nil, 0x02)
f.rsv       = ProtoField.uint8("hangar.rsv", "RSV", base.HEX)
f.seq       = ProtoField.uint16("hangar.seq", "SEQ", base.DEC)
f.len       = ProtoField.uint16("hangar.len", "LEN", base.DEC)
f.payload   = ProtoField.bytes("hangar.payload", "PAYLOAD")
f.crc       = ProtoField.uint16("hangar.crc", "CRC", base.HEX)
f.crc_hesap = ProtoField.uint16("hangar.crc.hesaplanan", "CRC (hesaplanan)", base.HEX)
f.tag       = ProtoField.bytes("hangar.tag", "TAG (GMAC)")

-- TELEMETRY: robot basina 26 bayt
f.r_id      = ProtoField.uint8("hangar.robot.id", "id", base.HEX, DUGUM)
f.r_durum   = ProtoField.uint8("hangar.robot.durum", "durum", base.DEC, DURUM)
f.r_x       = ProtoField.int32("hangar.robot.x", "x (mm)", base.DEC)
f.r_y       = ProtoField.int32("hangar.robot.y", "y (mm)", base.DEC)
f.r_z       = ProtoField.int32("hangar.robot.z", "z (mm)", base.DEC)
f.r_vx      = ProtoField.int16("hangar.robot.vx", "vx (mm/s)", base.DEC)
f.r_vy      = ProtoField.int16("hangar.robot.vy", "vy (mm/s)", base.DEC)
f.r_vz      = ProtoField.int16("hangar.robot.vz", "vz (mm/s)", base.DEC)
f.r_batarya = ProtoField.uint8("hangar.robot.batarya", "batarya (%)", base.DEC)
f.r_ariza   = ProtoField.uint8("hangar.robot.ariza", "ariza kodu", base.DEC)
f.r_is      = ProtoField.uint16("hangar.robot.is", "job_id", base.DEC)
f.r_epoch   = ProtoField.uint16("hangar.robot.epoch", "job_epoch", base.DEC)

-- HEARTBEAT: durum, batarya, ariza, yedek, dugum (F6, big-endian)
f.hb_durum   = ProtoField.uint8("hangar.hb.durum", "durum", base.DEC, DURUM)
f.hb_batarya = ProtoField.uint8("hangar.hb.batarya", "batarya (%)", base.DEC)
f.hb_ariza   = ProtoField.uint8("hangar.hb.ariza", "ariza kodu", base.DEC)
f.hb_dugum   = ProtoField.uint16("hangar.hb.dugum", "dugum", base.DEC)

-- ESTOP: kapsam
f.estop_kapsam = ProtoField.uint8("hangar.estop.kapsam", "kapsam", base.HEX, ESTOP_KAPSAM)

-- F4 is mesajlari
f.is_id      = ProtoField.uint16("hangar.is.id", "is", base.DEC)
f.is_epoch   = ProtoField.uint16("hangar.is.epoch", "epoch", base.DEC)
f.is_tur     = ProtoField.uint8("hangar.is.tur", "tur", base.DEC, IS_TUR)
f.is_oncelik = ProtoField.uint8("hangar.is.oncelik", "oncelik", base.DEC, ONCELIK)
f.is_urun    = ProtoField.uint16("hangar.is.urun", "urun", base.DEC)
f.is_kaynak  = ProtoField.uint16("hangar.is.kaynak", "kaynak dugum", base.DEC)
f.is_hedef   = ProtoField.uint16("hangar.is.hedef", "hedef dugum", base.DEC)
f.is_kaynak_z = ProtoField.int16("hangar.is.kaynak_z", "kaynak z (mm)", base.DEC)
f.is_hedef_z = ProtoField.int16("hangar.is.hedef_z", "hedef z (mm)", base.DEC)
f.is_siparis = ProtoField.uint16("hangar.is.siparis", "siparis", base.DEC)
f.is_caps    = ProtoField.uint16("hangar.is.req_caps", "req_caps", base.HEX)
f.is_km      = ProtoField.uint16("hangar.is.km", "km", base.DEC)
f.is_kabul   = ProtoField.uint8("hangar.is.kabul", "kabul", base.DEC, KABUL)
f.is_sonuc   = ProtoField.uint8("hangar.is.sonuc", "sonuc / neden", base.DEC, IS_SONUC)
f.pr_adim    = ProtoField.uint8("hangar.prog.adim", "tamamlanan adim", base.DEC)
f.pr_islem   = ProtoField.uint8("hangar.prog.islem", "islem", base.DEC, ISLEM)
f.pr_dugum   = ProtoField.uint16("hangar.prog.dugum", "dugum", base.DEC)
f.pr_batarya = ProtoField.uint8("hangar.prog.batarya", "batarya (%)", base.DEC)
f.mv_urun    = ProtoField.uint16("hangar.move.urun", "urun", base.DEC)
f.mv_eylem   = ProtoField.uint8("hangar.move.eylem", "eylem", base.DEC, MOVE_EYLEM)
f.mv_dugum   = ProtoField.uint16("hangar.move.dugum", "dugum", base.DEC)
f.mv_z       = ProtoField.int16("hangar.move.z", "z (mm)", base.DEC)
f.env_urun   = ProtoField.uint16("hangar.env.urun", "urun", base.DEC)
f.env_olay   = ProtoField.uint8("hangar.env.olay", "olay", base.DEC, ENV_OLAY)
f.env_dugum  = ProtoField.uint16("hangar.env.dugum", "dugum", base.DEC)
f.sip_id     = ProtoField.uint16("hangar.sip.id", "siparis", base.DEC)
f.sip_durum  = ProtoField.uint8("hangar.sip.durum", "durum", base.DEC, SIP_DURUM)
f.sip_adim   = ProtoField.uint8("hangar.sip.adim", "adim", base.DEC, SIP_ADIM)
f.sip_neden  = ProtoField.uint8("hangar.sip.neden", "neden", base.DEC, SIP_NEDEN)
f.sip_kargo  = ProtoField.uint8("hangar.sip.kargo", "kargo", base.DEC, KARGO)
f.sip_urun   = ProtoField.uint16("hangar.sip.urun", "urun", base.DEC)
f.sip_is     = ProtoField.uint16("hangar.sip.is", "is", base.DEC)
f.sip_sku    = ProtoField.uint8("hangar.sip.sku", "sku", base.DEC, SKU)

-- F5 otobus mesajlari
f.mod_depo   = ProtoField.uint8("hangar.mod.depo", "depo", base.DEC, DEPO)
f.mod_yeni   = ProtoField.uint8("hangar.mod.yeni", "yeni mod", base.DEC, MOD)
f.caps_maske = ProtoField.uint16("hangar.caps.maske", "caps_override maskesi", base.HEX)
f.ack_tip    = ProtoField.uint8("hangar.ack.tip", "istek tipi", base.HEX, TIP)
f.ack_kabul  = ProtoField.uint8("hangar.ack.kabul", "kabul", base.DEC, ACK_KABUL)
f.ack_robot  = ProtoField.uint8("hangar.ack.robot", "robot", base.HEX, DUGUM)
f.ack_neden  = ProtoField.uint8("hangar.ack.neden", "neden", base.DEC, ACK_NEDEN)
f.ack_maske  = ProtoField.uint16("hangar.ack.maske", "maske", base.HEX)

-- F6 FAULT_REPORT: kod, batarya, is, epoch, urun, dugum (big-endian)
f.ar_kod     = ProtoField.uint8("hangar.ariza.kod", "ariza kodu", base.DEC, ARIZA)
f.ar_batarya = ProtoField.uint8("hangar.ariza.batarya", "batarya (%)", base.DEC)
f.ar_dugum   = ProtoField.uint16("hangar.ariza.dugum", "dugum", base.DEC)

-- F6 SERVIS: islem, robot, kod, yedek, servis robotunun dugumu (big-endian)
f.sv_islem   = ProtoField.uint8("hangar.servis.islem", "islem", base.DEC, SERVIS_ISLEM)
f.sv_robot   = ProtoField.uint8("hangar.servis.robot", "arizali robot", base.HEX, DUGUM)
f.sv_kod     = ProtoField.uint8("hangar.servis.kod", "ariza kodu", base.DEC, ARIZA)
f.sv_dugum   = ProtoField.uint16("hangar.servis.dugum", "servis robotunun dugumu", base.DEC)

-- F5 LOG_RECORD: [bayrak][N][N x 32 bayt log_rec_t, little-endian]
f.log_bayrak = ProtoField.uint8("hangar.log.bayrak", "bayrak", base.HEX)
f.log_replay = ProtoField.bool("hangar.log.replay", "REPLAY (kara kutu dokumu)", 8, nil, 0x01)
f.log_son    = ProtoField.bool("hangar.log.son", "SON (dokumun son cercevesi)", 8, nil, 0x02)
f.log_n      = ProtoField.uint8("hangar.log.n", "kayit sayisi", base.DEC)
f.log_ts     = ProtoField.uint32("hangar.log.ts_us", "ts (us)", base.DEC)
f.log_seq    = ProtoField.uint16("hangar.log.seq", "seq", base.DEC)
f.log_src    = ProtoField.uint8("hangar.log.src", "kaynak", base.HEX, LOG_KAYNAK)
f.log_level  = ProtoField.uint8("hangar.log.level", "seviye", base.DEC, LOG_SEVIYE)
f.log_event  = ProtoField.uint16("hangar.log.event", "olay", base.HEX, OLAY)
f.log_args   = ProtoField.bytes("hangar.log.args", "args")
f.log_crc    = ProtoField.uint16("hangar.log.crc", "kayit CRC", base.HEX)

local e_crc = ProtoExpert.new("hangar.crc.bad", "CRC hatali",
                              expert.group.CHECKSUM, expert.severity.ERROR)
local e_boy = ProtoExpert.new("hangar.len.bad", "LEN paket boyuyla uyusmuyor",
                              expert.group.MALFORMED, expert.severity.ERROR)
local e_ver = ProtoExpert.new("hangar.ver.bad", "Bilinmeyen surum (VER 02 bekleniyor)",
                              expert.group.PROTOCOL, expert.severity.WARN)
local e_tlm = ProtoExpert.new("hangar.telemetry.bad", "TELEMETRY yuku 26'nin kati degil",
                              expert.group.MALFORMED, expert.severity.ERROR)
local e_yuk = ProtoExpert.new("hangar.payload.short", "Yuk bu mesaj tipi icin kisa",
                              expert.group.MALFORMED, expert.severity.ERROR)
local e_log_crc = ProtoExpert.new("hangar.log.crc.bad", "Log kaydinin CRC'si hatali",
                                  expert.group.CHECKSUM, expert.severity.ERROR)
local e_log_n = ProtoExpert.new("hangar.log.n.bad", "LOG_RECORD: N, yuk boyuyla uyusmuyor",
                                expert.group.MALFORMED, expert.severity.ERROR)
hangar.experts = { e_crc, e_boy, e_ver, e_tlm, e_yuk, e_log_crc, e_log_n }

local BASLIK, CRC_BOYU, ETIKET, KAYIT = 12, 2, 16, 26

---------------------------------------------------------------------------
-- Yuk cozuculeri
---------------------------------------------------------------------------
local function telemetri_coz(yuk, agac)
    local adet = math.floor(yuk:len() / KAYIT)
    if yuk:len() % KAYIT ~= 0 then
        agac:add_proto_expert_info(e_tlm)
    end
    for i = 0, adet - 1 do
        local r = yuk(i * KAYIT, KAYIT)
        local id = r(0, 1):uint()
        local durum = r(1, 1):uint()
        local etiket = string.format("Robot 0x%02X  %-8s x=%d y=%d z=%d  %%%d", id,
                                     DURUM[durum] or "?", r(2, 4):int(), r(6, 4):int(),
                                     r(10, 4):int(), r(20, 1):uint())
        local alt = agac:add(r, etiket)
        alt:add(f.r_id, r(0, 1))
        alt:add(f.r_durum, r(1, 1))
        alt:add(f.r_x, r(2, 4))
        alt:add(f.r_y, r(6, 4))
        alt:add(f.r_z, r(10, 4))
        alt:add(f.r_vx, r(14, 2))
        alt:add(f.r_vy, r(16, 2))
        alt:add(f.r_vz, r(18, 2))
        alt:add(f.r_batarya, r(20, 1))
        alt:add(f.r_ariza, r(21, 1))
        alt:add(f.r_is, r(22, 2))
        alt:add(f.r_epoch, r(24, 2))
    end
    return string.format(", %d robot", adet)
end

local function heartbeat_coz(yuk, agac)
    if yuk:len() < 3 then
        return ""
    end
    agac:add(f.hb_durum, yuk(0, 1))
    agac:add(f.hb_batarya, yuk(1, 1))
    agac:add(f.hb_ariza, yuk(2, 1))
    local s = string.format(", %s %%%d", DURUM[yuk(0, 1):uint()] or "?", yuk(1, 1):uint())
    if yuk(2, 1):uint() ~= 0 then
        s = s .. " " .. (ARIZA[yuk(2, 1):uint()] or tostring(yuk(2, 1):uint()))
    end
    if yuk:len() >= 6 then
        agac:add(f.hb_dugum, yuk(4, 2)):append_text(" " .. hucre(yuk(4, 2):uint()))
        s = s .. " " .. hucre(yuk(4, 2):uint())
    end
    return s
end

local function estop_coz(yuk, agac)
    if yuk:len() < 1 then
        return ""
    end
    agac:add(f.estop_kapsam, yuk(0, 1))
    return ", " .. (ESTOP_KAPSAM[yuk(0, 1):uint()] or string.format("kapsam %02X", yuk(0, 1):uint()))
end

-- Alan listesi: { alan, ofset, boy[, "hucre"] }; boy yetmezse uzman bilgisi.
local function alanlari_ekle(yuk, agac, liste, gereken)
    if yuk:len() < gereken then
        agac:add_proto_expert_info(e_yuk, string.format("en az %d bayt bekleniyor, %d var",
                                                        gereken, yuk:len()))
        return false
    end
    for _, a in ipairs(liste) do
        local oge = agac:add(a[1], yuk(a[2], a[3]))
        if a[4] == "hucre" then
            oge:append_text(" " .. hucre(yuk(a[2], a[3]):uint()))
        end
    end
    return true
end

local function ad(tablo, v)
    return tablo[v] or tostring(v)
end

local function gorev_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, {
        { f.is_id, 0, 2 }, { f.is_epoch, 2, 2 }, { f.is_tur, 4, 1 }, { f.is_oncelik, 5, 1 },
        { f.is_urun, 6, 2 }, { f.is_kaynak, 8, 2, "hucre" }, { f.is_hedef, 10, 2, "hucre" },
        { f.is_kaynak_z, 12, 2 }, { f.is_hedef_z, 14, 2 }, { f.is_siparis, 16, 2 },
        { f.is_caps, 18, 2 }, { f.is_km, 20, 2 } }, 22) then
        return ""
    end
    return string.format(", is %d %s %s -> %s", yuk(0, 2):uint(), ad(IS_TUR, yuk(4, 1):uint()),
                         hucre(yuk(8, 2):uint()), hucre(yuk(10, 2):uint()))
end

local function ack_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.is_id, 0, 2 }, { f.is_epoch, 2, 2 }, { f.is_kabul, 4, 1 },
                                      { f.is_sonuc, 5, 1 } }, 6) then
        return ""
    end
    local s = string.format(", is %d %s", yuk(0, 2):uint(), ad(KABUL, yuk(4, 1):uint()))
    if yuk(4, 1):uint() == 0 then
        s = s .. " (" .. ad(IS_SONUC, yuk(5, 1):uint()) .. ")"
    end
    return s
end

local function done_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.is_id, 0, 2 }, { f.is_epoch, 2, 2 }, { f.is_sonuc, 4, 1 },
                                      { f.is_urun, 5, 2 } }, 7) then
        return ""
    end
    return string.format(", is %d %s", yuk(0, 2):uint(), ad(IS_SONUC, yuk(4, 1):uint()))
end

local function ilerleme_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.is_id, 0, 2 }, { f.is_epoch, 2, 2 }, { f.pr_adim, 4, 1 },
                                      { f.pr_islem, 5, 1 }, { f.pr_dugum, 6, 2, "hucre" },
                                      { f.pr_batarya, 8, 1 } }, 9) then
        return ""
    end
    return string.format(", is %d adim %d %s %s", yuk(0, 2):uint(), yuk(4, 1):uint(),
                         ad(ISLEM, yuk(5, 1):uint()), hucre(yuk(6, 2):uint()))
end

local function move_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.mv_urun, 0, 2 }, { f.mv_eylem, 2, 1 },
                                      { f.mv_dugum, 3, 2, "hucre" }, { f.mv_z, 5, 2 } }, 7) then
        return ""
    end
    return string.format(", urun %d %s %s z=%d", yuk(0, 2):uint(), ad(MOVE_EYLEM, yuk(2, 1):uint()),
                         hucre(yuk(3, 2):uint()), yuk(5, 2):int())
end

local function envanter_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.env_urun, 0, 2 }, { f.env_olay, 2, 1 },
                                      { f.env_dugum, 3, 2, "hucre" } }, 5) then
        return ""
    end
    return string.format(", urun %d %s %s", yuk(0, 2):uint(), ad(ENV_OLAY, yuk(2, 1):uint()),
                         hucre(yuk(3, 2):uint()))
end

local function siparis_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.sip_id, 0, 2 }, { f.sip_durum, 2, 1 }, { f.sip_adim, 3, 1 },
                                      { f.sip_neden, 4, 1 }, { f.sip_kargo, 5, 1 }, { f.sip_urun, 6, 2 },
                                      { f.sip_is, 8, 2 }, { f.sip_sku, 10, 1 } }, 11) then
        return ""
    end
    local s = string.format(", siparis %d %s %s", yuk(0, 2):uint(), ad(SIP_DURUM, yuk(2, 1):uint()),
                            ad(SIP_ADIM, yuk(3, 1):uint()))
    if yuk(4, 1):uint() ~= 0 then
        s = s .. " (" .. ad(SIP_NEDEN, yuk(4, 1):uint()) .. ")"
    end
    return s
end

-- ---- F5

local function mod_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.mod_depo, 0, 1 }, { f.mod_yeni, 1, 1 } }, 2) then
        return ""
    end
    return string.format(", depo %s %s", ad(DEPO, yuk(0, 1):uint()), ad(MOD, yuk(1, 1):uint()))
end

local function caps_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.caps_maske, 0, 2 } }, 2) then
        return ""
    end
    local m = yuk(0, 2):uint()
    return string.format(", maske 0x%04X %s", m, yetenekler(m))
end

local function genel_ack_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.ack_tip, 0, 1 }, { f.ack_kabul, 1, 1 }, { f.ack_robot, 2, 1 },
                                      { f.ack_neden, 3, 1 }, { f.ack_maske, 4, 2 } }, 6) then
        return ""
    end
    local m = yuk(4, 2):uint()
    return string.format(", %s %s robot %02X maske 0x%04X %s", ad(TIP, yuk(0, 1):uint()),
                         ad(ACK_KABUL, yuk(1, 1):uint()), yuk(2, 1):uint(), m, yetenekler(m))
end

-- ---- F6

local function ariza_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.ar_kod, 0, 1 }, { f.ar_batarya, 1, 1 }, { f.is_id, 2, 2 },
                                      { f.is_epoch, 4, 2 }, { f.is_urun, 6, 2 },
                                      { f.ar_dugum, 8, 2, "hucre" } }, 10) then
        return ""
    end
    local kod = yuk(0, 1):uint()
    return string.format(", %s is %d urun %d %s", kod == 0 and "ONARILDI" or ad(ARIZA, kod),
                         yuk(2, 2):uint(), yuk(6, 2):uint(), hucre(yuk(8, 2):uint()))
end

local function servis_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, { { f.sv_islem, 0, 1 }, { f.sv_robot, 1, 1 }, { f.sv_kod, 2, 1 },
                                      { f.sv_dugum, 4, 2, "hucre" } }, 6) then
        return ""
    end
    return string.format(", %s robot %02X %s %s", ad(SERVIS_ISLEM, yuk(0, 1):uint()), yuk(1, 1):uint(),
                         ad(ARIZA, yuk(2, 1):uint()), hucre(yuk(4, 2):uint()))
end

-- Olay argumanlari (docs/icd.md "Olay katalogu"), little-endian
local function olay_aciklama(ev, a)
    local function u8(i) return a(i, 1):uint() end
    local function u16(i) return a(i, 2):le_uint() end
    local function u32(i) return a(i, 4):le_uint() end
    local function i32(i) return a(i, 4):le_int() end
    if ev == 0x0001 then
        return string.format("reset %s, fault %s, ardisik %d%s, hash %08X", ad(RESET, u8(0)),
                             ad(FAULT_TIP, u8(1)), u8(2), u8(3) ~= 0 and ", SAFE" or "", u32(4))
    elseif ev == 0x0004 then
        return string.format("depo %s: %s -> %s", ad(DEPO, u8(0)), ad(MOD, u8(1)), ad(MOD, u8(2)))
    elseif ev == 0x0005 then
        return "kaynak " .. ad(ESTOP_KAYNAK, u8(0))
    elseif ev == 0x0007 then
        return string.format("art arda %d fault", u8(0))
    elseif ev == 0x0008 or ev == 0x0009 then
        return string.format("robot %02X maske 0x%04X %s", u8(0), u16(2), yetenekler(u16(2)))
    elseif ev == 0x000A then
        return string.format("%s PC %08X LR %08X CFSR %08X satir %d", ad(FAULT_TIP, u8(0)), u32(4),
                             u32(8), u32(12), u32(16))
    elseif ev == 0x000B then
        return string.format("maske %08X", u32(0))
    elseif ev == 0x000C then
        return ad(ENJEKSIYON, u8(0))
    elseif ev == 0x000D then
        return string.format("%d kayit", u16(0))
    elseif ev == 0x0010 then
        return string.format("siparis %d %s %d km", u16(0), ad(SKU, u8(2)), u16(4))
    elseif ev == 0x0011 then
        return string.format("siparis %d %s (%s) %d s", u16(0), ad(SIP_DURUM, u8(2)), ad(SIP_NEDEN, u8(3)),
                             u16(4))
    elseif ev == 0x0012 then
        return string.format("is %d/%d -> robot %02X %s %s", u16(0), u16(2), u8(4), ad(IS_TUR, u8(5)),
                             ad(ONCELIK, u8(6)))
    elseif ev == 0x0013 or ev == 0x0014 then
        return string.format("is %d/%d robot %02X %s", u16(0), u16(2), u8(4), ad(IS_SONUC, u8(5)))
    elseif ev == 0x0015 then
        return string.format("is %d askiya, lehine %d, robot %02X", u16(0), u16(2), u8(4))
    elseif ev == 0x0020 then
        if u8(1) == 0 then
            return string.format("robot %02X geri dondu", u8(0))
        end
        return string.format("robot %02X %s %s hb %d ms is %d", u8(0), ad(TESPIT, u8(1)), ad(ARIZA, u8(2)),
                             u16(4), u16(6))
    elseif ev == 0x0021 then
        return string.format("is %d/%d robot %02X -> %02X %d ms %s devir %d", u16(0), u16(2), u8(4), u8(5),
                             u16(6), ad(IS_TUR, u8(8)), u8(9))
    elseif ev == 0x0024 then
        if u8(0) == 0 then
            return string.format("ONARILDI (%s) %s is %d/%d urun %d", ad(ONARAN, u8(8)), ad(DURUM, u8(1)),
                                 u16(2), u16(4), u16(6))
        end
        return string.format("%s %s is %d/%d urun %d", ad(ARIZA, u8(0)), ad(DURUM, u8(1)), u16(2), u16(4),
                             u16(6))
    elseif ev == 0x0025 then
        return string.format("%s robot %02X %s %.1f s %s", ad(SERVIS_ISLEM, u8(0)), u8(1), ad(ARIZA, u8(2)),
                             u16(4) / 10, hucre(a(6, 2):le_uint()))
    elseif ev == 0x0022 then
        return string.format("is %d epoch %d robot %02X", u16(0), u16(2), u8(4))
    elseif ev == 0x0023 then
        return string.format("(%d, %d, %d) mm %s %%%d is %d", i32(0), i32(4), i32(8), ad(DURUM, u8(12)),
                             u8(13), u16(14))
    elseif ev == 0x0040 or ev == 0x0041 then
        -- F7 posta kutusu (modbus_srv.c): toplam etiket hatasi / replay sayisi
        return string.format("posta kutusu, toplam %d", u32(0))
    end
    return ""
end

local LOG_KAYIT = 32

local function log_coz(yuk, agac)
    if not alanlari_ekle(yuk, agac, {}, 2) then
        return ""
    end
    local ba = agac:add(f.log_bayrak, yuk(0, 1))
    ba:add(f.log_replay, yuk(0, 1))
    ba:add(f.log_son, yuk(0, 1))
    local na = agac:add(f.log_n, yuk(1, 1))
    local n = yuk(1, 1):uint()
    local sigan = math.floor((yuk:len() - 2) / LOG_KAYIT)
    if yuk:len() ~= 2 + n * LOG_KAYIT then
        na:add_proto_expert_info(e_log_n, string.format("N %d: yuk %d bayt olmali, %d bayt", n,
                                                         2 + n * LOG_KAYIT, yuk:len()))
        n = math.min(n, sigan)
    end
    local ilk, son, bozuk = nil, nil, 0
    for i = 0, n - 1 do
        local k = yuk(2 + i * LOG_KAYIT, LOG_KAYIT)
        local seq = k(4, 2):le_uint()
        local src = k(6, 1):uint()
        local ev = k(8, 2):le_uint()
        local alt = agac:add(k, string.format("#%d %s %-5s %s %s", seq, ad(LOG_KAYNAK, src),
                                              ad(LOG_SEVIYE, k(7, 1):uint()),
                                              OLAY[ev] or string.format("0x%04X", ev),
                                              olay_aciklama(ev, k(10, 20))))
        alt:add_le(f.log_ts, k(0, 4))
        alt:add_le(f.log_seq, k(4, 2))
        alt:add(f.log_src, k(6, 1))
        alt:add(f.log_level, k(7, 1))
        alt:add_le(f.log_event, k(8, 2))
        alt:add(f.log_args, k(10, 20))
        local ca = alt:add_le(f.log_crc, k(30, 2))
        local hesap = crc16(k(0, 30):bytes())
        if hesap ~= k(30, 2):le_uint() then
            ca:add_proto_expert_info(e_log_crc, string.format("kayitta 0x%04X, hesaplanan 0x%04X",
                                                               k(30, 2):le_uint(), hesap))
            bozuk = bozuk + 1
        end
        ilk = ilk or seq
        son = seq
    end
    local bayrak = yuk(0, 1):uint()
    local s = string.format(", %d kayit", n)
    if ilk then
        s = s .. string.format(" seq %d..%d", ilk, son)
    end
    if band(bayrak, 0x01) ~= 0 then
        s = s .. " REPLAY"
    end
    if band(bayrak, 0x02) ~= 0 then
        s = s .. " SON"
    end
    if bozuk > 0 then
        s = s .. string.format(" [%d kayit CRC hatali]", bozuk)
    end
    return s
end

local YUK_COZUCU = { [0x01] = heartbeat_coz, [0x02] = telemetri_coz, [0x7F] = estop_coz,
                     [0x20] = gorev_coz, [0x21] = ack_coz, [0x22] = done_coz, [0x23] = ilerleme_coz,
                     [0x30] = move_coz, [0x60] = envanter_coz, [0x11] = siparis_coz,
                     [0x40] = mod_coz, [0x41] = caps_coz, [0x51] = ariza_coz, [0x52] = servis_coz, [0x80] = genel_ack_coz,
                     [0x90] = log_coz }

---------------------------------------------------------------------------
-- Ana cozucu
---------------------------------------------------------------------------
local function dugum_adi(v)
    return DUGUM[v] or string.format("%02X", v)
end

function hangar.dissector(tvb, pinfo, tree)
    local boy = tvb:len()
    if boy < BASLIK + CRC_BOYU or tvb(0, 2):uint() ~= 0xA55A then
        return 0        -- HANGAR cercevesi degil: UDP'ye birak
    end

    pinfo.cols.protocol = "HANGAR"

    local tip = tvb(3, 1):uint()
    local src = tvb(4, 1):uint()
    local dst = tvb(5, 1):uint()
    local bayrak = tvb(6, 1):uint()
    local sira = tvb(8, 2):uint()
    local ln = tvb(10, 2):uint()
    local auth = band(bayrak, 0x01) ~= 0
    local beklenen = BASLIK + ln + CRC_BOYU + (auth and ETIKET or 0)
    local tip_adi = TIP[tip] or string.format("TYPE 0x%02X", tip)

    local agac = tree:add(hangar, tvb(0, math.min(boy, beklenen)),
                          string.format("HANGAR-3 Bus, %s, %s -> %s, SEQ %d", tip_adi,
                                        dugum_adi(src), dugum_adi(dst), sira))
    agac:add(f.sync, tvb(0, 2))
    local ver = agac:add(f.ver, tvb(2, 1))
    if tvb(2, 1):uint() ~= 0x02 then
        ver:add_proto_expert_info(e_ver)
    end
    agac:add(f.type, tvb(3, 1))
    agac:add(f.src, tvb(4, 1))
    agac:add(f.dst, tvb(5, 1))
    local fa = agac:add(f.flags, tvb(6, 1))
    fa:add(f.flags_auth, tvb(6, 1))
    fa:add(f.flags_ackreq, tvb(6, 1))
    agac:add(f.rsv, tvb(7, 1))
    agac:add(f.seq, tvb(8, 2))
    local la = agac:add(f.len, tvb(10, 2))

    local bilgi = string.format("%s %s -> %s SEQ %d", tip_adi, dugum_adi(src), dugum_adi(dst), sira)

    if boy ~= beklenen then
        la:add_proto_expert_info(e_boy, string.format("LEN %d: cerceve %d bayt olmali, paket %d bayt",
                                                      ln, beklenen, boy))
        pinfo.cols.info:set(bilgi .. " [LEN hatali]")
        return boy
    end

    local yuk = tvb(BASLIK, ln)
    if ln > 0 then
        local ya = agac:add(f.payload, yuk)
        local cozucu = YUK_COZUCU[tip]
        if cozucu then
            bilgi = bilgi .. cozucu(yuk, ya)
        end
    end

    local crc_aralik = tvb(BASLIK + ln, CRC_BOYU)
    local hesap = crc16(tvb(2, 10 + ln):bytes())
    local ca = agac:add(f.crc, crc_aralik)
    if hesap ~= crc_aralik:uint() then
        ca:add_proto_expert_info(e_crc, string.format("CRC hatali: cercevede 0x%04X, hesaplanan 0x%04X",
                                                      crc_aralik:uint(), hesap))
        agac:add(f.crc_hesap, crc_aralik, hesap):set_generated()
        bilgi = bilgi .. " [CRC hatali]"
    end
    if auth then
        agac:add(f.tag, tvb(BASLIK + ln + CRC_BOYU, ETIKET))
    end

    pinfo.cols.info:set(bilgi)
    return boy
end

---------------------------------------------------------------------------
-- F7 guvenli posta kutusu (Modbus TCP uzerinde; postdissector)
--   istek: FC16, HR 1000 = boy, 1001-1070 = cerceve (buyuk uclu paketli)
--   yanit: FC04 ile IN 2000 = boy, 2001-2071 = cerceve
--   cerceve: VER 01 | DIR (01 istek, 02 yanit) | CTR (4) | SIFRELI | TAG (16)
---------------------------------------------------------------------------
local posta = Proto("hangar_posta", "HANGAR-3 posta kutusu (F7)")
local POSTA_YON = { [1] = "istek (GUI -> MCU)", [2] = "yanit (MCU -> GUI)" }
local fp = posta.fields
fp.boy     = ProtoField.uint16("hangar_posta.boy", "Boy (HR 1000 / IN 2000)", base.DEC)
fp.ver     = ProtoField.uint8("hangar_posta.ver", "VER", base.HEX)
fp.yon     = ProtoField.uint8("hangar_posta.yon", "DIR", base.HEX, POSTA_YON)
fp.ctr     = ProtoField.uint32("hangar_posta.ctr", "CTR (sayac)", base.DEC)
fp.sifreli = ProtoField.bytes("hangar_posta.sifreli", "Sifreli metin (AES-128-GCM)")
fp.etiket  = ProtoField.bytes("hangar_posta.etiket", "TAG (GCM)")
fp.ilk     = ProtoField.framenum("hangar_posta.ilk", "Ilk goruldugu cerceve")
fp.tekrar  = ProtoField.none("hangar_posta.tekrar", "Ayni istegin tekrari")

local e_tekrar = ProtoExpert.new("hangar_posta.tekrar.uyari", "Ayni posta kutusu istegi tekrar gonderildi (replay)",
                                 expert.group.SECURITY, expert.severity.WARN)
local e_posta_boy = ProtoExpert.new("hangar_posta.boy.bad", "Posta kutusu cercevesi bicimsiz (boy / VER / DIR)",
                                    expert.group.MALFORMED, expert.severity.WARN)
posta.experts = { e_tekrar, e_posta_boy }

local m_fc     = Field.new("modbus.func_code")
local m_ref    = Field.new("modbus.reference_num")
local m_regnum = Field.new("modbus.regnum16")
local m_regval = Field.new("modbus.regval_uint16")

local POSTA_HR, POSTA_IN = 1000, 2000
local POSTA_ASGARI, POSTA_AZAMI = 6 + 1 + 16, 6 + 118 + 16
local gorulen = {}          -- istek baytlari (hex) -> ilk cerceve numarasi

function posta.init()
    gorulen = {}
end

-- regs[1] = boy, regs[2..] = paketli baytlar; tam degilse nil
local function posta_baytlari(regs)
    local n = regs[1]
    if n == nil or (#regs - 1) * 2 < n then
        return nil, n
    end
    local ba = ByteArray.new()
    ba:set_size(n)
    for i = 0, n - 1 do
        local w = regs[2 + math.floor(i / 2)]
        ba:set_index(i, (i % 2 == 0) and rshift(w, 8) or band(w, 0xFF))
    end
    return ba, n
end

function posta.dissector(tvb, pinfo, tree)
    local fc = { m_fc() }
    if #fc == 0 then
        return
    end
    local ref = { m_ref() }
    local regnum = { m_regnum() }
    local degerler = { m_regval() }
    local yon_beklenen
    if fc[1].value == 16 and #ref > 0 and ref[1].value == POSTA_HR and #degerler > 1 then
        yon_beklenen = 1
    elseif fc[1].value == 4 and #regnum > 0 and regnum[1].value == POSTA_IN and #degerler > 1 then
        yon_beklenen = 2
    else
        return
    end
    local regs = {}
    for i, v in ipairs(degerler) do
        regs[i] = v.value
    end
    local ba, n = posta_baytlari(regs)
    local agac = tree:add(posta, string.format("HANGAR-3 posta kutusu (F7), %s", POSTA_YON[yon_beklenen]))
    if n == 0 then
        agac:append_text(": bos (henuz yanit yok)")
        return
    end
    if ba == nil then
        agac:append_text(string.format(": boy %d, okunan register yetmiyor (kismi okuma)", n or 0))
        return
    end
    local t = ba:tvb("Posta kutusu cercevesi")
    agac:add(fp.boy, t(0, n), n):set_generated()
    if n < POSTA_ASGARI or n > POSTA_AZAMI or t(0, 1):uint() ~= 0x01 or t(1, 1):uint() ~= yon_beklenen then
        agac:add_proto_expert_info(e_posta_boy)
        return
    end
    agac:add(fp.ver, t(0, 1))
    agac:add(fp.yon, t(1, 1))
    agac:add(fp.ctr, t(2, 4))
    agac:add(fp.sifreli, t(6, n - 6 - 16))
    agac:add(fp.etiket, t(n - 16, 16))
    local ctr = t(2, 4):uint()
    local bilgi = string.format(" [posta %s CTR %d]", yon_beklenen == 1 and "istek" or "yanit", ctr)

    if yon_beklenen == 1 then
        local anahtar = tostring(ba)
        if not pinfo.visited and gorulen[anahtar] == nil then
            gorulen[anahtar] = pinfo.number
        end
        local ilk = gorulen[anahtar]
        if ilk ~= nil and ilk ~= pinfo.number then
            agac:add(fp.ilk, ilk):set_generated()
            local ta = agac:add(fp.tekrar, t(0, n))
            ta:set_generated()
            ta:add_proto_expert_info(e_tekrar, string.format("Ayni istek ilk olarak %d. cercevede (CTR %d)", ilk, ctr))
            bilgi = bilgi .. " [TEKRAR]"
        end
    end
    pinfo.cols.info:append(bilgi)
end

register_postdissector(posta, true)

local udp_portlari = DissectorTable.get("udp.port")
for _, port in ipairs({ 5001, 5002, 5003 }) do
    udp_portlari:add(port, hangar)
end
