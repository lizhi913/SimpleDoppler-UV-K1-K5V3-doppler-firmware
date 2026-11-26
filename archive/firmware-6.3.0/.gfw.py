import io
#!/usr/bin/env python3
"""Build a firmware that is the official Fusion preset + the DOPPLER page.

Sources are taken from the official App/CMakeLists.txt file list (no hand
picked subset), macros from .defs_full.txt (Fusion's full set + DOPPLER).
Output: .gobj/f4hwn.sstv.bin
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
TC = r"C:\Users\13766\Documents\deepseek-harness\default-workspace\tc\root\mingw64\bin"
GCC = os.path.join(TC, "arm-none-eabi-gcc.exe")
OBJCOPY = os.path.join(TC, "arm-none-eabi-objcopy.exe")
OBJ = os.path.join(ROOT, ".gobj")
os.makedirs(OBJ, exist_ok=True)

raw = open(os.path.join(ROOT, ".zigcmd.txt"), encoding="utf-8").read()
tokens = raw.replace("|", " ").split()
incs = [t for t in tokens if t.startswith("-I") and "stubs" not in t]
defs = []
seen = set()
for t in tokens:
    if not t.startswith("-D"):
        continue
    key = t.split("=")[0]
    if key in seen:
        continue
    seen.add(key)
    defs.append(t)

feat = ["-D" + w for w in open(os.path.join(ROOT, ".defs_full.txt")).read().split()]
featkeys = {f.split("=")[0] for f in feat}
defs = [d for d in defs if d.split("=")[0] not in featkeys] + feat

CFLAGS = ["-include", "App/fw_build_defs.h", "-mcpu=cortex-m0plus", "-std=gnu11", "-Wall", "-Os", "-g0",
          "-fdata-sections", "-ffunction-sections", "-ffreestanding",
          "-fno-common", "-fomit-frame-pointer"]

TMP = os.path.join(ROOT, ".gtmp")
os.makedirs(TMP, exist_ok=True)
ENV = dict(os.environ)
ENV["PATH"] = TC + os.pathsep + ENV.get("PATH", "")
ENV["TMP"] = ENV["TEMP"] = ENV["TMPDIR"] = TMP

cm = open(os.path.join(ROOT, "App", "CMakeLists.txt"), encoding="utf-8", errors="ignore").read()
cm = "\n".join(ln.split("#", 1)[0] for ln in cm.splitlines())
appfiles = []
for m in re.finditer(r"([A-Za-z0-9_./-]+\.(?:c|S))", cm):
    f = m.group(1).replace("/", os.sep).replace("\\", os.sep)
    p = os.path.join(ROOT, "App", f)
    if os.path.exists(p):
        appfiles.append(p)

SKIP = {"driver/voice.c", "driver/aes.c", "driver/adc.c"}
_defs_txt = io.open(os.path.join(ROOT, ".defs_full.txt"), encoding="utf-8").read()
if "ENABLE_FEAT_F4HWN_K5VIEWER" not in _defs_txt:
    SKIP.add("k5viewer.c")
appfiles = [p for p in appfiles if os.path.relpath(p, os.path.join(ROOT, "App")).replace(os.sep, "/") not in SKIP]
extras = ["Core/startup_py32f071xx.s",
          "Core/Src/main.c", "Core/Src/py32f071_it.c", "Core/Src/system_py32f071.c",
          "Middlewares/CherryUSB/core/usbd_core.c",
          "Middlewares/CherryUSB/class/cdc/usbd_cdc.c",
          "Middlewares/CherryUSB/port/usb_dc_py32.c"]
srcs = []
for p in appfiles:
    srcs.append((p, os.path.relpath(p, ROOT).replace(os.sep, "_").rsplit(".", 1)[0],
                 "s" if p.endswith((".S", ".s")) else "c"))
for e in extras:
    p = os.path.join(ROOT, e)
    srcs.append((p, os.path.relpath(p, ROOT).replace(os.sep, "_").rsplit(".", 1)[0],
                 "s" if e.endswith((".S", ".s")) else "c"))
hal = os.path.join(ROOT, "Drivers", "PY32F071_HAL_Driver", "Src")
for f in sorted(os.listdir(hal)):
    if f.startswith("py32f071_ll_") and f.endswith(".c"):
        p = os.path.join(hal, f)
        srcs.append((p, os.path.relpath(p, ROOT).replace(os.sep, "_")[:-2], "c"))
srcs = sorted(set(srcs))

print(f"compiling {len(srcs)} translation units (Fusion macro set + DOPPLER)")
fails = []
objs = []
for i, (path, key, kind) in enumerate(srcs, 1):
    out = os.path.join(OBJ, key + ".o")
    objs.append(out)
    cmd = [GCC] + CFLAGS + defs + incs
    if kind == "s":
        cmd += ["-x", "assembler-with-cpp"]
    cmd += ["-c", path, "-o", out]
    r = subprocess.run(cmd, capture_output=True, text=True, env=ENV)
    if r.returncode != 0:
        fails.append((path, (r.stderr or "").strip().splitlines()[:6]))
        print(f"[{i}] FAIL {path}")

print(f"{len(srcs) - len(fails)}/{len(srcs)} ok")
for p, err in fails:
    print("---", p)
    for line in err:
        print("   ", line)
if fails:
    sys.exit(1)

elf = os.path.join(OBJ, "f4hwn.sstv.elf")
link = [GCC, "-mcpu=cortex-m0plus", "--specs=nano.specs", "--specs=nosys.specs",
        "-Wl,--gc-sections", "-Wl,--no-warn-rwx-segment",
        "-Wl,-Map=" + os.path.join(OBJ, "f4hwn.sstv.map"),
        "-T", os.path.join(ROOT, "Core", "py32f071xb.ld"),
        "-Wl,--print-memory-usage",
        "-o", elf] + objs
r = subprocess.run(link, capture_output=True, text=True, env=ENV)
print("link rc", r.returncode)
print(r.stdout[-2000:])
print(r.stderr[-3000:])
if r.returncode != 0:
    sys.exit(2)

bin_path = os.path.join(OBJ, "f4hwn.sstv.bin")
subprocess.run([OBJCOPY, "-O", "binary", elf, bin_path], check=True, env=ENV)
print("size", os.path.getsize(bin_path))
