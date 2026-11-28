#!/usr/bin/env bash
# gate.sh —— 整个仓库的唯一总闸门：一条命令判断"这份工作树现在能不能用"。
#
# 五步，缺一不可：
#   1 固件编译      build_fw.bat → firmware/build/Fusion/f4hwn.fusion.bin（bin 产出才算过）
#   2 仿真全场景    firmware/tests/sim/build.sh all（仿真固件真解析 mktable 产的表）
#   3 负控对照      negctl.sh 9：故意改坏固件，必须**变红**（红=负控生效，绿=假绿）
#   4 PC 校验       pctool/verify/verify_all.sh --fast
#   5 App 单测+APK  app/verify.sh --build
#
# 退出码：0 全绿；1 有失败；2 有跳过/告警（黄）。跳过绝不算通过。
# 用法：bash gate.sh [--only 1,4] [--list]；日志落 shared/devloop/evidence/gate-<时间>/
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$HERE"
STAMP="$(date +%Y-%m-%d_%H%M%S)"
EV="${GATE_EV:-$HERE/shared/devloop/evidence/gate-$STAMP}"
mkdir -p "$EV"

# ── 已知跳过白名单 ─────────────────────────────────────────────────────────
# 跳过只有两种：白名单里的常态，和今天新冒出来的。后者必须黄（并打出原文），
# 否则"跳过"就成了永久免检黑箱。每条都绑定**可核对的证据**（哪个文件、什么模式、
# 应该出现几次）：对不上（找不到 / 次数变少）就是白名单自己失效 —— 直接红。
# 格式：id|一句原因|证据文件（可含通配）|必须命中的 ERE|期望条数
KNOWN_SKIPS=(
  "display-layer|--fast 模式不跑显示层（第 9 层要真机）|$EV/4-pcverify.log|显示层：跳过（--fast）|1"
  "s9-ppm|v7 的 s9 是时间校准页，ppm 写盘已无 UI 入口（覆盖缺口）|$HERE/firmware/tests/sim/out/all.log|^\[ SKIP \] s9 ppm|1"
  "sstv-assume|SSTV 用例 assumeTrue 跳过（缺真机/音频输入）|$HERE/app/app/build/test-results/testDebugUnitTest/TEST-*Sstv*.xml|<skipped|4"
)
KNOWN_N=0; STALE_N=0; NEW_N=0; NEWTXT=""

ONLY=""
while [ $# -gt 0 ]; do
  case "$1" in
    --only) ONLY="${2:-}"; shift 2 ;;
    --list) printf "1 固件编译\n2 仿真全场景\n3 负控对照\n4 PC 校验\n5 App 单测+APK\n6 跳过审计\n"; exit 0 ;;
    *) echo "未知参数：$1（用法：gate.sh [--only 1,4] [--list]）" >&2; exit 2 ;;
  esac
done
want() {
  [ -z "$ONLY" ] && return 0
  case ",$ONLY," in *",$1,"*) return 0 ;; *) return 1 ;; esac
}

C_R=""; C_G=""; C_Y=""; C_0=""
if [ -t 1 ] && [ "${TERM:-}" != "dumb" ]; then
  C_R=$(printf "\033[31m"); C_G=$(printf "\033[32m"); C_Y=$(printf "\033[33m"); C_0=$(printf "\033[0m")
fi

declare -a I=() N=() R=() RC=() S=() K=()
record() { I+=("$1"); N+=("$2"); R+=("$3"); RC+=("$4"); S+=("$5"); K+=("$6"); }
to() {  # to <秒> <命令...>
  local t="$1"; shift
  if command -v timeout >/dev/null 2>&1; then timeout "$t" "$@"; else "$@"; fi
}
count() {  # count <文件> <ERE>
  local n="0"
  if [ -f "$1" ]; then n=$(grep -cE "$2" "$1" 2>/dev/null || true); fi
  printf "%s" "${n:-0}"
}
firsterr() {  # firsterr <文件>：抓第一条像错误的行（回报用）
  [ -f "$1" ] && grep -iEm1 "error|错误|失败|FAIL|cannot|找不到" "$1" 2>/dev/null || true
}

