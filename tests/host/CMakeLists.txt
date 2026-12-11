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

# ---- proto modulu: frame, crc16, hangar_types.h ---------------------------
add_library(hng_proto STATIC
    ${HNG_APP_DIR}/proto/crc16.c
    ${HNG_APP_DIR}/proto/frame.c
)
target_include_directories(hng_proto PUBLIC ${HNG_APP_DIR}/proto)
target_compile_options(hng_proto PRIVATE ${HNG_SIKI_UYARILAR} ${HNG_EK_DERLEME})

# ---- Testler ---------------------------------------------------------------
enable_testing()

function(hng_test ad kaynak)
    add_executable(${ad} ${kaynak})
    target_link_libraries(${ad} PRIVATE hng_proto unity)
    target_compile_options(${ad} PRIVATE ${HNG_TEST_UYARILARI} ${HNG_EK_DERLEME})
    target_link_options(${ad} PRIVATE ${HNG_EK_BAGLAMA})
    add_test(NAME ${ad} COMMAND ${ad})
endfunction()

hng_test(test_crc16 test_crc16.c)
hng_test(test_frame test_frame.c)
