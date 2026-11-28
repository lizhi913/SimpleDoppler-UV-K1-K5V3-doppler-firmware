#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""编译主机仿真窗口 sim_gui.exe（宿主 gcc，Win32 原生，零外部依赖）。

复用 firmware/tests/sim/build.sh 的口径：-D 从
firmware/build/Fusion/compile_commands.json 里 doppler.c 那条命令抽出来，
保证与固件编宏一致。

用法：
  python firmware/tests/sim/gui_build.py            # 需要时重编
  python firmware/tests/sim/gui_build.py --force    # 强制重编
  python firmware/tests/sim/gui_build.py --run      # 编完直接开窗口
"""

import json
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

SIM = Path(__file__).resolve().parent
FW = SIM.parents[1]                      # .../firmware
ROOT = SIM.parents[2]                    # 仓库根
OUT = SIM / "out" / "gui"                # .../firmware/tests/sim/out/gui
EXE = OUT / "sim_gui.exe"
DB = FW / "build" / "Fusion" / "compile_commands.json"
DEFS_FALLBACK = FW / ".defs_full.txt"

# sim_hw.c 现在画的是固件真字体表（build.sh:113-121 同口径），所以 font.c 必须一起编：
# 少了它链接就缺 FONT_DrawBigDigit / FONT_GetSmallFont。
SRCS = [
    (FW / "App" / "app" / "doppler.c", "doppler.o"),
    (FW / "App" / "font.c", "font.o"),
    (FW / "App" / "font_alt.c", "font_alt.o"),
    (SIM / "src" / "sim_hw.c", "sim_hw.o"),
    (SIM / "src" / "sim_gui.c", "sim_gui.o"),
]

INCLUDES = [
    SIM / "include",
    FW / "App",
    FW / "App" / "usb",
    FW / "Core" / "Inc",
    FW / "Drivers" / "PY32F071_HAL_Driver" / "Inc",
    FW / "Drivers" / "CMSIS" / "Include",
    FW / "Drivers" / "CMSIS" / "Device" / "PY32F071" / "Include",
    FW / "Middlewares" / "CherryUSB" / "core",
    FW / "Middlewares" / "CherryUSB" / "port",
    FW / "Middlewares" / "CherryUSB" / "common",
    FW / "Middlewares" / "CherryUSB" / "class" / "cdc",
    FW,
]

GCC_CANDIDATES = [
    os.environ.get("SIM_GCC", ""),
    r"C:\Users\13766\AppData\Local\Microsoft\WinGet\Packages"
    r"\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe"
    r"\mingw64\bin\gcc.exe",
]


def find_gcc() -> str:
    for cand in GCC_CANDIDATES:
        if cand and Path(cand).is_file():
            return cand
    hit = shutil.which("gcc")
    if hit:
        return hit
    for pkg in Path.home().glob("AppData/Local/Microsoft/WinGet/Packages/*mingw64/bin/gcc.exe"):
        return str(pkg)
    raise SystemExit("找不到宿主 gcc：设置 SIM_GCC 指向 gcc.exe")


def defs() -> list:
    """从 compile_commands.json 抽 doppler.c 那条命令里的 -D。"""
    if DB.is_file():
        db = json.loads(DB.read_text(encoding="utf-8"))
        for entry in db:
            f = (entry.get("file") or "").replace("\\", "/")
            if f.endswith("App/app/doppler.c") or f.endswith("/doppler.c"):
                cmd = entry.get("command")
                if isinstance(cmd, list):
                    toks = cmd
                else:
                    toks = shlex.split(cmd, posix=True)
                    if len(toks) == 1:
                        toks = toks[0].split()
                return [t for t in toks if t.startswith("-D")]
    if DEFS_FALLBACK.is_file():
        return [t for t in DEFS_FALLBACK.read_text(encoding="utf-8").split() if t.startswith("-D")]
    raise SystemExit(f"没有 -D 定义：{DB} 和 {DEFS_FALLBACK} 都不存在")


def cflags() -> list:
    flags = ["-std=gnu11", "-O1", "-g", "-Wall", "-Wno-unused-parameter", "-fno-strict-aliasing"]
    flags += defs()
    flags += [f"-I{p}" for p in INCLUDES]
    return flags


def needs_build() -> bool:
    if not EXE.is_file():
        return True
    exe_m = EXE.stat().st_mtime
    for src, _ in SRCS:
        if src.stat().st_mtime > exe_m:
            return True
    if (SIM / "src" / "sim_gui.c").stat().st_mtime > exe_m:
        return True
    return False


def build(force: bool = False) -> int:
    if not force and not needs_build():
        print(f"[gui] up to date: {EXE}")
        return 0

    gcc = find_gcc()
    OUT.mkdir(parents=True, exist_ok=True)
    cf = cflags()
    print(f"[gui] gcc = {gcc}")
    print(f"[gui] defs = {len([f for f in cf if f.startswith('-D')])} 个宏")

    for src, obj in SRCS:
        cmd = [gcc] + cf + ["-c", str(src), "-o", str(OUT / obj)]
        print(f"[gui] cc {src.name}")
        r = subprocess.run(cmd, cwd=str(ROOT))
        if r.returncode != 0:
            print(f"[gui] FAILED: {src.name}")
            return r.returncode

    link = [gcc, str(OUT / "doppler.o"), str(OUT / "font.o"), str(OUT / "font_alt.o"),
            str(OUT / "sim_hw.o"), str(OUT / "sim_gui.o"),
            "-o", str(EXE), "-luser32", "-lgdi32", "-lws2_32", "-mwindows"]
    print("[gui] link sim_gui.exe")
    r = subprocess.run(link, cwd=str(ROOT))
    if r.returncode != 0:
        print("[gui] FAILED: link")
        return r.returncode
    print(f"[gui] OK  {EXE}")
    return 0


def main(argv) -> int:
    rc = build(force=("--force" in argv or "-f" in argv))
    if rc != 0:
        return rc
    if "--run" in argv:
        print(f"[gui] launch {EXE}")
        return subprocess.run([str(EXE)], cwd=str(ROOT)).returncode
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