# ── 1 固件编译 ──────────────────────────────────────────────────────────────
step1() {
  local log="$EV/1-firmware.log" t0 rc sec note_restored=""
  local bin="firmware/build/Fusion/f4hwn.fusion.bin"
  if [ ! -f build_fw.bat ]; then record 1 "固件编译" "跳过" 2 0 "build_fw.bat 不在仓库根"; return; fi
  if ! command -v cmd.exe >/dev/null 2>&1; then record 1 "固件编译" "跳过" 2 0 "没有 cmd.exe，无法跑 .bat（非 Windows shell）"; return; fi
  t0=$(date +%s)
  # 不许 rm：编译失败时把上一版好的 bin 删了，就是"闸门红 + 连可烧的固件都没了"。
  # 先挪到 .prev-gate，成功才丢，失败原样还原。
  local prev="$bin.prev-gate"
  [ -f "$bin" ] && mv -f "$bin" "$prev"
  # MSYS 会把 //c 和 /c 后面的参数当路径改写，必须关掉转换再用 cmd /c
  to 3000 env MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" cmd.exe /c build_fw.bat >"$log" 2>&1 </dev/null; rc=$?
  sec=$(( $(date +%s) - t0 ))
  if [ "$rc" -eq 0 ] && [ -f "$bin" ]; then
    rm -f "$prev"
    record 1 "固件编译" "通过" 0 "$sec" "bin $(stat -c%s "$bin") B"
  else
    [ -f "$prev" ] && mv -f "$prev" "$bin" && note_restored="（旧 bin 已还原）"
    record 1 "固件编译" "失败" "$rc" "$sec" "rc=$rc · $(firsterr "$log")${note_restored:-}"
  fi
}

# ── 2 仿真全场景 ────────────────────────────────────────────────────────────
step2() {
  local log="$EV/2-sim.log" t0 rc sec rr p f s
  t0=$(date +%s)
  PYTHONIOENCODING=utf-8 python firmware/tests/sim/mktable.py >"$EV/2-mktable.log" 2>&1; rr=$?
  if [ "$rr" -ne 0 ]; then
    record 2 "仿真全场景" "失败" "$rr" "$(( $(date +%s) - t0 ))" "mktable.py 生成表镜像失败 · $(firsterr "$EV/2-mktable.log")"
    return
  fi
  FW="$HERE/firmware" to 1800 bash firmware/tests/sim/build.sh all >"$log" 2>&1; rc=$?
  sec=$(( $(date +%s) - t0 ))
  local alog="firmware/tests/sim/out/all.log"
  # 只数结论行 `RESULT: OK  (fail=N skip=M)`。中间那些 [ PASS ] 是断言条数，
  # 不是用例数 —— 拿它当"用例数"报出去，跟别人数出来的就对不上（139 vs 125）。
  local verdict f s checks
  verdict=$(sed -nE "s/^RESULT: ([A-Z]+).*/\1/p" "$alog" | tail -1)
  f=$(sed -nE "s/.*fail=([0-9]+).*/\1/p" "$alog" | tail -1)
  s=$(sed -nE "s/.*skip=([0-9]+).*/\1/p" "$alog" | tail -1)
  checks=$(count "$alog" "^\[ (PASS|FAIL) \]")
  if [ -z "$verdict" ]; then
    record 2 "仿真全场景" "失败" "${rc:-1}" "$sec" "没有 RESULT 结论行（构建没跑到收尾）· $(firsterr "$alog")"
  elif [ "$verdict" = "OK" ] && [ "${rc:-1}" -eq 0 ]; then
    record 2 "仿真全场景" "通过" 0 "$sec" "verdict=OK fail=${f:-?} skip=${s:-?} checks=$checks"
  else
    record 2 "仿真全场景" "失败" "${rc:-1}" "$sec" "verdict=$verdict fail=${f:-?} skip=${s:-?} · $(firsterr "$alog")"
  fi
}

# ── 3 负控对照（必须能红）───────────────────────────────────────────────────
step3() {
  local log="$EV/3-negctl.log" t0 rc sec
  local nlog="firmware/tests/sim/out/neg/all.log"
  t0=$(date +%s)
  to 1800 bash firmware/tests/sim/negctl.sh 9 >"$log" 2>&1; rc=$?
  sec=$(( $(date +%s) - t0 ))
  local verdict f flines
  verdict=$(sed -nE "s/^RESULT: ([A-Z]+).*/\1/p" "$nlog" | tail -1)
  f=$(sed -nE "s/.*fail=([0-9]+).*/\1/p" "$nlog" | tail -1)
  flines=$(count "$nlog" "^\[ FAIL \]")
  if grep -q "锚点" "$log"; then
    record 3 "负控对照" "失败" 2 "$sec" "负控脚本落后：锚点在 doppler.c 里找不到，负控没真跑"
  elif [ "$verdict" = "FAIL" ]; then
    record 3 "负控对照" "通过" 0 "$sec" "负控红 verdict=FAIL fail=${f:-?}（$flines 条断言报错）—— 改坏的固件被抓住了"
  elif [ -z "$verdict" ]; then
    record 3 "负控对照" "失败" "${rc:-1}" "$sec" "负控没有 RESULT 结论行（负控没真跑到收尾）· $(firsterr "$nlog")"
  else
    record 3 "负控对照" "失败" 0 "$sec" "负控没抓到：verdict=$verdict（改坏的固件仍然全绿，假绿）"
  fi
}

