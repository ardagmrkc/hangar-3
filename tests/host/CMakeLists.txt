# HANGAR-3 host birim testleri (Unity + CMake)
#
# Donanimdan bagimsiz uygulama modulleri (firmware/App) PC'de derlenip test
# edilir; karta yalnizca burada gecmis kod gider. Kullanim:
#
#   cmake -S tests/host -B build/host -G Ninja
#   cmake --build build/host
#   ctest --test-dir build/host --output-on-failure
#
# Secenekler:
#   -DHNG_SANITIZE=ON   AddressSanitizer + UBSan (Linux/macOS; CI'da acik)
#   -DHNG_COVERAGE=ON   gcov kapsama bilgisi (CI'da gcovr ile raporlanir)

cmake_minimum_required(VERSION 3.20)
project(hangar3_host_tests LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(HNG_SANITIZE "AddressSanitizer ve UBSan ile derle" OFF)
option(HNG_COVERAGE "gcov kapsama bilgisiyle derle" OFF)

set(HNG_APP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/App)

# Uygulama kodu: dokumandaki statik analiz kurali (-Wall -Wextra -Werror
# -Wconversion), ek olarak isaret donusumu ve pedantic.
set(HNG_SIKI_UYARILAR -Wall -Wextra -Werror -Wconversion -Wsign-conversion -Wpedantic)
# Test kodu: uyarilar yine hata, ama Unity makrolari -Wconversion'a uygun degil.
set(HNG_TEST_UYARILARI -Wall -Wextra -Werror)

set(HNG_EK_DERLEME "")
set(HNG_EK_BAGLAMA "")
if(HNG_SANITIZE)
    list(APPEND HNG_EK_DERLEME -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    list(APPEND HNG_EK_BAGLAMA -fsanitize=address,undefined)
endif()
if(HNG_COVERAGE)
    list(APPEND HNG_EK_DERLEME --coverage -O0)
    list(APPEND HNG_EK_BAGLAMA --coverage)
endif()

# ---- Unity v2.7.0 (degistirilmeden kopyalandi, tests/host/unity) ----------
add_library(unity STATIC unity/unity.c)
target_include_directories(unity PUBLIC unity)
target_compile_options(unity PRIVATE ${HNG_EK_DERLEME})

# ---- TF-PSA-Crypto 1.3.0 (F7; degistirilmeden kopyalandi) ------------------
# Yalnizca kutuphane kaynaklari; yapilandirma firmware/App/sec/
# hng_kripto_config.h (kartla ayni). Kutuphane kodu kendi uyari kurallarina
# tabidir, -Werror uygulanmaz; basliklari SYSTEM olarak eklenir.
set(HNG_TFPSA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/Middlewares/TF-PSA-Crypto)
file(GLOB HNG_TFPSA_KAYNAK
    ${HNG_TFPSA_DIR}/core/*.c
    ${HNG_TFPSA_DIR}/drivers/builtin/src/*.c
    ${HNG_TFPSA_DIR}/extras/*.c
    ${HNG_TFPSA_DIR}/platform/*.c
    ${HNG_TFPSA_DIR}/utilities/*.c
)
# kripto_host.c: kutuphanenin cagirdigi entropi kaynagi (PC); kutuphaneyle
# ayni arsivde olmali (statik baglamada geriye donulmez).
add_library(tfpsa STATIC ${HNG_TFPSA_KAYNAK} kripto_host.c)
target_compile_definitions(tfpsa PUBLIC TF_PSA_CRYPTO_CONFIG_FILE="hng_kripto_config.h")
target_include_directories(tfpsa SYSTEM PUBLIC
    ${HNG_APP_DIR}/sec
    ${HNG_TFPSA_DIR}/include
    ${HNG_TFPSA_DIR}/drivers/builtin/include
    ${HNG_TFPSA_DIR}/drivers/pqcp/include
)
target_include_directories(tfpsa PRIVATE
    ${HNG_TFPSA_DIR}/core
    ${HNG_TFPSA_DIR}/dispatch
    ${HNG_TFPSA_DIR}/extras
    ${HNG_TFPSA_DIR}/drivers/builtin/src
    ${HNG_TFPSA_DIR}/platform
    ${HNG_TFPSA_DIR}/utilities
)
target_compile_options(tfpsa PRIVATE ${HNG_EK_DERLEME})

# ---- Uygulama modulleri (firmware/App, donanimdan bagimsiz olanlar) --------
#   proto/  frame, crc16, hangar_types.h     (F1)
#   fleet/  robot.h, fleet_gen               (F2)
#           kinematik, yol, davranis         (F3)
#           harita, rezervasyon              (F4)
#   dispatch/ envanter, is_tablosu, siparis_agaci, dispatcher (F4;
#           dispatcher_gorevi.c firmware'e ozgu)
#   net/    regmap, modbus_pdu, policer      (F2; modbus_srv.c firmware'e ozgu)
#           telemetri, bus                   (F3; bus_router.c, net_tx.c firmware'e ozgu)
#   diag/   reset_nedeni                     (F2; kilit.c firmware'e ozgu)
#           fault_kayit, log_kayit, wdg      (F5; fault.c, logger.c, wdg_mgr.c,
#           enjeksiyon.c firmware'e ozgu)
#   safety/ modlar                           (F5; safety.c firmware'e ozgu)
#   sec/    kripto                           (F7; kripto_rng.c firmware'e ozgu,
#           PC'de kripto_host.c; kripto_cryp.c (CRYP, DWT) firmware'e
#           ozgu, PC'de kripto_cryp_host.c)
# Firmware'e ozgu kilit ve otobus yerine PC uygulamalari baglanir:
#   kilit_host.c (kilit.h), bus_host.c (bus_router.h: bus_gonder),
#   log_host.c (log_kayit.h: log_olay), olcum_host.c (bfs_olcum.h: F8 BFS
#   sayaclari)
# dunya_host.c: robot gorevleri + Dispatcher + BusRouter tek is parcaciginda
add_library(hng_app STATIC
    ${HNG_APP_DIR}/proto/crc16.c
    ${HNG_APP_DIR}/proto/frame.c
    ${HNG_APP_DIR}/fleet/fleet_gen.c
    ${HNG_APP_DIR}/fleet/kinematik.c
    ${HNG_APP_DIR}/fleet/yol.c
    ${HNG_APP_DIR}/fleet/plan_is.c
    ${HNG_APP_DIR}/fleet/planlayici.c
    ${HNG_APP_DIR}/fleet/davranis.c
    ${HNG_APP_DIR}/fleet/harita.c
    ${HNG_APP_DIR}/fleet/rezervasyon.c
    ${HNG_APP_DIR}/dispatch/envanter.c
    ${HNG_APP_DIR}/dispatch/is_tablosu.c
    ${HNG_APP_DIR}/dispatch/siparis_agaci.c
    ${HNG_APP_DIR}/dispatch/dispatcher.c
    ${HNG_APP_DIR}/net/regmap.c
    ${HNG_APP_DIR}/net/modbus_pdu.c
    ${HNG_APP_DIR}/net/policer.c
    ${HNG_APP_DIR}/net/telemetri.c
    ${HNG_APP_DIR}/net/bus.c
    ${HNG_APP_DIR}/diag/reset_nedeni.c
    ${HNG_APP_DIR}/diag/fault_kayit.c
    ${HNG_APP_DIR}/diag/log_kayit.c
    ${HNG_APP_DIR}/diag/wdg.c
    ${HNG_APP_DIR}/diag/wcet_cekirdek.c
    ${HNG_APP_DIR}/safety/modlar.c
    ${HNG_APP_DIR}/sec/kripto.c
    ${HNG_APP_DIR}/sec/oturum.c
    ${HNG_APP_DIR}/sec/posta_kutusu.c
    kripto_cryp_host.c
    kilit_host.c
    olcum_host.c
    log_host.c
    bus_host.c
    dunya_host.c
)
target_include_directories(hng_app PUBLIC
    ${HNG_APP_DIR}/proto
    ${HNG_APP_DIR}/fleet
    ${HNG_APP_DIR}/net
    ${HNG_APP_DIR}/diag
    ${HNG_APP_DIR}/dispatch
    ${HNG_APP_DIR}/safety
    ${HNG_APP_DIR}/sec
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(hng_app PUBLIC tfpsa)
# F7: on paylasimli anahtar secrets.h'den (.gitignore). Yoksa (CI) herkese
# acik ornek anahtar: simulator ve araclar da ayni ornegi kullanir.
if(NOT EXISTS ${HNG_APP_DIR}/sec/secrets.h)
    message(WARNING "firmware/App/sec/secrets.h yok: ornek anahtar (secrets.example.h) kullaniliyor")
    target_compile_definitions(hng_app PUBLIC HNG_ORNEK_ANAHTAR)
endif()
target_compile_options(hng_app PRIVATE ${HNG_SIKI_UYARILAR} ${HNG_EK_DERLEME})

# ---- Testler ---------------------------------------------------------------
enable_testing()

function(hng_test ad kaynak)
    add_executable(${ad} ${kaynak})
    target_link_libraries(${ad} PRIVATE hng_app unity)
    target_compile_options(${ad} PRIVATE ${HNG_TEST_UYARILARI} ${HNG_EK_DERLEME})
    target_link_options(${ad} PRIVATE ${HNG_EK_BAGLAMA})
    add_test(NAME ${ad} COMMAND ${ad})
endfunction()

hng_test(test_crc16 test_crc16.c)
hng_test(test_frame test_frame.c)
hng_test(test_fleet_gen test_fleet_gen.c)
hng_test(test_regmap test_regmap.c)
hng_test(test_modbus test_modbus.c)
hng_test(test_policer test_policer.c)
hng_test(test_reset_nedeni test_reset_nedeni.c)
hng_test(test_kinematik test_kinematik.c)
hng_test(test_yol test_yol.c)
hng_test(test_plan_is test_plan_is.c)
hng_test(test_davranis test_davranis.c)
hng_test(test_telemetri test_telemetri.c)
hng_test(test_harita test_harita.c)
hng_test(test_rezervasyon test_rezervasyon.c)
hng_test(test_envanter test_envanter.c)
hng_test(test_siparis_agaci test_siparis_agaci.c)
hng_test(test_dispatcher test_dispatcher.c)
hng_test(test_kilit test_kilit.c)
hng_test(test_senaryo test_senaryo.c)
hng_test(test_fault_kayit test_fault_kayit.c)
hng_test(test_log_kayit test_log_kayit.c)
hng_test(test_wdg test_wdg.c)
hng_test(test_modlar test_modlar.c)
hng_test(test_devir test_devir.c)
hng_test(test_kripto test_kripto.c)
hng_test(test_wcet test_wcet.c)
hng_test(test_posta test_posta.c)

# ---- Kartsiz Modbus TCP simulatoru (tools/modbus_test.py, GUI, NUnit) -------
# Testlerle ayni uygulama kodunu TCP (Modbus) ve UDP (telemetri, otobus
# aynasi) arkasinda calistirir; bkz. sim/modbus_sim.c
add_executable(modbus_sim sim/modbus_sim.c)
target_link_libraries(modbus_sim PRIVATE hng_app)
target_compile_options(modbus_sim PRIVATE ${HNG_TEST_UYARILARI} ${HNG_EK_DERLEME})
target_link_options(modbus_sim PRIVATE ${HNG_EK_BAGLAMA})
if(WIN32)
    target_link_libraries(modbus_sim PRIVATE ws2_32 winmm)
endif()
