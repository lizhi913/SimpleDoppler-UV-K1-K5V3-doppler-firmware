@echo off
setlocal
cd /d "%~dp0"
rem gate.bat -- Windows entry for gate.sh, the single repo gate.
rem Exit codes: 0 green, 1 red (a step failed), 2 yellow (skips/warnings).
rem Args are passed through: gate.bat --only 2,4   |   gate.bat --list
set "BASH="
where bash >nul 2>&1 && set "BASH=bash"
if not defined BASH if exist "%ProgramFiles%\Git\bin\bash.exe" set "BASH=%ProgramFiles%\Git\bin\bash.exe"
if not defined BASH if exist "%ProgramFiles%\Git\usr\bin\bash.exe" set "BASH=%ProgramFiles%\Git\usr\bin\bash.exe"
if not defined BASH if exist "%ProgramFiles(x86)%\Git\bin\bash.exe" set "BASH=%ProgramFiles(x86)%\Git\bin\bash.exe"
if not defined BASH if exist "%LOCALAPPDATA%\Programs\Git\bin\bash.exe" set "BASH=%LOCALAPPDATA%\Programs\Git\bin\bash.exe"
if not defined BASH (
  echo [gate] bash.exe not found ^(Git for Windows missing or not on PATH^)
  echo [gate] the gate did NOT run -- exit 2
  exit /b 2
)
"%BASH%" "%~dp0gate.sh" %*
set "RC=%ERRORLEVEL%"
exit /b %RC%
