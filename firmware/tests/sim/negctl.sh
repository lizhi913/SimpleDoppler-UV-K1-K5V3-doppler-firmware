#!/usr/bin/env bash
# 阳性对照（negative control）：把交接-26 / 27 / 28 / 31 的每条修复逐条"破坏"掉，
# 看 harness 抓不抓得到。2026-11-28 按 6.3 回贴后的 doppler.c **重锚**过一轮。
#
#   bash firmware/tests/sim/negctl.sh <N> [场景名]
#
#   N  破坏对象（现行锚点）                                    期望变红的场景
#   1  DOPPLER_SetExtControl(false) 的重装+回频点（Bug 1）        s11
#   2  RUN/PRE/POST → READY 的回标称频点                         s5
#   3  OUTPUT_POWER_HIGH 四处（进页/接管顶 5 W）                 s3
#   4  （已移除）尾段钳位：现表几何下不可达，见下方弃用说明        —
#   6  dph_handle_tx() 松手分支的 GENERIC_Key_PTT(false)        s5
#   8  DPH_DrawPage 跳过含 $Z 的整条                            s6
#   9  负 elapsed 被钳到 total-1（E5）                          s7
#   10 app.c 派发层的 PTT 抬起回调 → check_dispatch.py          （静态）
#   11 版面：把 "ST $*s" 拖到 x=8 y=38（压在 "VEL $H" 上）        （静态）
#   12 DPH_PHASE_READY 塞回 dph_tx_allowed()                    s5
#   13 含 $* 的步进/带宽整条不画                                s7
#   15 ▲▼ 时间轴方向反回去                                      s7
#   16 CAL CRC 读出侧口径改回"crc 也算进输入"                    s9
#   17 PTT 按下时不预写 CTCSS                                  s10
#   19 长按 M 武装失败时不再双响                                s11
#   20 ext_ctrl 时也允许武装                                    s11
#   21 音环里删掉"关"那一站                                    s12
#   22 失效表项检查                                             s13
#   23 功率三档循环改回旧算法                                   s3
#   24 退页不恢复接收频率                                       s3
#   25 跨日差丢失                                               s11
#   26 电台准入前提前改写发射配置                               s23
#   27 松键后不等待尾音结束                                     s23
#
#   5 / 7 / 14 / 18 已随 6.3 重写弃用（详见下方 case 里的理由），不参与红/绿判定。
#   4 另行说明：锚点还在，但现表几何让这条钳位不可达（见 case 4）。
#
# 关键：**固件源码一个字节都不改**。原因有二：硬约束 1（不改 固件源码/ 任何一行）
# 与仓库里已有未提交改动（AGENTS.md：禁 git checkout . / git restore .）。做法是把
# doppler.c 复制到 tests/sim/out/neg/，在副本上打补丁，再用 DOPPLER_SRC 指给 build.sh。
set -euo pipefail

SIM="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SIM/../.." && pwd)"
APP="$SIM/../../App"
NEG="$SIM/out/neg"

CTRL="${1:?用法: negctl.sh <1..27> [场景]}"
SCEN="${2:-}"

mkdir -p "$NEG"

# ---- 已弃用的对照（6.3 重写后语义不存在，破坏不出差异）----------------------
case "$CTRL" in
    4)
        echo "== [弃用-不参与判定] CTRL 4：dph_cur_off_hz()/dph_rx_freq_at() 里『越过末样点钉在 LOS』"
        echo "   的两处钳位仍然是活的，但当前表几何让它**不可达**：项 0 = 120 点 × 5 s = 600 s、"
        echo "   项 1 = 20 点 × 5 s = 100 s，与 dur_s 精确相等；Tick10ms 与 StepKey 都把 elapsed"
        echo "   钳在 total-1 里（doppler.c:849-851 / 915-920），所以 idx 永远 <= pts-1。"
        echo "   破坏它不会让任何场景变红 —— 留着就是假对照。要重新启用：给表加一条"
        echo "   pts*step_ms < dur_s*1000 的条目，再补一条『尾段不越界读 flash』的场景。"
        exit 0 ;;
    5)
        echo "== [弃用-不参与判定] CTRL 5：6.3 把短按 MENU 改成 menu_tap_pending → 抬手执行（doppler.c:672-694），"
        echo "   原对照的『当场 DPH_BeginRun()』与松手执行在仿真里同一拍完成，破坏不出差异。"
        echo "   该语义现由 CTRL 19/20（武装反馈/接管闸门）与 s11 d 段（到点开跑）覆盖。"
        exit 0 ;;
    7)
        echo "== [弃用-不参与判定] CTRL 7：6.3 把音环并进 DOPPLER_KeySide2（doppler.c:626-649），"
        echo "   那里既没有『纯接收星双响早退』也没有 up10 闸门，旧缺陷形态不存在。"
        echo "   音环语义现由 CTRL 21（关站被删）与 s12 覆盖；侧键二连发由 s6 的向后断言覆盖。"
        exit 0 ;;
    14)
        echo "== [弃用-不参与判定] CTRL 14：6.3 把侧键一与 PTT 合并到同一个 dph_tx_allowed() 闸门"
        echo "   （doppler.c:140-146 + 534），CTRL 12 破坏的正是这道共用的门，14 与它重复。"
        exit 0 ;;
    18)
        echo "== [弃用-不参与判定] CTRL 18：DPH_GuardVfo 在 6.3 里不存在 —— 按下时直接把"
        echo "   gTxVfo->freq_config_TX 写全（doppler.c:564-578）并显式 SetCTCSSFrequency(572)，"
        echo "   『指针被甩回操作员信道写 67.0』的缺陷形态没有代码路径。CTRL 17 覆盖亚音落地时机。"
        exit 0 ;;
