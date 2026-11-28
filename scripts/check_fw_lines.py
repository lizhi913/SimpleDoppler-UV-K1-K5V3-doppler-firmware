#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""固件线隔离检查：6.3 与 7.0 两条源码线不得互相污染，发版固件必须来自 6.3 线。

判定项
1. firmware/（7.0 线）CMakePresets.json 的 VERSION_STRING_2 必须是 v7.0.0
2. archive/firmware-6.3.0/（6.3 线）的 VERSION_STRING_2 必须是 v6.3.0
3. doppler.h 的 DPH_FW_TAG 兜底值必须与 7.0 线版本号一致
4. 两棵树的 binaryDir 必须落在各自 sourceDir 下
5. artifacts/ 根合法保留 6.3 交付名 f4hwn.sstv.doppler.bin（md5 钉死 277e2747…）
6. 发布-*/ 里恰好一份 *-firmware.bin，必须就是上面那份的副本，且不得有 assets 配对
7. 7.0 线产物（f4hwn.fusion.image.bin + assets.bin）必须成对

退出码 0 = 隔离成立；1 = 有污染。
"""
import os, re, sys, glob, hashlib

ROOT = os.path.abspath(sys.argv[sys.argv.index("--root") + 1]) if "--root" in sys.argv else os.getcwd()
V7_TAG, V6_TAG = "v7.0.0", "v6.3.0"
FW63 = "artifacts/f4hwn.sstv.doppler.bin"
FW63_MD5 = "277e274787d47174c3dddeb9ee437f4d"
problems, notes = [], []

def read(p):
    with open(os.path.join(ROOT, p), encoding="utf-8", errors="replace") as f:
        return f.read()

def rx(p, pattern):
    m = re.search(pattern, read(p))
    return m.group(1) if m else None

def md5(p):
    h = hashlib.md5()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()

v7 = rx("firmware/CMakePresets.json", r'"VERSION_STRING_2"\s*:\s*"([^"]+)"')
v6 = rx("archive/firmware-6.3.0/CMakePresets.json", r'"VERSION_STRING_2"\s*:\s*"([^"]+)"')
b7 = rx("firmware/CMakePresets.json", r'"binaryDir"\s*:\s*"([^"]+)"')
b6 = rx("archive/firmware-6.3.0/CMakePresets.json", r'"binaryDir"\s*:\s*"([^"]+)"')
tag = rx("firmware/App/app/doppler.h", r'#define\s+DPH_FW_TAG\s+"([^"]+)"')
fwname = rx("firmware/App/app/doppler.h", r'#define\s+DPH_FW_NAME\s+"([^"]+)"')
proto = rx("firmware/App/app/doppler.h", r'#define\s+DPH_VERSION\s+(\d+)u')

notes += [f"7.0 线 VERSION_STRING_2 = {v7}", f"6.3 线 VERSION_STRING_2 = {v6}",
          f"doppler.h DPH_FW_TAG = {tag} | DPH_FW_NAME = {fwname} | DPH_VERSION = {proto}",
          f"7.0 binaryDir = {b7}", f"6.3 binaryDir = {b6}"]

if v7 != V7_TAG: problems.append(f"7.0 线版本串被改：期望 {V7_TAG}，实际 {v7}")
if v6 != V6_TAG: problems.append(f"6.3 线版本串被改：期望 {V6_TAG}，实际 {v6}")
if v7 and v6 and v7 == v6: problems.append("两条线版本串相同，已无法区分")
if tag != V7_TAG: problems.append(f"doppler.h 兜底版本串被改：期望 {V7_TAG}，实际 {tag}")

def resolve(b, src):
    if not b: return None
    return os.path.normcase(os.path.abspath(b.replace("${sourceDir}", os.path.join(ROOT, src))))

r7 = resolve(b7, "firmware")
r6 = resolve(b6, "archive/firmware-6.3.0")
for label, b, r in (("7.0", b7, r7), ("6.3", b6, r6)):
    if b and "${sourceDir}" not in b: problems.append(f"{label} binaryDir 不在各自 sourceDir 下：{b}")
notes.append(f"解析后 build 目录：7.0={r7} | 6.3={r6}")
if r7 and r6 and r7 == r6: problems.append("两条线共用一个 build 目录")

# ---- 6.3 交付件 ----
if os.path.exists(os.path.join(ROOT, FW63)):
    m = md5(os.path.join(ROOT, FW63))
    notes.append(f"6.3 交付件 {FW63} md5 = {m}（107,592 B，git 31042f8^:交付/f4hwn.sstv.doppler.bin）")
    if m != FW63_MD5:
        problems.append(f"6.3 交付件 md5 不对：期望 {FW63_MD5}，实际 {m}")
else:
    problems.append("缺 6.3 交付件：" + FW63)

# ---- 残留 6.3 产物不得混进交付目录（交付名白名单除外）----
bad = re.compile(r"(f4hwn\.sstv\.nomb|fieldops|_v6\.|6\.3\.0)", re.I)
for d in ["artifacts"] + glob.glob(os.path.join(ROOT, "artifacts", "发布-*")):
    for f in glob.glob(os.path.join(d, "*")):
        if not os.path.isfile(f):
            continue
        rel = os.path.relpath(f, ROOT).replace(os.sep, "/")
        if rel == FW63:
            continue
        if bad.search(os.path.basename(f)):
            problems.append("6.3 线残留产物混进交付目录：" + rel)

# ---- 发版目录：固件必须是 6.3 单镜像 ----
for d in glob.glob(os.path.join(ROOT, "artifacts", "发布-*")):
    rel_d = os.path.relpath(d, ROOT).replace(os.sep, "/")
    fws = [f for f in glob.glob(os.path.join(d, "*-firmware.bin")) if os.path.isfile(f)]
    assets = [f for f in glob.glob(os.path.join(d, "*-assets.bin")) if os.path.isfile(f)]
    if assets:
        problems.append(f"{rel_d} 里出现 assets 配对，6.3 线不需要：" + ", ".join(os.path.basename(a) for a in assets))
    if len(fws) != 1:
        problems.append(f"{rel_d} 固件应恰好一份，实际 {len(fws)}")
    for f in fws:
        m = md5(f)
        notes.append(f"{rel_d}/{os.path.basename(f)} md5 = {m}")
        if m != FW63_MD5:
            problems.append(f"{rel_d}/{os.path.basename(f)} 不是 6.3 最后交付镜像（md5 {m}）")

# ---- 7.0 线产物成对 ----
pair = ["artifacts/f4hwn.fusion.image.bin", "artifacts/f4hwn.fusion.assets.bin"]
have = [p for p in pair if os.path.exists(os.path.join(ROOT, p))]
if have and len(have) != 2:
    problems.append("7.0 产物不成对，缺：" + str([p for p in pair if p not in have]))
notes.append("7.0 产物成对：" + ("是" if len(have) == 2 else f"否（{len(have)}/2）"))

print("== 固件线隔离检查 ==")
for n in notes: print("  " + n)
if problems:
    print("\n!! 发现污染：")
    for p in problems: print("  - " + p)
    sys.exit(1)
print("\nOK：6.3 与 7.0 两条线互相隔离；发版固件 = 6.3 最后交付镜像")
