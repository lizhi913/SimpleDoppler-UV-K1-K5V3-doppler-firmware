@echo off
rem ============================================================
rem  build firmware (7.0 / Fusion preset). double-click is enough.
rem  toolchain search order:
rem    1) %USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin   (already on this PC)
rem    2) %LOCALAPPDATA%\arm-gcc\arm-gnu-toolchain-*\bin                    (run setup_toolchain.bat)
rem    3) arm-none-eabi-gcc already on PATH
rem ============================================================
setlocal enabledelayedexpansion
set ROOT=%~dp0
set PIO=%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin

if exist "%PIO%\arm-none-eabi-gcc.exe" set TC=%PIO%
if not defined TC (for /d %%d in ("%LOCALAPPDATA%\arm-gcc\arm-gnu-toolchain-*") do if exist "%%d\bin\arm-none-eabi-gcc.exe" set TC=%%d\bin)
if not defined TC (where arm-none-eabi-gcc >nul 2>&1 && set TC=PATH)

if not defined TC (
  echo [x] no ARM toolchain found
  echo     run setup_toolchain.bat once, or install PlatformIO
  pause & exit /b 1
)

if not "%TC%"=="PATH" set PATH=%TC%;%PATH%
echo [i] toolchain: %TC%
arm-none-eabi-gcc --version | findstr /i "arm-none-eabi"
cmake --version | findstr /r "[0-9]\.[0-9]"

cd /d "%ROOT%firmware"
echo.
echo === configure ===
cmake --fresh --preset Fusion
if errorlevel 1 goto :err
echo.
echo === build ===
cmake --build --preset Fusion -j
if errorlevel 1 goto :err

echo.
echo === artifacts ===
for %%f in (build\Fusion\*.bin) do echo   %%~ff  %%~zf bytes
echo.
echo [ok] BUILD SUCCEEDED - flash build\Fusion\f4hwn.fusion.bin
pause
exit /b 0

:err
echo.
echo [x] BUILD FAILED - copy every line containing "error" and send to lead
pause
exit /b 1