esac

# ---- 10：app.c 派发层（sim 编不到 app.c，用静守卫做阳性对照）----
if [ "$CTRL" = "10" ]; then
    cp "$APP/app/app.c" "$NEG/app.c"
    python - "$NEG/app.c" <<'PY'
import io, sys
path = sys.argv[1]
s = io.open(path, encoding='utf-8').read()
old = ("            if (!bKeyPressed && Key == KEY_PTT\n"
       "                && (gScreenToDisplay == DISPLAY_DOPPLER || DOPPLER_IsActive())) {\n"
       "                DOPPLER_ProcessKeys(Key, bKeyPressed, bKeyHeld);\n"
       "                goto Skip;\n"
       "            }\n")
assert s.count(old) == 1, s.count(old)
s = s.replace(old, "            /* [NEG-CTRL-10] E1 的抬起回调被删掉 */\n")
io.open(path, 'w', encoding='utf-8', newline='').write(s)
PY
    echo "== 破坏方式：删掉发射分支里把 PTT 抬起送回 DOPPLER_ProcessKeys 的那段（E1）"
    echo "== 与原件差异："
    diff -u "$APP/app/app.c" "$NEG/app.c" | sed -n '1,30p' || true
    echo
    if PYTHONIOENCODING=utf-8 python "$SIM/check_dispatch.py" --app "$NEG/app.c"; then
        echo "!! 阳性对照**失败**：删掉 E1 修复之后 check_dispatch.py 还是绿的"
        exit 1
    fi
    echo "== 阳性对照成立：删掉 E1 修复 → check_dispatch.py 变红"
    exit 0
fi

# ---- 11：版面（doppler_layout.h 是 gen_layout.py 生成的，同样只改副本）----
if [ "$CTRL" = "11" ]; then
    cp "$APP/app/doppler_layout.h" "$NEG/doppler_layout.h"
    python - "$NEG/doppler_layout.h" <<'PY'
import io, sys
path = sys.argv[1]
s = io.open(path, encoding='utf-8').read()
# Deliberately overlap the RUN step with the velocity and remove both TX labels.
old = '{ 1, 0, 2, 126, 39, "$*s" },'
assert s.count(old) == 1, s.count(old)
s = s.replace(old, '{ 1, 0, 0, 7, 39, "$*s" },')
for pg, y in ((7, 16), (8, 18)):
    old = '{ %d, 0, 0, 2, %d, "TX $Y" },\n' % (pg, y)
    assert s.count(old) == 1, (pg, s.count(old))
    s = s.replace(old, '')
io.open(path, 'w', encoding='utf-8', newline='').write(s)
PY
    echo "== 破坏方式：把 \$*s 移到 7,39 压在 \$H 上，删掉 page 7/8 的 TX \$Y（E3/E4）"
    echo "== 与原件差异："
    diff -u "$APP/app/doppler_layout.h" "$NEG/doppler_layout.h" | sed -n '1,40p' || true
    echo
    if PYTHONIOENCODING=utf-8 python "$SIM/check_layout_overlap.py" --layout "$NEG/doppler_layout.h"; then
        echo "!! 阳性对照**失败**：把版面改回重叠之后 check_layout_overlap.py 还是绿的"
        exit 1
    fi
    echo "== 阳性对照成立：版面回退 → check_layout_overlap.py 变红"
    exit 0
