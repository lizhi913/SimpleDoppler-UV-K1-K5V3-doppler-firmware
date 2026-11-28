# HANDOFF.md 体检差异单（数字与结论一致性）

> **给谁看**：改 `HANDOFF.md` 的人、复核数字的人。**解决什么**：28 条改动各自凭什么改，以及当时标 `[待确认]` 的项现在有答案没有。**怎么用**：按编号查改动，末尾 §三 是没拿到证据的项。

## 结论摘要（2026-11-28 13:28 复核）

- **#2（7.0 `doppler.c` 差 2526 行）已推翻**：去掉缩进后只差 52 行（40 增 12 删），7 组真差异已补；现在 `git diff --stat 2a49626..HEAD -- firmware/App/app/doppler.c` 为空。
- **#7（沙箱不能编 arm）已推翻**：`build_fw.bat` rc=0、15 s、bin 127,462 B；工具链 Arm GNU 14.2.1 在 `%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin`。
- **#12/#13 的 24 B 差仍在**：`artifacts/f4hwn.fusion.image.bin` 118,232 B（`f520ead` 时点）vs 本轮构建 118,256 B —— artifacts 里那份不是当前 HEAD 的产物，不能当回归基线。
- **待确认里有 1 条已有答案**：「210 对 110」→ `data/sat_freq.json` 实测 210 颗，110 是 2026-11-13 旧文的时点值；另 `app/app/src/main/assets/freqs.json` 225 颗、`data/amateur_allow.json` 的 `keep` 227 颗。
- **仍未确认**：`0x0741` 抓屏 903 B（无设备）、真机四项、`flash_gate.sh` 不存在、金样本 az。

---

## 过程记录（2026-11-28 13:00-13:10 原文）

- 日期：2026-11-28 13:00-13:10（Asia/Shanghai）
- 工作树：`C:/Users/13766/Documents/deepseek-harness/doppler`，分支 `exp/paste-63-doppler`，HEAD `c9da0da`
- 改动范围：仅 `HANDOFF.md`（+58 / −35，322 行）+ 本文件。其他文件未动。
- 规矩：每行改动下面都写了「跑过什么命令」或「读了哪一行代码」。拿不到证据的标 `[待确认]` 并列在末尾。

---

## 一、改动明细（行号＝改完后的 HANDOFF.md 行号）

