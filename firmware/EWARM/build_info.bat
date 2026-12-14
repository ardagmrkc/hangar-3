@echo off
rem build_info.bat - BUILD_HASH uretir (F5). IAR derleme oncesi adimi
rem (nefes_led.ewp: Build Actions, pre-compile) her derlemede cagirir.
rem
rem Cikti: firmware\Core\Inc\build_info.h (repoda yok, .gitignore)
rem   #define HNG_BUILD_HASH 0x<git rev-parse --short=8 HEAD>UL
rem git yoksa ya da repo degilse 0. Deger degismediyse dosyaya dokunulmaz:
rem gereksiz yeniden derleme olmaz.
setlocal
set "HASH=00000000"
for /f %%i in ('git -C "%~dp0.." rev-parse --short^=8 HEAD 2^>nul') do set "HASH=%%i"
set "DOSYA=%~dp0..\Core\Inc\build_info.h"
set "SATIR=#define HNG_BUILD_HASH 0x%HASH%UL"
if exist "%DOSYA%" (
    findstr /x /c:"%SATIR%" "%DOSYA%" >nul 2>&1 && exit /b 0
)
> "%DOSYA%" echo /* Otomatik uretildi: firmware\EWARM\build_info.bat. Elle degistirmeyin. */
>>"%DOSYA%" echo #ifndef BUILD_INFO_H
>>"%DOSYA%" echo #define BUILD_INFO_H
>>"%DOSYA%" echo %SATIR%
>>"%DOSYA%" echo #endif
echo build_info.h: %HASH%
exit /b 0