fi

# ---- 其余：在 doppler.c 的副本上打补丁 ----
cp "$APP/app/doppler.c" "$NEG/doppler.c"

# 锚点打不上时把它拆成显式的一类失败（exit 2），别和"补丁打上了但场景没变红"混在一起。
if ! PYTHONIOENCODING=utf-8 python - "$CTRL" "$NEG/doppler.c" <<'PY'

import io, re, sys

ctrl, path = sys.argv[1], sys.argv[2]
s = io.open(path, encoding='utf-8').read()
orig = s
what = ''
N = -1


def sub(old, new, expect):
    global s
    n = s.count(old)
    assert n == expect, (ctrl, n, expect)
    s = s.replace(old, new)


if ctrl == '1':
    # Bug 1（doppler.c:955-967）：手机交还控制权后必须重装表项并回标称下行频点
    sub("                last_freq = 0;\n                dph_tune_safe(cur_entry.freq10);\n",
        "                last_freq = 0;\n                /* [NEG-CTRL-1] 交还不回标称频点（Bug 1 复发） */\n", 1)
    what = '删掉 DOPPLER_SetExtControl(false) 里的 dph_tune_safe(cur_entry.freq10)（交还后停在手机塞进来的 AOS 偏移）'

elif ctrl == '2':
    # 回就绪页必须把芯片拉回表项标称频点（doppler.c:683-689）
    sub("    if (select_next)\n        dph_select_next_pass();\n    if (hdr_valid)\n        dph_tune_safe(cur_entry.freq10);\n",
        "    if (select_next)\n        dph_select_next_pass();\n    /* [NEG-CTRL-2] 回就绪页不再回标称频点 */\n", 1)
    what = '删掉「RUN/PRE/POST → READY」分支里的 dph_tune_safe(cur_entry.freq10)'

elif ctrl == '3':
    # 进页/接管顶 5 W：dph_save_radio() 与 DOPPLER_Start() 各写 gTxVfo / gRxVfo 两处
    s, n = re.subn(r"(?m)^(\s*)(gTxVfo|gRxVfo)->OUTPUT_POWER = OUTPUT_POWER_HIGH;$",
                   r"\1/* [NEG-CTRL-3] 进页不再顶到 5 W（\2） */", s)
    assert n == 4, n
    what = '删掉四处 OUTPUT_POWER_HIGH 赋值（dph_save_radio 的 gTxVfo/gRxVfo + DOPPLER_Start 的 gTxVfo/gRxVfo）'

elif ctrl == '4':
    # 越过末样点必须钉在 LOS 样点（doppler.c:277-279 与 290-292）
    sub("    uint32_t idx = (uint32_t)el / step;\n    if (idx >= cur_entry.pts)\n        idx = (uint32_t)(cur_entry.pts - 1u);\n",
        "    uint32_t idx = (uint32_t)el / step;   /* [NEG-CTRL-4] 尾段不钉住 */\n", 1)
    sub("    uint32_t idx = (uint32_t)el_ms / step;\n    if (idx >= cur_entry.pts)\n        idx = (uint32_t)(cur_entry.pts - 1u);\n",
        "    uint32_t idx = (uint32_t)el_ms / step;   /* [NEG-CTRL-4] 尾段不钉住 */\n", 2)
    what = '删掉 dph_cur_off_hz()/dph_rx_freq_at() 的「越过末样点钉在 LOS」钳位（尾段回放）'

elif ctrl == '6':
    # PTT 与侧键一现在共用一条释放路径。
    sub("            GENERIC_Key_PTT(false);\n            gMonitor = false;\n",
        "            /* [NEG-CTRL-6] 松手不再交还 PTT */\n            gMonitor = false;\n", 1)
    what = '删掉 dph_handle_tx() 松手分支的 GENERIC_Key_PTT(false)（载波交不还）'

elif ctrl == '8':
    # 纯接收星（up10 == 0）上 $Z 也必须画出来（doppler.c:1268）
    sub('if (cur_entry.up10 == 0u && strstr(it->text, "$Y") != NULL)',
        'if (cur_entry.up10 == 0u && (strstr(it->text, "$Y") != NULL || strstr(it->text, "$Z") != NULL))   /* [NEG-CTRL-8] */', 1)
    what = '让 DPH_DrawPage 又把含 $Z 的整条跳过（纯接收星换音后屏上不说话）'