| # | HANDOFF 行 | 改前 | 改后 | 依据（当场证据） |
|---|---|---|---|---|
| 1 | 51-53 | archive 树 `4,830` / `4,604` 文件、快照 `226 MB` | `4,744` / `4,504`、`236,934,219 B = 226 MiB` | `git ls-tree -r HEAD --name-only archive/firmware-7.0.0-base \| wc -l` = 4744；`… firmware-6.3.0` = 4504；`git ls-files -s archive/snapshot-2026-11-12/多普勒-快照.tar.gz` 命中 + `ls -l` = 236934219 |
| 2 | 58 | 「仅差 52 行（2,527 是缩进假象）」 | 保留 52 行，去掉可被误读的旧数 | `git diff --no-index -w archive/firmware-6.3.0/App/app/doppler.c firmware/App/app/doppler.c` → 40 增 12 删 = 52 |
| 3 | 77-79 | `bash gate.sh` 只有一行注释 | 五步（固件/仿真/负控/PC/App）+ 跳过审计 + 绿/黄/红退出码 + `--only` | `grep -n 'step[1-5]\|audit_skips\|KNOWN_SKIPS' gate.sh` → :67/:90/:118/:140/:158/:245、:26 |
| 4 | 81-84 | 编固件用 `<workspace>/tc`、沙箱内不许编 | `cmd.exe /c build_fw.bat`（EXIT=0）+ 等价手编路径（Python313 Scripts） | 实跑 `MSYS_NO_PATHCONV=1 cmd.exe /c build_fw.bat` → EXIT=0；`ls ../tc` 不存在；`ls %LOCALAPPDATA%/Packages/…Python313…/Scripts/cmake.exe` 存在 |
| 5 | 86 | 「回归（九层…）」 | 「回归（**十四层**…）」 | `bash pctool/verify/verify_all.sh --fast` → 输出 14 层：OK 11 / 告警 2 / 跳过 1 |
| 6 | 89-94 | 只有 `build.sh all` 与 `negctl.sh` | 新增/改写四条入口：`bash firmware/tests/sim/build.sh all`、`run_sim.bat`、`run_emu.bat`、`negctl.sh 9`、`negctl_all.sh`（21 条 + 判定口径） | 实跑 `bash firmware/tests/sim/build.sh all` → EXIT=0；`sed -n '1,20p' firmware/tests/sim/run_sim.bat`/`run_emu.bat` 已读（含 8720 控制口在 `sim_gui.c`）；`negctl_all.sh:2` 跑 1..21，:6-13 写判定口径 |
| 7 | 106-119 | 「沙箱限制：arm-none-eabi-gcc.exe … Permission denied，编译必须在 terminal_open」 | 「**沙箱能编（2026-11-28 实测，推翻旧结论）**」+ 工具链/CMake/JDK/Gradle/adb 绝对路径 + TMP 指 `.tmp/logs` | `arm-none-eabi-gcc.exe -c .tmp/probe/t.c -o .tmp/probe/t.o` → rc=0、844 B；`build_fw.bat` EXIT=0；`ls` 逐条确认路径存在 |
| 8 | 161-164 | 只有 4.3 表里一行「仿真 fail=0」 | 新增「**测试能红**纪律」块：新增守卫必须附反控记录（命令+日志）否则无效；单条/批量两种判法；当前 红14+静态2/弃用5/失败0 | `bash firmware/tests/sim/negctl_all.sh` → EXIT=0，末行「阳性对照：红 14 + 静态红 2，弃用 5，失败 0」「RESULT: OK —— 每一条活的守卫都红过」；弃用 4/5/7/14/18 见 `negctl_all.sh:6-13` |
| 9 | 167 | `shared/tools/flash_gate.sh` 无任何状态说明 | 保留「若无先补」并明确「仓里当前没有」 | `ls shared/tools/flash_gate.sh` → No such file or directory |
| 10 | 196-200 | 「禁只有绿、没有红过的测试」+「禁沙箱里硬跑 arm（Permission denied）」 | 前者补「必须附反控记录」；后者改成「禁拿系统 `%TEMP%` 当 TMP」 | 同 #7、#8：沙箱能编，真正会挂的是 `%TEMP%` 写不进去 |
| 11 | 254 | 「当前状态（v7.0.0 基线，2026-11-27）」 | 日期 `2026-11-28` | 本文件全部实测发生在 2026-11-28 |
| 12 | 256 | 「交付 = `f4hwn.fusion.image.bin` 120,408 B + assets 9,190 B」 | `118,232 B` md5 `d65f5617…` + assets `9,190 B` md5 `2de687c3…`（11:50，commit `f520ead`） | `ls -l artifacts/` + `md5sum artifacts/*.bin` |
| 13 | 257 | 无 FLASH/RAM 与 bin 全量数字 | image `118,256 B` md5 `810e9d12…`、assets md5 `a5244911…`、full bin `127,462 B`、**FLASH 117,368 B / 118 KB 97.13%**、**RAM 13,600 B / 16 KB 83.01%** | `.tmp/logs/fwbuild.log`（`cmd.exe /c build_fw.bat`，EXIT=0）+ `md5sum firmware/build/Fusion/*` |
| 14 | 258-263 | 无回归基线数字块 | 新增「回归基线（2026-11-28 13:00 实测）」5 子条：仿真 125/0/1、负控 红14+静态2/弃用5、PC 14 层 OK11/告警2/跳过1、App 32 套件/205/0/4 APK 18,625,050 B、gate 现状**黄 exit 2** | `shared/devloop/evidence/gate-2026-11-28_130029/summary.tsv` 六行原文；App 数字取 JUnit XML（32 套件/205 testcase/failure 0/skipped 4） |
| 15 | 264 | 「抓屏 0x0741（7 页 x 128 B XOR 903 B）」无条件 | 补 `[读码]` 标注 + 明确「未真机抓过」 | `firmware/App/app/uart.c:1153/1157`（0x0741/0x0742 注释） |
| 16 | 265 | 无「7.0 独有能力」条 | 新增 bullet：多启动槽位 0x0720/22/24/26、配置槽 0x0728、自检 0x076A、表命令 0x0760/62/64、抓屏/按键注入，附 uart.c 行号 | `grep -n 'case 0x07' firmware/App/app/uart.c` → 1163/1185/1209/1245/1267/1917/1614/1639/1678/1153/1157；`git status` 确认 `uart.c` 未改 |
| 17 | 268 | 「sat_freq.json 110 颗」 | `210 颗`（NORAD 键）、AO-123 = 61781 下行 436.21 / 上行 145.85 FM、keep 227 | `python -c` 读 `data/sat_freq.json`：`len(sats)`=210，61781 条目字段如上；`amateur_allow.json` keep 227 |
| 18 | 269 | 「6.3 原版 + 5 条修复」 | 「**6.3 原版 + 6 条行为修复**」并列提交：①`7101b2b` ②`3b4a16e`+`d65903c` ③`4f68f0e`→`8d42f76` ④`18375a7`+`75a6dd0` **④b `2a49626`（`doppler.c:633` 边沿锁）** ⑤`91479b1` | `shared/devloop/evidence/fw-bugs-check.md:7-14` + :167-182；`sed -n '629,636p' firmware/App/app/doppler.c` 见 `if (bKeyPressed == side2_down) return;`；`git cat-file -t` 五个提交均存在 |
| 19 | 276 | 「编译环境…PATH+%TEMP%」一句 | 保留并补「别再写『沙箱不能编译』」 | 同 #7 |
| 20 | 278 | 「金样本 az 全 00」只有结论 | 补 `[实测]`：5,368 B md5 `1e0aa979…`、3 条 pts 55/73/31、**159/159 az=0**，并指明修复代码位置 | python 解析 `app/app/src/test/resources/table_v6.golden.bin`：header `<4sBBHII`，样点 `0x1000` 起 159×8 B，第 5 字段全 0；`doppler_core.py:670-675` 注释原文 |
| 21 | 280 | 「已解决 2026-11-28：三端 v6…」无条件 | 补文件行号常量：`doppler.h:15/41/52`、`doppler_core.py`、`TableFormat.kt:37/59`、`mktable.py:23` | `grep -n` 逐个确认（0x001BA000 / 6u / 8u / DPT1 v6 / 0x001BA000 / '<hBHbH'） |
| 22 | 281 | 「排版器 defaultModel 不同步（verify_layout 报 4 条漂移）」 | 「~~已修~~ `verify_layout.py`：一致 32 · 告警 2 · **漂移 0**，含 74 条/9 页逐条一致」 | `verify_all.sh --fast` 层 3 输出原文 |
| 23 | 282-283 | 「差 52 行」无命令；「待编译与真机验」 | 补 diff 命令与 40 增 12 删；回贴分支改「**已编译通过**」，真机四项标 `[待确认]` | 同 #2；`build_fw.bat` EXIT=0；`radio.h:33`/`radio.c:51` 为 `RADIO_ClampDbm` 定义（旧文写 25/50 错） |
| 24 | 284 | 「negctl.sh 误报」无行号原文 | 写清 `negctl.sh:32-35` 是 `SIM=$(cd $(dirname …))` 相对解析，全树 grep 命中 0 | `sed -n '30,36p' firmware/tests/sim/negctl.sh`；`grep -rn '6\.3\|uvk1\|firmware-6' --include='*.sh' --include='*.bat'` → 0 |
| 25 | 286 | 5 条旧待办仍是「待办」 | 全改删除线 + 标注已修提交 | 同 #18 |
| 26 | 287 | 编译环境条 | 失败原因改为「PATH 里没有 + `%TEMP%` 写不进」，不是「沙箱不能编」 | 同 #7 |
| 27 | 288 | 「回贴实验…待编译」 | 「**已编译通过（2026-11-28）**」+ image/FLASH 数字 + uart.c 未改 | 同 #13、#16 |
| 28 | 293-296 | 「14,228 文件、.git 331 MB」 | `14,262` 个文件、`436 MB`；新增 origin URL、push 被 236,934,219 B 快照挡（GitHub 100 MB 硬限）、补丁 `.tmp/patches/0001..0011` | `git ls-files \| wc -l`=14262；`du -sh .git`=436M；`git remote -v`；`ls .tmp/patches\|wc -l`=11；`git ls-files \| grep snapshot` 命中 |

