#!/usr/bin/env bash
# 宿主端"假电台"：把 doppler.c 原样编到 PC 上，硬件全部打桩成事件记录器。
#
#   bash 多普勒/tests/sim/build.sh             # 编译并跑 m0
#   bash 多普勒/tests/sim/build.sh s1          # 指定场景
#
# 不碰固件源码：只读 App/app/doppler.c 与 App 下的真实头文件，
# -I tests/sim/include 抢在 -I App 前面，顶替 3 个引 MCU 的头 + audio.h。
set -euo pipefail

SIM="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"     # <root>/firmware/tests/sim
FW="$(cd "$SIM/../.." && pwd)"                          # <root>/firmware
ROOT="$(cd "$FW/.." && pwd)"                            # <root>
APP="$FW/App"
OUT="${SIM_OUT:-$SIM/out}"
SCEN="${1:-m0}"
TABLE="${2:-$SIM/data/table_sim.bin}"

mkdir -p "$OUT/shots"
# 截图目录交给 sim_main.c 的 dump_fb（见 firmware/tests/sim/src/sim_main.c）。
# 用绝对路径：脚本被谁从哪个 cwd 调起来，截图都落在同一个地方。
# 注意：doppler_sim.exe 是原生 Windows 程序，fopen 不认 MSYS 的 /c/... 形式，
# 所以喂给它之前先用 cygpath -w 换成 C:\... 形式（没有 cygpath 的机器上原样传）。
rm -f "$OUT"/shots/*.pgm
SIM_SHOTS_DIR="$OUT/shots"
if command -v cygpath >/dev/null 2>&1; then
    SIM_SHOTS_DIR="$(cygpath -w "$SIM_SHOTS_DIR")"
fi
export SIM_SHOTS="$SIM_SHOTS_DIR"

# ---- all 先把两个静态守卫跑一遍（它们不需要编译器，但一样会红）----
#   为什么放在这里：E1 的另一半（app.c 派发顺序）仿真编不到 app.c，E3/E4 是
#   几何问题而不是事件流问题 —— 这两类都只能静态查，却又是真机翻车的同一批。
if [ "$SCEN" = "all" ]; then
    echo "== 静态守卫 1/2：版面重叠 + 内容要求（E3/E4）"
    PYTHONIOENCODING=utf-8 python "$SIM/check_layout_overlap.py"
    echo "== 静态守卫 2/2：app.c 派发层（E1/E2）"
    PYTHONIOENCODING=utf-8 python "$SIM/check_dispatch.py"
fi

# ---- 宿主 C 编译器：zig cc（本机没有 gcc/clang/MSVC） ----
if [ -z "${ZIG:-}" ]; then
    if [ -f /tmp/zigpath ]; then
        ZIG="$(cat /tmp/zigpath)"
    else
        ZIG="$(python -c 'import os,ziglang;print(os.path.join(os.path.dirname(ziglang.__file__),"zig.exe"))')"
    fi
fi
[ -x "$ZIG" ] || { echo "找不到 zig：$ZIG" >&2; exit 1; }

# ---- 与真机完全同一组 -D ----
# v6 树用 .gfw.py 生成的 .defs_full.txt；v7（CMake 工程，本树）没有这个文件，
# 直接从 build/Fusion/compile_commands.json 抄 doppler.c 那一条的 -D 集，
# 保证仿真与真机吃同一组宏。
DEFS_FILE="$FW/.defs_full.txt"
if [ -f "$DEFS_FILE" ]; then
    DEFS=$(sed 's/^/-D/' "$DEFS_FILE" | tr '\n' ' ')
else
    CC_JSON="$FW/build/Fusion/compile_commands.json"
    if [ ! -f "$CC_JSON" ]; then
        echo "找不到 $DEFS_FILE 或 $CC_JSON（先 cmake --preset Fusion 生成构建目录）" >&2
        exit 1
    fi
    DEFS=$(PYTHONIOENCODING=utf-8 python - "$CC_JSON" <<'PY'
import json, shlex, sys
db = json.load(open(sys.argv[1], encoding='utf-8'))
for e in db:
    if e['file'].replace('\\', '/').endswith('doppler.c'):
        print(' '.join(t for t in shlex.split(e['command']) if t.startswith('-D')))
        break
else:
    sys.exit('compile_commands.json 里没有 doppler.c')
PY
)
fi

# 头文件搜索路径：与 compile_commands.json 里 doppler.c 那条同序（App 在前，Core/Drivers 在后）
FW_INC=(-I "$FW/App"
        -I "$FW/App/usb"
        -I "$FW/Core/Inc"
        -I "$FW/Drivers/PY32F071_HAL_Driver/Inc"
        -I "$FW/Drivers/CMSIS/Include"
        -I "$FW/Drivers/CMSIS/Device/PY32F071/Include"
        -I "$FW/Middlewares/CherryUSB/core"
        -I "$FW/Middlewares/CherryUSB/port"
        -I "$FW/Middlewares/CherryUSB/common"
        -I "$FW/Middlewares/CherryUSB/class/cdc"
        -I "$FW")

# fw_build_defs.h 只有 v6 的 .gfw.py 会生成；v7 树没有，没有就不加
FW_DEFS_H=""
for c in "$FW/fw_build_defs.h" "$SIM/include/fw_build_defs.h"; do
    [ -f "$c" ] && FW_DEFS_H="$c"
done
EXTRA_INC=()
[ -n "$FW_DEFS_H" ] && EXTRA_INC=(-include "$FW_DEFS_H")

CFLAGS=(-std=gnu11 -O1 -g -Wall -Wno-unused-parameter -Wno-date-time
        $DEFS
        "${EXTRA_INC[@]}"
        -I "$SIM/include"     # 抢在上游前面：driver/gpio.h、scheduler.h、apps/app_overlay.h、audio.h
        "${FW_INC[@]}")

echo "== CFLAGS: ${CFLAGS[*]}" | cut -c1-200

# 被编的源文件：默认就是固件里那一份，原样、零改动。
# DOPPLER_SRC 只为阳性对照用（放一份打了补丁的副本在 out/neg 下），
# 固件源码一个字节都不动 —— 仓库里有未提交改动，git checkout 是禁的。
SRC="${DOPPLER_SRC:-$APP/app/doppler.c}"
echo "== 编译 doppler.c：$SRC"
"$ZIG" cc "${CFLAGS[@]}" -c "$SRC" -o "$OUT/doppler.o"

# ---- 字模：直接链固件的真字体表 ----
# sim_hw.c 里的文本 API 不再自己造点阵（自己造就会错位、缺字，见报告里的 AZ/RZ），
# 而是调 firmware/App/font.c 的真表 gFontSmall / gFontSmallBold /
# gFontBigDigitsCompact / gFont3x5，绘制循环与 App/ui/helper.c 一致。
# font.c 在 FW_ASSETS 分支下把这些表放进 .fw_assets 段；宿主上就是普通只读数据。
# 读表走 FW_ASSETS_Read()，真机是外部 flash，仿真里由 sim_hw.c 实现成 memcpy。
FONT_SRC="${FONT_SRC:-$APP/font.c}"
echo "== 编译 font.c（真字体表）：$FONT_SRC"
"$ZIG" cc "${CFLAGS[@]}" -c "$FONT_SRC" -o "$OUT/font.o"
# 变体族（SmallCaps / Block 等）在 font_alt.c，font.c 的选择器会引用它们
FONT_ALT_SRC="${FONT_ALT_SRC:-$APP/font_alt.c}"
echo "== 编译 font_alt.c（字模变体）：$FONT_ALT_SRC"
"$ZIG" cc "${CFLAGS[@]}" -c "$FONT_ALT_SRC" -o "$OUT/font_alt.o"

echo "== 编译桩"
for f in sim_hw.c sim_main.c; do
    "$ZIG" cc "${CFLAGS[@]}" -c "$SIM/src/$f" -o "$OUT/${f%.c}.o"
done

echo "== 链接"
"$ZIG" cc "${CFLAGS[@]}" "$OUT/doppler.o" "$OUT/font.o" "$OUT/font_alt.o" "$OUT/sim_hw.o" "$OUT/sim_main.o" \
    -o "$OUT/doppler_sim.exe"

echo "== 运行场景 $SCEN"
# 一边打屏一边落盘到 out/all.log：report.py 就是扫这个文件里的 PASS/FAIL/SKIP。
# set -o pipefail 已开，所以仿真自身非 0（有 FAIL）照样能让 build.sh 红。
LOG="$OUT/all.log"
if [ "$SCEN" = "script" ]; then
    # 场景在 $1，脚本文件在 $2，表镜像是 $3
    SCRIPT="${2:?usage: build.sh script <脚本文件> [表镜像]}"
    SCRIPT_TABLE="${3:-$SIM/data/table_sim.bin}"
    "$OUT/doppler_sim.exe" script "$SCRIPT" "$SCRIPT_TABLE" | tee "$LOG"
elif [ -f "$TABLE" ]; then
    "$OUT/doppler_sim.exe" "$SCEN" "$TABLE" | tee "$LOG"
else
    "$OUT/doppler_sim.exe" "$SCEN" | tee "$LOG"
fi