elif ctrl == '9':
    # E5：负 elapsed 合法，上界判据不许把 ▲/▼ 跳到尾（doppler.c:849-851）
    sub("            if (next_ms < 0) next_ms = 0;\n",
        "            if (next_ms < 0) next_ms = (total_ms > 0) ? (total_ms - 1) : 0;   /* [NEG-CTRL-9] */\n", 1)
    what = '把负 elapsed 钳到 total-1（E5：开跑后按 ▲ 一按就跳尾音页）'

elif ctrl == '12':
    # 就绪页不在准入相位集合里（doppler.c:140-146）
    sub("    return (phase == DPH_PHASE_RUN ||\n",
        "    return (phase == DPH_PHASE_READY ||   /* [NEG-CTRL-12] */\n            phase == DPH_PHASE_RUN ||\n", 1)
    what = '把 DPH_PHASE_READY 塞回 dph_tx_allowed() 的准入相位（就绪页也能起发）'

elif ctrl == '13':
    # 步进/带宽必须常驻（doppler.c:1260-1267）
    sub("        if (it->font == 4) {\n            DPH_Progress(it->x, (int16_t)it->y);\n            continue;\n        }\n",
        "        if (strstr(it->text, \"$*\") != NULL) continue;   /* [NEG-CTRL-13] */\n        if (it->font == 4) {\n            DPH_Progress(it->x, (int16_t)it->y);\n            continue;\n        }\n", 1)
    what = '让含 $* 的步进/带宽整条永不绘制（E9：按过才有）'

elif ctrl == '15':
    sub("    int32_t dir = (Key == KEY_UP) ? -1 : 1;",
        "    int32_t dir = (Key == KEY_UP) ? 1 : -1;   /* [NEG-CTRL-15] */", 1)
    what = '把 ▲▼ 的时间轴方向反回去（▲ 又变成往前推）'

elif ctrl == '16':
    # CAL CRC：写入/读出必须同一个口径（doppler.c:313 与 428）
    sub("cal.crc == crc16_ccitt((const uint8_t *)&cal, offsetof(dph_cal_t, crc)))",
        "cal.crc == crc16_ccitt((const uint8_t *)&cal, sizeof(cal) - sizeof(cal.crc)))   /* [NEG-CTRL-16] */", 1)
    what = '把读出侧 CRC 口径改成把 crc 自己也算进输入（校准永远读不回来 → 时钟丢失）'

elif ctrl == '17':
    # 亚音必须早于 PA 写进芯片（doppler.c:571-574）
    sub("        BK4819_SetCTCSSFrequency(active_tone10);\n",
        "        /* [NEG-CTRL-17] 亚音不再预写进芯片 */\n", 1)
    what = '删掉 PTT 按下时的 BK4819_SetCTCSSFrequency（亚音又晚于 PA 落地）'

elif ctrl == '19':
    # 武装失败必须给反馈（doppler.c:817-821）
    sub("                    gBeepToPlay = BEEP_500HZ_60MS_DOUBLE_BEEP_OPTIONAL;\n",
        "                    /* [NEG-CTRL-19] 武装失败的拒绝反馈被删（又变静默） */\n", 1)
    what = '删掉长按 M 武装失败时的双响（又回到静默丢武装）'

elif ctrl == '20':
    # 手机接管（ext_ctrl）时不许武装（doppler.c:817）
    sub("                if (!clock_set || ext_ctrl) {\n",
        "                if (!clock_set) {   /* [NEG-CTRL-20] ext_ctrl 也允许武装 */\n", 1)
    what = 'ext_ctrl（手机占着 PLL）时又允许偷偷武装（到点仍然跑不起来）'

elif ctrl == '21':
    sub('static const uint16_t ring[] = { 670u, 744u, 1413u, 0u };',
        'static const uint16_t ring[] = { 670u, 744u, 1413u };   /* [NEG-CTRL-21] "关"站被删掉 */', 1)
    what = '把"关"这一站从音环里删掉（141.3 之后直接跳表值，哑音关不掉）'

elif ctrl == '22':
    # v7.0.0 表项自检（doppler.c dph_entry_valid）：删掉它，坏表就能把采样指针带出 64 KiB 表区
    sub("""    if (!dph_entry_valid(&cur_entry)) {
        memset(&cur_entry, 0, sizeof(cur_entry));
        hdr_valid = false;
        phase = DPH_PHASE_EMPTY;
        return false;
    }
""",
"    /* [NEG-CTRL-22] 表项自检被删（坏表照跑：pts/data_off/freq10 随便坏） */\n", 1)
    what = '删掉 dph_load_entry 里的 dph_entry_valid 自检（坏表照跑）'