---

## 二、逐条复核结论（用户必查清单对应）

| 清单项 | 文档现值 | 证据 | 状态 |
|---|---|---|---|
| 仿真 PASS/FAIL/SKIP | 125 / 0 / 1 | `firmware/tests/sim/out/all.log`：`RESULT: OK  (fail=0 skip=1)`；`grep -c '\[ PASS \]'`=125 | 一致 |
| 负控条数 | 红 14 + 静态 2 / 弃用 5 / 失败 0 | `negctl_all.log` 末两行 | 一致 |
| App 用例 | 32 套件 / 205 / 0 / 4 | JUnit XML `app/app/build/test-results/testDebugUnitTest` | 一致 |
| PC 十四层 | OK 11 / 告警 2 / 跳过 1 | `pcverify.log` 层 1..14 | 一致（旧文「九层」已改） |
| 固件 bin 大小+md5 | image 118,256 / full 127,462 / assets 9,190 | `build/Fusion` + `md5sum` | 一致 |
| FLASH/RAM | 117,368 B / 118 KB 97.13% · 13,600 B / 16 KB 83.01% | `fwbuild.log` | 一致 |
| 版面 defaultModel 漂移 | 已修，漂移 0 | `verify_layout.py` 输出 | 一致 |
| 金样本 az 全 0 | 仍未关（159/159） | 二进制解析 + `doppler_core.py:670-675` | 一致（旧文只有结论无数字，已补 [实测] 依据） |
| `negctl.sh:34` 误报 | 误报，:32-35 是相对解析 | `sed -n '30,36p'` + 全树 grep 0 | 一致 |
| 「沙箱不能编译」 | 推翻，沙箱能编 | gcc -c rc=0、`build_fw.bat` EXIT=0 | 一致（两处已改） |
| 新入口进命令区 | gate.sh / run_sim.bat / run_emu.bat / build.sh all / negctl_all.sh | 命令区 77-94 行 | 已补 |
| 多普勒 = 6.3 + 6 条修复 | 6 条（含 ④b `2a49626`） | `fw-bugs-check.md:7-14` + `doppler.c:633` | 已改（原 5 条） |
| 7.0 独有能力 | 多启动槽位/自检/抓屏注入/表命令 全在 | `uart.c` 行号 + 分支未改 `uart.c` | 已补 |
| push 被 236 MB 挡 | 236,934,219 B，超 100 MB 硬限 | `ls -l` + `git ls-files` 命中 | 一致（补了具体字节数） |
| 「测试能红」纪律 | 4.3 新增纪律 + 4.6 禁项补反控要求 | `negctl_all.sh` 实测 | 已加 |

