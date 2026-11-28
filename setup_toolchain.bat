@echo off
rem ============================================================
rem  one-time: install ARM GNU toolchain (no admin needed)
rem  puts it in %LOCALAPPDATA%\arm-gcc , adds nothing to PATH permanently
rem ============================================================
setlocal
set DEST=%LOCALAPPDATA%\arm-gcc
set ZIP=%DEST%\arm-gcc.zip
set URL=https://developer.arm.com/-/media/Files/downloads/gnu/13.3.rel1/binrel/arm-gnu-toolchain-13.3.rel1-mingw-w64-i686-arm-none-eabi.zip

where arm-none-eabi-gcc >nul 2>&1 && (echo [ok] toolchain already on PATH & exit /b 0)

if exist "%DEST%\arm-gnu-toolchain-13.3.rel1-mingw-w64-i686-arm-none-eabi\bin\arm-none-eabi-gcc.exe" (
  echo [ok] toolchain already extracted in %DEST%
  exit /b 0
)

if not exist "%DEST%" mkdir "%DEST%"
echo [1/2] downloading ~130MB from developer.arm.com ...
curl -L --retry 3 -C - -o "%ZIP%" "%URL%"
if errorlevel 1 (echo [x] download failed & exit /b 1)
echo [2/2] extracting ...
tar -xf "%ZIP%" -C "%DEST%"
if errorlevel 1 (echo [x] extract failed & exit /b 1)
del /q "%ZIP%"
echo [ok] done: %DEST%\arm-gnu-toolchain-13.3.rel1-mingw-w64-i686-arm-none-eabi\bin