elif ctrl == '23':
    # KEY_6 功率三档环（HIGH -> MID -> LOW1）：退回旧的 (pwr+1)%3 假环（只落在 USER/LOW1/LOW2）
    sub("""            if (pwr == OUTPUT_POWER_HIGH) pwr = OUTPUT_POWER_MID;
            else if (pwr == OUTPUT_POWER_MID) pwr = OUTPUT_POWER_LOW1;
            else pwr = OUTPUT_POWER_HIGH;""",
        "            pwr = (uint8_t)((pwr + 1u) % 3u); /* [NEG-CTRL-23] 退回旧 %3 假环 */", 1)
    what = 'KEY_6 功率环退回旧的 (OUTPUT_POWER+1)%3（落在 USER/LOW1/LOW2，切不到 MID/HIGH）'

elif ctrl == '24':
    # dph_restore_radio() 退页硬件恢复：删掉 gFlagReconfigureVfos 与回写原频
    sub("""    if (saved_rx_freq != 0u)
        dph_set_freq(saved_rx_freq);
    gFlagReconfigureVfos              = true;""",
        "    /* [NEG-CTRL-24] 退页不写回芯片原频也不置 gFlagReconfigureVfos */", 1)
    what = '删掉 dph_restore_radio() 写回芯片原频与 gFlagReconfigureVfos（退页硬件停在卫星频）'

elif ctrl == '25':
    # dph_aos_left_sec() 跨日差：删掉 day_diff 乘 86400（明天同时间误判今日已到点）
    sub("return day_diff * 86400 + (aos_s - (int32_t)clk_sec);",
        "return (aos_s - (int32_t)clk_sec); /* [NEG-CTRL-25] 丢弃日期差 */", 1)
    what = '删掉 dph_aos_left_sec() 的跨日偏移（次日过境在当天同钟点误触发自动开跑）'

elif ctrl == '26':
    sub("        GENERIC_Key_PTT(true);\n",
        "        DOPPLER_ApplyTx(DOPPLER_TxFrequency());\n        GENERIC_Key_PTT(true);\n", 1)
    what = '拒发判断之前就改频率、亚音和功率'

elif ctrl == '27':
    sub("    dph.rx_pending = dph_tx_busy();", "    dph.rx_pending = false;", 1)
    what = '松键后不等电台结束尾音就抢写下行'

else:
    raise SystemExit('未知对照编号：' + ctrl)

assert s != orig, 'patch produced no change'
io.open(path, 'w', encoding='utf-8', newline='').write(s)
print('== 破坏方式：' + what)

PY
then
    echo "!! 对照 $CTRL 的补丁锚点在当前 App/app/doppler.c 里找不到（doppler.c 又改过，negctl.sh 的 old 串过期）"
    echo "!! 这是脚本落后，不是固件退步：按现行原文重锚该条 old 串后重跑"
    exit 2
fi

echo "== 补丁副本：$NEG/doppler.c（固件源码未动）"
echo "== 与原件差异："
diff -u "$APP/app/doppler.c" "$NEG/doppler.c" | sed -n '1,40p' || true
echo

case "$CTRL" in
    1) RUN=("s11") ;;
    2) RUN=("s5") ;;
    3) RUN=("s3") ;;
    4) RUN=("s4") ;;
    6) RUN=("s5") ;;
    8) RUN=("s6") ;;
    9) RUN=("s7") ;;
    12) RUN=("s5") ;;
    13) RUN=("s7") ;;
    15) RUN=("s7") ;;
    16) RUN=("s9") ;;
    17) RUN=("s10") ;;
    19) RUN=("s11") ;;
    20) RUN=("s11") ;;
    21) RUN=("s12") ;;
    22) RUN=("s13") ;;
    23) RUN=("s3") ;;
    24) RUN=("s3") ;;
    25) RUN=("s11") ;;
    26|27) RUN=("s23") ;;
esac
# 注意：别写成 `[ -n "$SCEN" ] && RUN=("$SCEN")` —— MSYS bash 在 set -e 下
# 会在这里直接退出（trace 到这一行就没了，后面 build.sh 一次都没跑）。
if [ -n "$SCEN" ]; then
    RUN=("$SCEN")
fi

SIM_OUT="$NEG" DOPPLER_SRC="$NEG/doppler.c" bash "$SIM/build.sh" "${RUN[0]}"
