@echo off
chcp 65001 >nul
setlocal EnableExtensions
title 多普勒仿真 · 一键看屏
cd /d "%~dp0"

rem ============================================================
rem  双击就能跑：编仿真 -^> 跑全部场景 -^> 出 HTML 报告 -^> 开浏览器
rem  跑不通就把缺的东西打在屏上，不猜。
rem ============================================================

rem ---- 宿主 gcc（WinLibs）进 PATH：仿真桩要它，不然编不动 ----
set "GCCBIN=C:\Users\13766\AppData\Local\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin"
if exist "%GCCBIN%\gcc.exe" set "PATH=%GCCBIN%;%PATH%"

rem ---- bash：build.sh 要用它跑 ----
set "BASH="
if exist "%ProgramFiles%\Git\bin\bash.exe" set "BASH=%ProgramFiles%\Git\bin\bash.exe"
if not defined BASH if exist "%ProgramFiles%\Git\usr\bin\bash.exe" set "BASH=%ProgramFiles%\Git\usr\bin\bash.exe"
if not defined BASH for /f "delims=" %%i in ('where bash 2^>nul') do if not defined BASH set "BASH=%%i"

rem ---- python：报告脚本用它（要带 Pillow）----
set "PY="
for /f "delims=" %%i in ('where python 2^>nul') do if not defined PY set "PY=%%i"

rem ---- 缺什么就直说 ----
set "MISS="
if not exist "%GCCBIN%\gcc.exe" set "MISS=%MISS%  * 宿主 gcc：%GCCBIN%\gcc.exe 不在"
if not defined BASH set "MISS=%MISS%  * bash：装 Git for Windows（默认在 C:\Program Files\Git）"
if not defined PY set "MISS=%MISS%  * python：PATH 里找不到 python.exe"
if defined MISS (
  echo.
  echo [跑不起来] 这台机器上缺下面这些，装好之后重新双击本文件：
  echo %MISS%
  echo.
  pause
  exit /b 1
)

"%PY%" -c "import PIL" >nul 2>&1
if errorlevel 1 (
  echo [跑不起来] 这个 python 里没有 Pillow，报告没法把截图转成 PNG：
  echo     "%PY%" -m pip install pillow
  echo.
  pause
  exit /b 1
)

echo ============================================================
echo  1/3 编仿真 + 跑全部场景：bash firmware/tests/sim/build.sh all
echo ============================================================
"%BASH%" firmware/tests/sim/build.sh all
set "RC=%ERRORLEVEL%"

echo.
echo ============================================================
echo  2/3 生成 HTML 报告：python firmware\tests\sim\report.py
echo ============================================================
"%PY%" firmware\tests\sim\report.py

set "REPORT=%CD%\shared\devloop\evidence\sim-report.html"
if not exist "%REPORT%" (
  echo.
  echo [报告没出来] 先看上面的报错。日志 firmware\tests\sim\out\all.log，截图 firmware\tests\sim\out\shots
  pause
  exit /b 1
)

echo.
echo ============================================================
echo  3/3 打开报告
echo ============================================================
echo  %REPORT%
start "" "%REPORT%"

if not "%RC%"=="0" (
  echo.
  echo [注意] 仿真本身有红灯（build.sh 退出码 %RC%），报告顶部会是红的。
) else (
  echo.
  echo [完成] 全绿。报告已经在浏览器里。
)
if /i not "%~1"=="--no-pause" pause
endlocal
exit /b 0