# ── 4 PC 校验 ───────────────────────────────────────────────────────────────
step4() {
  local log="$EV/4-pcverify.log" t0 rc sec ok warn skip
  t0=$(date +%s)
  PYTHONIOENCODING=utf-8 bash pctool/verify/verify_all.sh --fast >"$log" 2>&1; rc=$?
  sec=$(( $(date +%s) - t0 ))
  # 每层一条结论行（N/14 … → OK / → 有告警 / → 失败），数结论行，不数中间输出。
  ok=$(count "$log" "→ OK"); warn=$(count "$log" "→ 有告警"); skip=$(count "$log" "跳过")
  local layers; layers=$(grep -o "/14" "$log" | wc -l | tr -d " ")
  # 告警（verify_all 的 rc=2 层）不算失败，但要摆在关键数字里；
  # 跳过在这里只报数，是否算黄由第 6 步「跳过审计」对着白名单判。
  if [ "$rc" -eq 0 ]; then
    record 4 "PC 校验" "通过" 0 "$sec" "层=${layers:-?} OK=$ok 告警=$warn 跳过=$skip"
  else
    record 4 "PC 校验" "失败" "$rc" "$sec" "rc=$rc · $(firsterr "$log")"
  fi
}

# ── 5 App 单测 + assembleDebug ──────────────────────────────────────────────
step5() {
  local log="$EV/5-app.log" t0 rc sec apk
  t0=$(date +%s)
  to 3000 bash app/verify.sh --build >"$log" 2>&1; rc=$?
  sec=$(( $(date +%s) - t0 ))
  apk="app/app/build/outputs/apk/debug/app-debug.apk"
  [ -f "$apk" ] || apk="app/build/outputs/apk/debug/app-debug.apk"
  # 用例数只认 JUnit XML：gradle 控制台的 "N PASSED" 行数 != 用例数（大量用例不逐条打印），
  # 拿它当数字会少报（39 vs 205）。failure/error>0 判红，skipped>0 算"有跳过"。
  local xml="app/app/build/test-results/testDebugUnitTest" cases fails skips
  cases=$(grep -ho "<testcase" "$xml"/*.xml 2>/dev/null | wc -l | tr -d " ")
  fails=$(grep -hoE "<(failure|error) " "$xml"/*.xml 2>/dev/null | wc -l | tr -d " ")
  skips=$(grep -ho "<skipped" "$xml"/*.xml 2>/dev/null | wc -l | tr -d " ")
  cases=${cases:-0}; fails=${fails:-0}; skips=${skips:-0}
  if [ "$rc" -eq 2 ] && grep -q "找不到 gradle" "$log"; then
    record 5 "App 单测+APK" "跳过" 2 "$sec" "gradle 不在（GRADLE_DIR 未设且两处候选都没有）"
  elif [ "${rc:-1}" -ne 0 ]; then
    record 5 "App 单测+APK" "失败" "$rc" "$sec" "rc=$rc · $(firsterr "$log")"
  elif [ "$cases" -eq 0 ]; then
    record 5 "App 单测+APK" "失败" 0 "$sec" "junit XML 里 0 个 testcase（测试没真跑，不算通过）"
  elif [ ! -f "$apk" ]; then
    record 5 "App 单测+APK" "失败" 0 "$sec" "cases=$cases 但 apk 没产出"
  elif [ "$fails" -gt 0 ]; then
    record 5 "App 单测+APK" "失败" 0 "$sec" "cases=$cases fail=$fails skip=$skips"
  elif [ "$skips" -gt 0 ]; then
    record 5 "App 单测+APK" "通过" 0 "$sec" "cases=$cases fail=0 skip=$skips（是否算黄看第 6 步审计）· apk $(stat -c%s "$apk") B"
  else
    record 5 "App 单测+APK" "通过" 0 "$sec" "cases=$cases fail=0 skip=0 · apk $(stat -c%s "$apk") B"
  fi
}

# ── 6 跳过审计：已知跳过 vs 新冒出来的跳过 ──────────────────────────────────
# 判据只有一条：**实际出现的每一条跳过**都必须能对上白名单里的某条证据模式；
# 白名单自己也要对得上（0 次命中 / 次数变少 = 失效条目 → 红）。
audit_skips() {
  local log="$EV/6-skip-audit.log" obs="$EV/6-skips-observed.log"
  local t0 sec e id why glob pat exp got line cov
  t0=$(date +%s); : >"$log"
  KNOWN_N=0; STALE_N=0; NEW_N=0; NEWTXT=""
  for e in "${KNOWN_SKIPS[@]}"; do
    IFS="|" read -r id why glob pat exp <<<"$e"
    if ! ls $glob >/dev/null 2>&1; then
      printf "NOCASE %s 证据文件不存在：%s（这一步没跑？跳过无法核对）\n" "$id" "$glob" >>"$log"
      NEW_N=$((NEW_N+1)); NEWTXT="$NEWTXT
· [$id] 证据文件不存在（$glob），该条跳过无法核对"
      continue
    fi
    got=$(grep -hoE "$pat" $glob 2>/dev/null | wc -l | tr -d " ")
    if [ "$got" -eq 0 ]; then
      printf "STALE %s 白名单条目不成立：%s 里 0 次命中 /%s/\n" "$id" "$glob" "$pat" >>"$log"
      STALE_N=$((STALE_N+1))
    elif [ "$got" -lt "$exp" ]; then
      printf "SHRINK %s 期望 %s 实际 %s（跳过变少了，白名单该删/该改）\n" "$id" "$exp" "$got" >>"$log"
      STALE_N=$((STALE_N+1))
    else
      [ "$got" -gt "$exp" ] && printf "GROW %s 期望 %s 实际 %s\n" "$id" "$exp" "$got" >>"$log"
      printf "OK %s x%s\n" "$id" "$got" >>"$log"
      KNOWN_N=$((KNOWN_N+exp))
    fi
  done
  { grep -hE "^\[ SKIP \]" "$HERE/firmware/tests/sim/out/all.log" 2>/dev/null
    grep -hE "跳过" "$EV/4-pcverify.log" 2>/dev/null
    grep -h "<skipped" "$HERE"/app/app/build/test-results/testDebugUnitTest/TEST-*.xml 2>/dev/null
  } >"$obs"
  while IFS= read -r line; do
    [ -z "$line" ] && continue
    cov=0
    for e in "${KNOWN_SKIPS[@]}"; do
      IFS="|" read -r id why glob pat exp <<<"$e"
      printf "%s" "$line" | grep -qE "$pat" && { cov=1; break; }
    done
    [ "$cov" -eq 0 ] && { NEW_N=$((NEW_N+1)); NEWTXT="$NEWTXT
· 白名单外的跳过：$line"; }
  done <"$obs"
  sec=$(( $(date +%s) - t0 ))
  if [ "$STALE_N" -gt 0 ]; then
    record 6 "跳过审计" "失败" 1 "$sec" "白名单 $STALE_N 条对不上证据（失效条目会变成藏垃圾的地方）"
  elif [ "$NEW_N" -gt 0 ]; then
    record 6 "跳过审计" "有跳过" 2 "$sec" "白名单外跳过 $NEW_N 条"
  else
    record 6 "跳过审计" "通过" 0 "$sec" "已知跳过 $KNOWN_N 条，全部对上证据"
  fi
}

echo "== gate @ $(hostname 2>/dev/null || echo local)  $(date "+%Y-%m-%d %H:%M:%S")"
echo "   日志：$EV"

want 1 && step1; want 2 && step2; want 3 && step3; want 4 && step4; want 5 && step5; want 6 && audit_skips

echo
printf "%-3s %-14s %-6s %-7s %s\n" "#" "步骤" "结果" "耗时" "关键数字"
printf "%s\n" "-------------------------------------------------------------------------------"
bad=0; yellow=0
for i in "${!I[@]}"; do
  case "${R[$i]}" in
    通过) col="$C_G" ;;
    失败) col="$C_R"; bad=1 ;;
    *) col="$C_Y"; yellow=1 ;;
  esac
  printf "%-3s %-14s ${col}%-6s${C_0} %-7s %s\n" "${I[$i]}" "${N[$i]}" "${R[$i]}" "${S[$i]}s" "${K[$i]}"
  printf "%s\t%s\t%s\trc=%s\t%s\t%s\n" "${I[$i]}" "${N[$i]}" "${R[$i]}" "${RC[$i]}" "${S[$i]}" "${K[$i]}" >> "$EV/summary.tsv"
done
printf "%s\n" "-------------------------------------------------------------------------------"

if [ "$bad" -ne 0 ]; then echo "${C_R}== 闸门红：有步骤失败${C_0}（退出码 1）"; out=1
elif [ "$yellow" -ne 0 ]; then echo "${C_Y}== 闸门黄：有跳过/告警，不算通过${C_0}（退出码 2）"; out=2
else echo "${C_G}== 全绿（已知跳过 ${KNOWN_N} 条）${C_0}（退出码 0）"; out=0
fi
[ -n "$NEWTXT" ] && { echo "${C_Y}白名单外的跳过（原文）：${C_0}"; printf "%s\n" "$NEWTXT"; }
printf "%s\t%s\t%s\trc=%s\t%s\t%s\n" "0" "整轮退出码" "$( [ "$out" -eq 0 ] && echo 通过 || { [ "$out" -eq 1 ] && echo 失败 || echo 有跳过; } )" "$out" "-" "0=全绿 2=黄 1=红" >> "$EV/summary.tsv"
echo "证据：$EV"
exit "$out"