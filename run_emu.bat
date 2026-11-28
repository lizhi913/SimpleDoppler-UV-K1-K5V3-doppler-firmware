@echo off
rem ===========================================================
rem  Double-click: add PATH -> build sim_gui.exe -> open window
rem  Closing the window ends this console. branch exp/paste-63-doppler
rem  Control channel: 127.0.0.1:8720 (text lines, see sim_gui.c)
rem ===========================================================
setlocal
set "ROOT=%~dp0"
set "SIM=%ROOT%firmware\tests\sim"
set "EXE=%SIM%\out\gui\sim_gui.exe"

rem Host gcc (WinLibs UCRT). gui_build.py finds it by itself if this is wrong.
set "MINGW=C:\Users\13766\AppData\Local\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin"
if exist "%MINGW%\gcc.exe" set "PATH=%MINGW%;%PATH%"

where python >nul 2>nul
if errorlevel 1 (
    echo [emu] python not found in PATH
    pause
    exit /b 1
)

echo [emu] building ^(no-op when sources are unchanged^) ...
python "%SIM%\gui_build.py"
if errorlevel 1 (
    echo [emu] build FAILED - see errors above
    pause
    exit /b 1
)

if not exist "%EXE%" (
    echo [emu] missing %EXE%
    pause
    exit /b 1
)

echo [emu] opening window - close it to exit. control port 8720
start /wait "" "%EXE%"
echo [emu] window closed
endlocal
