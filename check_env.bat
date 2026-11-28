@echo off
setlocal enabledelayedexpansion
echo === firmware toolchain ===
set "TC1=%LOCALAPPDATA%\arm-gcc\arm-gnu-toolchain-13.3.rel1-mingw-w64-i686-arm-none-eabi\bin\arm-none-eabi-gcc.exe"
set "TC2=%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin\arm-none-eabi-gcc.exe"
if exist "%TC1%" (echo [ok] arm-none-eabi-gcc %TC1% & "%TC1%" -dumpversion) else if exist "%TC2%" (echo [ok] arm-none-eabi-gcc %TC2% & "%TC2%" -dumpversion) else (where arm-none-eabi-gcc >nul 2>&1 && (echo [ok] arm-none-eabi-gcc on PATH & arm-none-eabi-gcc -dumpversion) || echo [MISSING] arm-none-eabi-gcc)
echo.
echo === build tools ===
where cmake >nul 2>&1 && (for /f "delims=" %%v in ('cmake --version') do (echo [ok] %%v & goto :cmok)) || echo [MISSING] cmake
:cmok
where ninja >nul 2>&1 && (for /f "delims=" %%v in ('ninja --version') do (echo [ok] ninja %%v)) || echo [MISSING] ninja
echo.
echo === host compiler (needed only by firmware/tests/sim) ===
where gcc >nul 2>&1 && (for /f "delims=" %%v in ('gcc --version') do echo [ok] %%v) || echo [MISSING] gcc
where clang >nul 2>&1 && (clang --version | findstr /r ".") || echo [MISSING] clang
where zig >nul 2>&1 && (zig version) || echo [MISSING] zig
echo.
echo === runtime ===
where python >nul 2>&1 && (python --version) || echo [MISSING] python
where node >nul 2>&1 && (node --version) || echo [MISSING] node
where java >nul 2>&1 && (java -version 2>&1 | findstr /r ".") || echo [MISSING] java
echo.
echo === radio on serial ===
powershell -NoProfile -Command "Get-CimInstance Win32_SerialPort | ForEach-Object { $_.DeviceID + '  ' + $_.Description }" 2>nul
echo.
echo firmware build needs: arm-none-eabi-gcc + cmake + ninja.
echo host sim additionally needs: gcc/clang/zig.
pause