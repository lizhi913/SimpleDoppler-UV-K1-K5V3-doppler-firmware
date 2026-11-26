#!/usr/bin/env python3
"""Compile-only警告体检：只把指定 TU 编成 .o 到 .gtmp_warn，不链接、不产出 .bin。
用法: python .warncheck.py App/app/doppler.c App/app/uart.c
"""
import os, subprocess, sys

ROOT = os.path.dirname(os.path.abspath(__file__))
TC = r"C:\Users\13766\Documents\deepseek-harness\default-workspace\tc\root\mingw64\bin"
GCC = os.path.join(TC, "arm-none-eabi-gcc.exe")
OUT = os.path.join(ROOT, ".gtmp_warn")
os.makedirs(OUT, exist_ok=True)

raw = open(os.path.join(ROOT, ".zigcmd.txt"), encoding="utf-8").read()
tokens = raw.replace("|", " ").split()
incs = [t for t in tokens if t.startswith("-I") and "stubs" not in t]
defs = []
seen = set()
for t in tokens:
    if t.startswith("-D"):
        k = t.split("=")[0]
        if k not in seen:
            seen.add(k); defs.append(t)
feat = ["-D" + w for w in open(os.path.join(ROOT, ".defs_full.txt")).read().split()]
fkeys = {f.split("=")[0] for f in feat}
defs = [d for d in defs if d.split("=")[0] not in fkeys] + feat

CFLAGS = ["-include", "App/fw_build_defs.h", "-mcpu=cortex-m0plus", "-mthumb",
          "-std=gnu11", "-Wall", "-Wextra", "-Wshadow", "-Wconversion-null",
          "-Wstrict-overflow=2", "-Warray-bounds=2", "-Wformat=2",
          "-Wno-unused-parameter", "-Wno-sign-compare", "-Wno-missing-field-initializers",
          "-Os", "-g0", "-fdata-sections", "-ffunction-sections", "-ffreestanding",
          "-fno-common", "-fomit-frame-pointer"]

ENV = dict(os.environ)
ENV["PATH"] = TC + os.pathsep + ENV.get("PATH", "")
TMP = os.path.join(ROOT, ".gtmp_warn", "tmp")
os.makedirs(TMP, exist_ok=True)
ENV["TMP"] = ENV["TEMP"] = ENV["TMPDIR"] = TMP

rc_all = 0
for rel in sys.argv[1:]:
    src = os.path.join(ROOT, rel)
    obj = os.path.join(OUT, os.path.basename(rel).replace(".c", ".o"))
    cmd = [GCC] + CFLAGS + defs + incs + ["-c", src, "-o", obj]
    r = subprocess.run(cmd, capture_output=True, text=True, env=ENV)
    tag = "OK  " if r.returncode == 0 else "FAIL"
    print(f"=== [{tag}] {rel}")
    out = (r.stderr or "").strip()
    print(out if out else "   (no diagnostics)")
    if r.returncode != 0:
        rc_all = 1
sys.exit(rc_all)
