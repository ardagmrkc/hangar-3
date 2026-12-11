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
--
-- Kurulum: Wireshark > Help > About > Folders > "Personal Lua Plugins"
-- klasorune kopyalayin ve Analyze > Reload Lua Plugins (Ctrl+Shift+L).
-- Ya da: tshark -X lua_script:wireshark/hangar.lua -r yakalama.pcapng
--
-- Ornek filtreler:
--   hangar.type == 0x7f          E-STOP
--   hangar.src == 0x13           robot 0x13'un gonderdikleri
--   hangar.flags.auth == 1       kimlik dogrulamali cerceveler (F7)
--   hangar.crc.bad               CRC hatali cerceveler
--   hangar.robot.id == 0x1a && hangar.robot.z > 3000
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
    [0x51] = "FAULT_REPORT", [0x60] = "INVENTORY", [0x7F] = "ESTOP",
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

-- HEARTBEAT: durum, batarya, ariza, yedek
f.hb_durum   = ProtoField.uint8("hangar.hb.durum", "durum", base.DEC, DURUM)
f.hb_batarya = ProtoField.uint8("hangar.hb.batarya", "batarya (%)", base.DEC)
f.hb_ariza   = ProtoField.uint8("hangar.hb.ariza", "ariza kodu", base.DEC)

-- ESTOP: kapsam
f.estop_kapsam = ProtoField.uint8("hangar.estop.kapsam", "kapsam", base.HEX, ESTOP_KAPSAM)

local e_crc = ProtoExpert.new("hangar.crc.bad", "CRC hatali",
                              expert.group.CHECKSUM, expert.severity.ERROR)
local e_boy = ProtoExpert.new("hangar.len.bad", "LEN paket boyuyla uyusmuyor",
                              expert.group.MALFORMED, expert.severity.ERROR)
local e_ver = ProtoExpert.new("hangar.ver.bad", "Bilinmeyen surum (VER 02 bekleniyor)",
                              expert.group.PROTOCOL, expert.severity.WARN)
local e_tlm = ProtoExpert.new("hangar.telemetry.bad", "TELEMETRY yuku 26'nin kati degil",
                              expert.group.MALFORMED, expert.severity.ERROR)
hangar.experts = { e_crc, e_boy, e_ver, e_tlm }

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
    return string.format(", %s %%%d", DURUM[yuk(0, 1):uint()] or "?", yuk(1, 1):uint())
end

local function estop_coz(yuk, agac)
    if yuk:len() < 1 then
        return ""
    end
    agac:add(f.estop_kapsam, yuk(0, 1))
    return ", " .. (ESTOP_KAPSAM[yuk(0, 1):uint()] or string.format("kapsam %02X", yuk(0, 1):uint()))
end

local YUK_COZUCU = { [0x01] = heartbeat_coz, [0x02] = telemetri_coz, [0x7F] = estop_coz }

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

local udp_portlari = DissectorTable.get("udp.port")
for _, port in ipairs({ 5001, 5002, 5003 }) do
    udp_portlari:add(port, hangar)
end
