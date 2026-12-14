@echo off
rem build_info.bat - BUILD_HASH uretir (F5). IAR derleme oncesi adimi
rem (nefes_led.ewp: Build Actions, pre-compile) her derlemede cagirir.
rem
rem Cikti: firmware\Core\Inc\build_info.h (repoda yok, .gitignore)
rem   #define HNG_BUILD_HASH 0x<git rev-parse --short=8 HEAD>UL
rem git yoksa ya da repo degilse 0. Deger degismediyse dosyaya dokunulmaz:
rem gereksiz yeniden derleme olmaz.
rem
rem IAR hangi dosyalari derleyecegine bu adimdan ONCE karar verir: dosya
rem eski bir degerle varken degisirse, bu derleme onu kullanan dosyalari
rem (main.c, modbus_srv.c) derlemez ve bir onceki ozeti gomer. Bu yuzden
rem deger degistiginde derleme hata koduyla durdurulur; ikinci derleme
rem dogru ozetle yapilir. Dosya hic yoksa (temiz klon) durdurulmaz: o
rem derlemede hepsi zaten derlenir.
setlocal
set "HASH=00000000"
for /f %%i in ('git -C "%~dp0.." rev-parse --short^=8 HEAD 2^>nul') do set "HASH=%%i"
set "DOSYA=%~dp0..\Core\Inc\build_info.h"
set "SATIR=#define HNG_BUILD_HASH 0x%HASH%UL"
set "VARDI=0"
if exist "%DOSYA%" (
    findstr /x /c:"%SATIR%" "%DOSYA%" >nul 2>&1 && exit /b 0
    set "VARDI=1"
)
> "%DOSYA%" echo /* Otomatik uretildi: firmware\EWARM\build_info.bat. Elle degistirmeyin. */
>>"%DOSYA%" echo #ifndef BUILD_INFO_H
>>"%DOSYA%" echo #define BUILD_INFO_H
>>"%DOSYA%" echo %SATIR%
>>"%DOSYA%" echo #endif
echo build_info.h: %HASH%
if "%VARDI%"=="1" (
    echo build_info.bat: BUILD_HASH %HASH% oldu. IAR bu derlemede eski degeri gomerdi;
    echo build_info.bat: derleme durduruldu, bir kez daha derleyin.
    exit /b 1
)
exit /b 0