---

## 三、`[待确认]` 清单（缺什么写清楚）

1. **artifacts 比当前 HEAD 构建小 24 B**（118,232 vs 118,256）：artifacts 是 11:50 的 `f520ead` 产物，HEAD 是 `c9da0da`。缺：`f520ead` 时刻的 `fwbuild.log`（已被覆盖）与两版 map 文件 diff；补法＝在两个提交上各编一次、比 `firmware.map` 的段大小。
2. **0x0741 抓屏 903 B**：只有 `uart.c:1153` 注释（7 页 × 128 B XOR）。缺：真机 `0x0741` 原始 903 字节 dump 与 PNG 复原校验。
3. **回贴分支真机四项**（开表/追踪/显示/退出恢复）：只有编译证据。缺：真机实录或 `dev_check` 红绿报告。
4. **闪存闸门脚本**：`shared/tools/flash_gate.sh` 当前不存在，文档保留「若无先补」。缺：脚本本体。
5. **金样本 az 关闭路径**：文档给了做法（`gen_golden.py` 喂 10/200/359 重生成 `table_v6_az.golden.bin`），但本轮未生成该文件。缺：新金样本 + 逐字节对比记录。
6. **`data/sat_freq.json` 的 210 vs 旧文 110**：只核了当前 `len(sats)=210`，没查 110 这个数字当年怎么来的（可能是筛选后的可用子集）。缺：`_rules` 筛选前后计数脚本。

---

## 四、复现命令（照抄可重跑）

```bash
cd C:/Users/13766/Documents/deepseek-harness/doppler
bash gate.sh                                  # 五步 + 跳过审计；当前黄 exit 2
bash firmware/tests/sim/build.sh all          # PASS 125 / FAIL 0 / SKIP 1
bash firmware/tests/sim/negctl_all.sh         # 红14+静态2 / 弃用5 / 失败0
bash pctool/verify/verify_all.sh --fast       # 14 层 OK11 告警2 跳过1
bash app/verify.sh --build                    # 32 套件 205 用例 0 失败 4 跳过
MSYS_NO_PATHCONV=1 cmd.exe /c build_fw.bat    # image 118,256 B / FLASH 97.13%
```
