#!/usr/bin/env bash
# 一键跑完全部阳性对照（negctl.sh 1..21）。
#
#   bash firmware/tests/sim/negctl_all.sh
#
# 判定口径不是"脚本退出码"——两类对照的 0/1 含义相反：
#   * doppler.c / app.c / doppler_layout.h 的补丁对照（1..21 除 10/11）：
#     rc=1 = 场景真的红了（对照成立），rc=0 = 破坏之后仍然全绿（假对照，失败），
#     rc=2 = 补丁锚点过期（脚本落后，失败）。
#   * 静态守卫对照（10 = check_dispatch.py，11 = check_layout_overlap.py）：
#     rc=0 = 守卫真的红了（对照成立），rc=1 = 守卫没抓住（假对照，失败）。
#   * 弃用条目（4/5/7/14/18）：rc=0 且输出里有“弃用”，直接跳过。
set -uo pipefail
SIM="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TMP="$SIM/out/negctl_all"
mkdir -p "$TMP"

bad=0
red=0
static_red=0
dep=0

for n in $(seq 1 21); do
    out="$TMP/ctl_$n.log"
    bash "$SIM/negctl.sh" "$n" > "$out" 2>&1
    rc=$?

    if grep -q '弃用-不参与判定' "$out"; then
        printf 'CTRL %-2s  弃用（不参与判定）\n' "$n"
        dep=$((dep + 1))
        continue
    fi

    case "$n" in
        10|11)
            if [ "$rc" -eq 0 ]; then
                printf 'CTRL %-2s  红（静态守卫成立）\n' "$n"
                static_red=$((static_red + 1))
            else
                printf 'CTRL %-2s  !! 假对照：守卫没变红（rc=%s）\n' "$n" "$rc"
                bad=$((bad + 1))
            fi
            ;;
        *)
            if [ "$rc" -eq 1 ]; then
                printf 'CTRL %-2s  红（场景拒绝）  %s\n' "$n" \
                    "$(grep -m1 'FAIL' "$out" | tr -d '\r' | cut -c1-96)"
                red=$((red + 1))
            elif [ "$rc" -eq 2 ]; then
                printf 'CTRL %-2s  !! 补丁锚点过期（negctl.sh 落后于 doppler.c）\n' "$n"
                bad=$((bad + 1))
            else
                printf 'CTRL %-2s  !! 假对照：破坏之后仍然全绿（rc=%s）\n' "$n" "$rc"
                bad=$((bad + 1))
            fi
            ;;
    esac
done

echo
echo "阳性对照：红 ${red} + 静态红 ${static_red}，弃用 ${dep}，失败 ${bad}"
if [ "$bad" -ne 0 ]; then
    echo "RESULT: FAIL —— ${bad} 条对照没抓住破坏（或锚点过期）"
    exit 1
fi
echo "RESULT: OK —— 每一条活的守卫都红过"
