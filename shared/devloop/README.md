# devloop 验证台：我想干什么 → 跑哪条命令 → 看什么算过

给谁看：接这个仓的人（含 AI 代理），要在本机确认「固件还能不能编 / 仿真行为对不对 / 真机上的表读不读得出 / App 单测绿不绿」。
解决什么问题：这仓有 5 条互不依赖的验证链，跑错链子会得出相反结论（只跑 `app/verify.sh` 就说"固件没问题"是最常见的一种）。旧版本文件是按天追加的实验流水账，370 行里没有一条"我该跑哪个"。
怎么用：先扫 §0 拿现状数字（统一口径 = gate 快照），再从 §1–§5 里挑一个场景照抄命令；每个场景末尾写「看什么算过」。技术细节表和协议原文挪到 §6 与附录。
术语：**rc** = 进程退出码（0 成功，非 0 失败）；**gate** = 一次跑完 6 步的总闸门 `gate.sh`；**负控** = 故意把守卫改坏，看测试会不会变红（红了才对）；**快照** = gate 每步的日志目录 `shared/devloop/evidence/gate-<时间戳>/`。

---

## 0. 现状一眼看完（口径：`shared/devloop/evidence/gate-2026-11-28_130853/summary.tsv`）

| 步 | 内容 | 命令 | rc | 判定行 | gate 步骤位置 |
|---|---|---|---|---|---|
| 1 | 固件编译 | `env MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" cmd.exe /c build_fw.bat` | 0 | `[ok] BUILD SUCCEEDED`，`firmware/build/Fusion/f4hwn.fusion.bin` = 127,462 B | `gate.sh:67` |
| 2 | 仿真全场景 | `FW="$PWD/firmware" bash firmware/tests/sim/build.sh all` | 0 | `RESULT: OK  (fail=0 skip=1)`，125 条检查 | `gate.sh:90` |
| 3 | 负控对照 | `bash firmware/tests/sim/negctl.sh 9` | 单跑 1 / gate 记 0 | `RESULT: FAIL  (fail=6 skip=0)` ← **这是期望值** | `gate.sh:118` |
| 4 | PC 校验 | `PYTHONIOENCODING=utf-8 bash pctool/verify/verify_all.sh --fast` | 0 | 14 层 / OK=11 / 有告警=2 / 跳过=1 | `gate.sh:140` |
| 5 | App 单测 + APK | `bash app/verify.sh --build` | 0 | 205 用例 / fail=0 / skip=4 / APK 18,625,050 B | `gate.sh:158` |
| 6 | 跳过审计 | 已知跳过 6 条逐个对证据 | 0 | 6 条全部命中（`gate.sh:26-30` 白名单） | `gate.sh:245` |

一句话：6 步全 rc=0。**步骤 3 的 FAIL 不许变成 OK** —— 负控红了说明"改坏被抓到了"，绿了说明你的守卫根本没咬住。
别混用更早的快照：`gate-2026-11-28_130029/summary.tsv` 六步同样全是 `通过 rc=0`（该文件只有每步 rc，没有整轮退出码列）。

整轮退出码没有落盘：[待确认]。说法来源是 `shared/devloop/evidence/handoff-diff.md` 第 14 条写的「gate 现状黄 exit 2」（当时 PC 层有 2 条告警，按 `gate.sh:11` 的语义 0 全绿 / 1 有失败 / 2 有跳过或告警（黄）会记成 2）。怎么确认：操作员在仓根跑 `bash gate.sh; echo $?`，看末行数字是 0 还是 2 —— 本轮体检没有跑 gate.sh（禁跑），所以这里只写快照里有的东西。

---

## 1. 场景 A：我改了固件代码，想确认还能编、行为没坏

### A1 编译（本机实测 rc=0，15 s）

```bash
export TMP="C:/Users/13766/Documents/deepseek-harness/doppler/.tmp/logs" TEMP="$TMP"
mkdir -p "$TMP"
env MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" cmd.exe /c build_fw.bat </dev/null
```

**看什么算过**：末尾出现 `[ok] BUILD SUCCEEDED`，rc=0，且 `firmware/build/Fusion/f4hwn.fusion.bin` 存在（本机 127,462 B）。别拿字节数当指纹：镜像里编进了 `__DATE__`/`__TIME__`，同源码重编一次大小/md5 都可能变。

工具链从哪来（`build_fw.bat` 的查找顺序）：`%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin` → `%LOCALAPPDATA%\arm-gcc\arm-gnu-toolchain-*` → PATH。本机走第一条，Arm GNU 14.2.1。

「沙箱里不能编 arm 固件」是**错误结论，已推翻**：本条命令 rc=0 实测，证据见 `shared/devloop/evidence/handoff-diff.md` 第 7 条（`arm-none-eabi-gcc.exe -c` rc=0、844 B）。

### A2 仿真（125 条）

```bash
python firmware/tests/sim/mktable.py                        # rc=0
FW="$PWD/firmware" bash firmware/tests/sim/build.sh all     # rc=0
```

**看什么算过**：`firmware/tests/sim/out/all.log` 末行 `RESULT: OK  (fail=0 skip=1)`；`[ PASS ]` 125 行、`[ FAIL ]` 0 行。
skip=1 是 s9 的 ppm：v7 把 s9 改成时间校准页，ppm 写盘没有 UI 入口（`firmware/tests/sim/src/sim_main.c:1455`），白名单 id `s9-ppm` 写的期望就是 1 条（`gate.sh:28`）。

### A3 负控（6 条，改坏了必须被抓）

```bash
bash firmware/tests/sim/negctl.sh 9        # rc=1（1 = 抓到了，正是要的）
bash firmware/tests/sim/negctl_all.sh      # 21 条全量：红 14 + 静态红 2，弃用 5
```

**看什么算过**：`firmware/tests/sim/out/neg/all.log` 末行 `RESULT: FAIL  (fail=6 skip=0)`；**看到 OK 才是坏消息**（说明守卫没咬住被改坏的代码）。
锚点闸门：改了版面/函数名后 `negctl.sh` 会检查自己的补丁锚点还打不打得上，打不上直接 `exit 2`（`negctl.sh:103`），先去重锚，别急着看红绿。

### A4 判定清单

- A1/A2/A3 三步都有 rc=0（A3 是"抓到"形式的 0，对应单跑 rc=1）才算这一轮改动过关。
- 只看 rc 不够：A2 的 fail/skip 数、A3 的 fail 条数都要看。跳过数变多 = 有断言悄悄失效。
- 真机行为**不在**这一组结论里：A 组只证明"PC 上编得动 + 仿真里逻辑对"。

---

## 2. 场景 B：我只想看仿真画面（不碰固件、不开电台）

```bat
cmd.exe /c run_sim.bat --no-pause     :: rc=0
```

它做三件事：宿主 gcc（WinLibs）进 PATH → `bash firmware/tests/sim/build.sh all` → `python firmware/tests/sim/report.py` → 用默认浏览器打开 `shared/devloop/evidence/sim-report.html`（路径在 `run_sim.bat:61` 定义）。

分步等价（三条 rc 都实测过）：`mktable.py` 0 / `build.sh all` 0 / `report.py` 0。缺依赖时它把缺的东西打屏并 `exit /b 1`（`run_sim.bat:37-55`），不会假装绿。

**实测异常（2026-11-28，本机）**：`run_sim.bat` 打完报告后自己打印「[注意] 仿真本身有红灯（build.sh 退出码 2）」，可是同一时刻手工 `bash firmware/tests/sim/build.sh all` 得 rc=0、`out/all.log` 末行是 `RESULT: OK`。`build.sh` 里 `grep -n exit` 只有 `:49`、`:62` 两处 `exit 1`，没有 `exit 2` 分支 → 这个 2 是 cmd 侧取 `%ERRORLEVEL%` 取错，不是仿真失败。`[待确认]` 怎么确认：在 `run_sim.bat` 的 `set "RC=%ERRORLEVEL%"` 后加一行 `echo RC=[%RC%]` 再跑一次，看它到底取到了什么。

---

## 3. 场景 C：真机读表 / 写表

### C1 只读校验（不改 flash，最安全的一条）

```bash
python pctool/verify/verify_table_live.py                # 自动找串口
python pctool/verify/verify_table_live.py --port COM7 --dump 表.bin
```

本机没接电台：rc=2，输出「找不到串口」。退出码语义：0 = 表自洽；1 = 硬错（表头/条目/样点不合规）；2 = 读不到（没口、没回包）。
读表用 `0x0764 → 0x0765`，一次 128 B；表头 16 B（magic `DPT1`）、条目 40 B、样点 8 B/6 B（v6/v5）。

### C2 表区原始 dump

```bash
PYTHONPATH=pctool/verify python pctool/app/dump_region.py --port COM7 --out 表区.bin
```

必须带 `PYTHONPATH=pctool/verify`：脚本里 `import verify_table_live`（`pctool/app/dump_region.py:16`），不带的实测 rc=1 + `ModuleNotFoundError: No module named verify_table_live`（在 `pctool/app/` 里跑也一样）。没接电台时 rc=1 + `SerialException: could not open port COM7`。表区以外的地址不给读（`firmware/App/app/doppler.c:365`）。

### C3 写表（会擦 flash，得有人在机器旁边）

用 PC 工具（`artifacts/SimpleDoppler.exe`）或 App 里的写表按钮。前置闸门：写之前逐扇区认主，判 FOREIGN 就中止、一个字节不动；要放行只能主动解锁 `0x0776`（令牌 `0x31555044`，借 64 次擦除额度，RAM 掉电清零，见附录 L）。

### C4 抓屏与按键注入

`dev_call{cmd:"screenshot"}` → 发 `0x0741`，回 903 B（128×56，7 页 XOR）；`dev_call{cmd:"key",key:"KEY_MENU"}` → 注入按键。命令侧有据（`firmware/App/app/uart.c:1153`、`:1157`、`:1163`），**真机没抓过**（`handoff-diff.md` 第 15 条标的就是这一点）。

### C5 烧固件前必须知道的三条

- slot 0 是主系统，不写不擦；正在运行的那个槽也不烧不擦（`dev_flash` 直接拒）。
- 目标槽已有有效固件时要显式 `force`。
- 烧完跑 `0x0726` 校验 CRC32，设备回的数与文件不一致就别切槽。

---

## 4. 场景 D：只跑 App 单测

```bash
bash app/verify.sh            # rc=0，10 s，32 套件 / 205 用例 / fail 0 / skip 4
bash app/verify.sh --build    # rc=0，另出 apk 18,625,050 B（app/app/build/outputs/apk/debug/app-debug.apk）
bash app/verify.sh --regen     # 重算金样本
```

**看什么算过**：末尾 `== 全绿`，且倒数第二行是 `套件 32 / 用例 205 / 失败 0 / 错误 0 / 跳过 4`。数字对不上就是没过——旧脚本会拿上一轮的 XML 当本轮结果。

四条假绿路径它都堵住了（旧的 `:60` 用 `| grep ... || true` 把 gradle 退出码吃掉）：`NO_XML`=10、`STALE_XML`=11、`ZERO_TESTS`=12、`BROKEN_XML`=13。本机实测过一次 `STALE_XML` 触发：TMP 指错导致 gradle 5 s 就 BUILD FAILED，脚本抓到 XML 是上一轮的旧文件（见 §7 第 1 条）。

skip 4 全在 SSTV 用例的 `assumeTrue`（`SstvEngineTest.kt:30,38`；`SstvEndToEndTest.kt:68,102,121`），白名单 id `sstv-assume` 期望命中的就是 4 条（`gate.sh:29`）。

---

## 5. 场景 E：一把梭全检（gate.sh）

```bash
bash gate.sh              # 0 全绿 / 1 有失败 / 2 有跳过或告警（黄）
bash gate.sh --only 1,4   # 只跑固件编译与 PC 校验
bash gate.sh --list       # 列出 6 个步骤
```

**本轮没有重跑 gate**（任务约束：不许跑 `gate.sh`）。§0 那张表的 rc 与数字全部引自快照 `shared/devloop/evidence/gate-2026-11-28_130853/summary.tsv`；各步单跑的 rc 已在 §1–§4 逐条实测记录。
退出码 2（黄）不等于通过：跳过必须落在白名单里、且证据文件真能命中；新冒出来的跳过会把闸门判黄并把原文打出来（`gate.sh:22-30`）。

---

## 6. 测试细节表（每层到底测什么）

| 层 | 入口 | 条数 | 判定 | 证据位置 |
|---|---|---|---|---|
| 固件编译 | `build_fw.bat` → cmake preset `Fusion` | — | `[ok] BUILD SUCCEEDED` + bin 产出 | `firmware/build/Fusion/f4hwn.fusion.bin` |
| 仿真行为 | `firmware/tests/sim/build.sh all` | 125 检查（fail 0 / skip 1） | 末行 `RESULT: OK` | `firmware/tests/sim/out/all.log` |
| 负控（子集） | `negctl.sh 9` | 6 条 | 末行必须 `RESULT: FAIL` | `firmware/tests/sim/out/neg/all.log` |
| 负控（全量） | `negctl_all.sh` | 21 条 = 红 14 + 静态 2 + 弃用 5 | 末行 `RESULT: OK —— 每一条活的守卫都红过` | 同目录 `all.log`；弃用理由在 `negctl_all.sh:6-13` |
| 版面守卫 | `check_layout_overlap.py` | 74 格 / 9 页 | 无重叠、无出屏 | 读 `App/app/doppler_layout.h`（`check_layout_overlap.py:29`） |
| 帧校验 | `pctool/verify/verify_crc.py` | 第 2 层 | 改坏 1 bit 必须被丢 | `verify_all.sh` 第 2 层 |
| 三端数字 | `pctool/verify/verify_layout.py` | 8 项 | 一致 32 / 告警 2 / 漂移 0 | `handoff-diff.md` 第 22 条 |
| PC 全量 | `verify_all.sh --fast` | 14 层 | OK 11 / 告警 2 / 跳过 1 | 跳过的是显示层（要真机），白名单 `display-layer`（`gate.sh:27`） |
| App | `app/verify.sh` | 32 套件 / 205 用例 | fail 0 / error 0 / skip 4 | `app/app/build/test-results/testDebugUnitTest/*.xml` |
| 跳过审计 | gate 第 6 步 | 6 条白名单 | 每条都要在对的证据文件里命中期望次数 | `gate.sh:26-30` |

---

## 7. 本机踩过的坑（每条都实测过）

1. **别把 TMP 设成 MSYS 路径**。`export TMP=$PWD/.tmp/logs` 会让 Windows 原生工具把它解析成 `C:/c/Users/...`：固件 configure 报 `Cannot create temporary file in C:/c/...` + `[x] BUILD FAILED`（rc=1）；`app/verify.sh` 报 `java.io.tmpdir is set to a directory that doesn't exist` 且靠 `STALE_XML` 抓到旧 XML。改成 `C:/Users/13766/Documents/deepseek-harness/doppler/.tmp/logs` 后两条都 rc=0。
2. **交付目录叫 `artifacts/`**，不叫 `交付/`。旧文档里的 `md5sum 交付/f4hwn.sstv.doppler.bin` 现在跑就是 No such file。
3. **包名是 `com.f4hwn.doppler2`**：三个现存 APK（`F4HWN-Doppler.apk` / `SimpleDoppler.apk` / `SimpleDoppler-2.1.2.apk`）的 `AndroidManifest.xml` 实测都是这个包名。本文件附录里的老段落写 `com.f4hwn.doppler`，是 2026-10-25 的旧包名。
4. **`dump_region.py` 要 `PYTHONPATH=pctool/verify`**（§C2），否则 `ModuleNotFoundError`。
5. **`run_sim.bat` 的红灯提示与 build.sh 真实 rc 不一致**（§2），看到红灯先手工跑一次 `build.sh all` 对账。
6. **四个容易混的星表数字**：`data/sat_freq.json` 210 颗（现行，`python -c` 读 `len(sats)` 即得）；`data/amateur_allow.json` keep 227；`app/app/src/main/assets/freqs.json` 225 颗；旧文里的 110 / 95 / 222 / 1071 都是不同日期的口径。口径核算见 `shared/tools/_amsat_audit.md` 顶部导读。
7. **`gate.sh:26` 的 `KNOWN_SKIPS` 是唯一合法的跳过清单**：跳过数变了就去看白名单期望条数，别手动删断言让它变绿。

---

# 附录：过程记录（2026-10-25 时点的原始联调记录）

> 下面是按天追加的原始记录，按主题归并、编号重排，**内容照旧**。数字和路径都是当时的样子：apk 15,688,645 / 15,710,971 B、bin 96,304 / 96,420 B、旧目录 `安卓App/`、`固件改造/`、`多普勒工具/` 现在都已迁到 `app/`、`firmware/`、`pctool/`、`artifacts/`。当现状用会得出错结论。

## A. 安卓端四页渲染（首轮，MuMu Android 15）

设备：MuMu 模拟器 Android 15.0（`127.0.0.1:16384`，1920×1080 横屏，density 280）；包 `com.f4hwn.doppler`（旧包名）；apk 15,688,645 B。

| 文件 | 页 | 结果 |
|---|---|---|
| `f_data.png` | 数据 | ISS / NORAD 25544 / 仰角 -41.2° / 方位 213.8° / 距离 9002.7 km / 速度 +1.34 km/s / 多普勒 -1961 Hz / 下行 437.5500 / 上行 145.9900 哑音 67.0 —— 全部有值，随秒变化 |
| `f_sky.png` | 指向 | 罗盘刻度、手机朝向三角、卫星方位短线、圆心白圈+红点、底部提示条、方位/俯仰角全部绘制正常 |
| `f_list.png` | 列表 | ISS 置顶高亮，其后 AO-07 / AO-73 / AO-91 / AO-95 / FO-29 / HO-113 / JO-97，NORAD 与频率两行对齐 |
| `n3_radio_page.png` | 电台 | 7 个按钮 + 状态行 + note 行，「测通知」在第二行第三列 |

## B. 通知链路（首轮）

1. 首次启动弹权限框（`n1_perm_dialog.png`）：点允许后 `dumpsys package` 里 `POST_NOTIFICATIONS: granted=true`。
2. 已授权发通知（`n4_notif_sent.png`）：`dumpsys notification` 记录 `pkg=com.f4hwn.doppler id=1001 importance=4 category=alarm channel=pass`。
3. 假过境时刻（`n5_fake_aos.png`）：`adb shell settings put global doppler_fake_aos 30` 后冷启动 6 s 内自动发「还有 30 秒」，说明 AOS 前 60 s 那条真实触发路径可跑。关掉：`settings delete global doppler_fake_aos`。
4. 无权限降级（`n6_noperm_button.png` / `n7_open_settings.png`）：按钮变「开通知权限」，点击直达 `com.android.settings/.Settings$AppNotificationSettingsActivity`；重装不会重复弹框（`perm/asked_notif` 只问一次）。

当时的复现命令（注意第一行 `export TMP` 正是 §7 第 1 条的坑）：

```bash
export TMP="$PWD/.gtmp" TEMP="$TMP"
ADB="C:/Program Files/Netease/MuMu/nx_main/adb.exe"
"$ADB" connect 127.0.0.1:16384
"$ADB" -s 127.0.0.1:16384 shell settings put global doppler_fake_aos 30
"$ADB" -s 127.0.0.1:16384 shell dumpsys notification --noredact | grep com.f4hwn.doppler
```

## C. 解算层：SGP4/SDP4 对真值

用 python-sgp4 2.27 生成真值逐点核对 Kotlin 实现（t = 0 → 10080 min，7 天）：

```
43700  QO-100   deep=true   53 点  最大偏差 0.0000125 km
25544  ISS      deep=false  53 点  最大偏差 0.0000034 km
7530   AO-07    deep=false  53 点  最大偏差 0.0000026 km
43017  AO-91    deep=false  53 点  最大偏差 0.0000021 km
```

当时修掉的真 bug：`Sgp4.kt` 的 J2 项写成 `(1/a)²`，参考实现是 `pinvsq = 1/(a(1-e²))²`。偏心率为 e 的星会带 `(1-e²)²` 的系统性速率误差（AO-91 e=0.0144 累积 2.5 km，ISS e=0.0007 只有 3 m，所以一直没被发现）；修完四颗星进 2 cm。同时补了 SDP4 深空分支（`dscom`/`dsinit`/`dspace`/`dpper`，周期 ≥225 min 走这条）。

端到端抽查（18:02:49，台站 43.83N/87.62E/800m）：仰角 -46.4°/-46.4°、方位 172.5°/172.5°、距离 9775.4/9774.8 km（差 0.6 km ≈0.7 s 时间对齐）、速度 +0.82/+0.82 km/s、多普勒 -1193/-1194 Hz。

## D. 第二轮复验（审查修复后）

**深空页** `j8_qo100_data.png`：QO-100 NORAD 43700，仰角 +11.4°、方位 249.7°、距离 40430.0 km、速度 -0.00 km/s、多普勒 +0 Hz。手算（Δlon 61.6°）得 +11.5° / 40421 km，差 0.1° / 9 km，在 TLE 精度内。注意 QO-100 在新疆是低仰角常年可见，不是过境。

**录音链路**：`rec_live.wav` 是录音进行中用 `exec-out cat` 拉下来的流式头（`RIFF ffff ffff`，48 kHz / 16 bit / mono / 96000 B/s），进程被杀也能播；`rec_stopped.wav` 停止后头改成真实长度 38.0 s；修复前的 `rec_qo100.wav` 头是 44 个 0，`wave.open` 直接报 `file does not start with RIFF id`。

**三层自检**：数据层 WARN(rc=2)（只有上游停更 TLE 告警与死数据 P2）；解算层 OK（QO-100 1.25e-5 km / ISS 3.4e-6 / AO-07 2.6e-6 / AO-91 2.1e-6）；显示层 OK（8 个 tick 全 Δ=0.00000）。

**仍未验（要真机）**：录音音质（模拟器无麦克风）、真机 USB 写表全流程、通知在锁屏/免打扰下的表现、传感器（模拟器无磁力计）。

## E. 控频仲裁（A 方案：接管期间固件退让）

| 场景 | 固件 | 谁写 PLL |
|---|---|---|
| 没插线 / App 没连 | 正常：短按 M 立刻跟、长按 M 武装倒计时 | 固件 |
| App 已接管（`0x0768`=1） | 取消武装、`phase` 停 READY、不调频、不响 beep | App，每 200 ms 一次 |
| App 崩了 / 拔线 / 被冻结 | 15 s 收不到 `0x0602` → 自动交还，按当前偏移接着跟 | 固件（双 beep） |
| 接管中按 M | 无效（A 方案） | — |

联调链路：App（MuMu）→ `adb reverse tcp:7878` → `serial_bridge.py --port COM7 --listen 7878 --log` → 电台 USB CDC。桥日志（掩码 XOR 已还原）：

| 方向 | 报文 | 含义 |
|---|---|---|
| App→电台 | `cmd=0x0766 plen=8 payload=42 26 00 00 90 07 01 00` | 对时 9794 天 / 67472 s |
| 电台→App | `cmd=0x0767` 13 字节 | 对时回包，电台确实在回话 |
| App→电台 | `cmd=0x0768 plen=1 payload=01` | 接管控频 |
| App→电台 | `cmd=0x0602 reg=0x38 val=0x07DE` / `reg=0x39 val=0x029C` 交替 | 频率字 43 780 000 = 437.8 MHz（10 Hz 单位） |
| App→电台 | `cmd=0x0768 plen=1 payload=00` | 交还固件（按钮 + 离开页面各发一次，重复无害） |

当时的坑：`setExtControl` 在 Compose 的主线程回调里调用，网络模式下写 `java.net.Socket` 抛 `NetworkOnMainThreadException` 又被 `catch (_: Exception) {}` 吞掉，表面"接管了"、日志一个字节都没有；改成自己起线程并 join，保证 `disconnect()` 前 14 字节写完。

## F. 操控台（指向页接管态）与测试跳动

接管后指向页变成操控台：罗盘缩小上移、右上角插头图标（绿=手机控频，灰=固件自主）、三列实时数据（下行/上行/亚音、仰角/方位/距离、多普勒/变化率/剩余）、行首小字「手机在算多普勒，电台只负责发」。手机不提供发射与功率。

关键实现：`CtrlState.kt` 存 `takeover`/`note`；`liveTune` 从 `RadioPage` 提到 `MainScreen` 再镜像给各页；`PlugBadge()`/`CtrlRows()` 在 `MainScreen.kt`；确认弹窗必须显式 `containerColor = Color(0xFF161B22)`（Material3 浅色表面下白字看不见）；调试开关 `doppler_fake_ctrl`。

「测试跳动」不依赖新固件也能证明手机能改电台频率：在 437.80000 / 437.81000 MHz 之间每 1.2 s 跳一次、共 3 轮。桥日志 `0x0602 reg=0x38` 在 `1952` ↔ `2952` 交替（差 1000 个 10 Hz 单位 = 10 kHz），`reg=0x39` 恒 `668`。当时 apk 15,710,971 B / md5 `e378d4f4…`。

## G. 固件「谁在控」三处提示（需刷机）

当时刷的 bin 96,420 B / md5 `a59f746c…`，RAM 12,704 B / 16 KB = 77.54%，FLASH 95,532 B / 118 KB = 79.06%。

| 改动 | 位置 | 表现 |
|---|---|---|
| 接管响一声 | `DOPPLER_SetExtControl(true)` → `gBeepToPlay = BEEP_1KHZ_60MS_OPTIONAL` | 接管瞬间单声 beep |
| 交还响双声 | 看门狗 / 主动交还路径 | 双 beep |
| `APP` 角标多留 3 秒 | `ext_shown_until = now + 3000` | 握手后链路立刻断，`APP` 也不瞬间消失 |
| `LOCK` 闪 2 秒 | `KEY_MENU` 分支：`sub == 0 && ext_ctrl` → `ext_lock_until = now + 200`（10 ms tick） | 接管中按 M 显示 `LOCK`，不启动过境 |
| `$J` 分支 | LOCK（2 s）> APP > 空，READY (126,21) / RUN (122,22) 右对齐 | — |

`$J` 用有符号差值比较（`(int32_t)(ext_lock_until - now) > 0`），10 ms 计数器回绕不会误判成永久 LOCK。前提：必须刷这版，旧固件不认 `0x0768`。

## H. 固件自检：`0x0768`–`0x076B`

| 命令 | 方向 | 载荷 | 说明 |
|---|---|---|---|
| `0x0768` | App→固件 | 1 字节（1 接管 / 0 交还） | 现在回一帧 `0x0769` |
| `0x0769` | 固件→App | 1 字节状态位 | `0x0768` 的回显 |
| `0x076A` | App→固件 | 空 | 固件自检查询 |
| `0x076B` | 固件→App | proto(1) + state(1) + phase(1) | 载荷恒 3 字节，别加字段 |

`proto` 现在是 7（`DOPPLER_Proto()`）：2 = 只有接管；6 = 编进了第二套逻辑页；7 = `0x0775` 改回「真实生效值 + 亚音自己的四位状态」。**7 与"有没有第二套页"无关**，`DPH_EXT_PAGE=0` 编出来直接是 2。旧固件对 `0x076A` 不回包，这本身就是分辨新旧的判据。

状态位（`DOPPLER_ExtState()`）：bit0 App 正接管（`ext_ctrl`，App 对账只看这一位）；bit1 正在过境（`phase==RUN`，或接管中且手机自报 in-pass，后者是手机自己的回声，不能当电台的测量）；bit2 过境表已加载；bit3 武装倒计时中；bit4 第二套逻辑页开；bit5 本机 PTT 被按下；bit6 芯片正在发射；bit7 手机正在刷 flash/eeprom，这 6 秒 PTT 是故意吞掉的。

App 侧电台页有「固件自检」按钮（`UiLayout.kt` 80%,24%），1.5 s 超时；有回包显示 proto/接管/phase，无回包提示「固件没应答：还是旧固件，或电台没开机 / 线不对」。2026-10-25 19:52 实测返回的就是后者——当时电台里跑的还不是支持接管的那版固件。

## I. 第二套逻辑：`0x076C` / `0x076D`

第一套＝电台自己读表算多普勒；第二套＝手机实时算，电台只显示和执行。

进入：`0x0768=1`，或收到第一帧 `0x076C` 且 `phase ∈ {READY,RUN,DONE}` → `phase = DPH_EXT`。界面直接 `DPH_DrawPage(1)`，与 RUN 页同一份 layout。数据 `$F $Y $E $G $H $D $P $L $C $J` 全取手机帧，没收到显示 `--`，绝不回退固件值。频率由固件从 `0x076C` 帧写（`DPH_RxShow()`/`DPH_TxStore()` 改 VFO 副本 + `BK4819_SetFrequency()`），App 不再用 `0x0602` 直写 REG_38/39。退出：`0x0768=0` → `DPH_AudioRestore()` 还频还亚音 → `phase = DPH_READY`（有表）或 `DPH_EMPTY`（无表）。

载荷（小端）：`u32 rx10, u32 tx10, i16 dopp, u16 dist, i16 remain, i16 el01, i16 rate01, u8 progress, u8 flags, u8 nameLen, name[nameLen]` —— **定长部分 21 字节**，星名最多 8 字符（固件 `ext_name[9]`，`nameLen>8` 截断；App 同样 `copyOf(8)`），整帧 21…29 字节。固件门槛 `len < 21` 丢弃；App 补零到 28 兼容只认 28 的旧固件。回包 `0x076D` 1 字节状态位。（以前写"载荷 31 B"是按名字段没截断的假想长度，三端谁照它实现都对不上。）

防呆三条：① 串口掉线 `SerialConfigInProgress()==0`，≤6 s；② 5 s 帧静默；③ 心跳 `0x0602` 只在最近 5 s 真收到数据帧时才续命。以前的"15 s 总超时"是死代码（同一拍里 5 s 那条先把它干掉），已连常量一起删除——别再新增第二个时长常量。交还全程不写 flash；正在发射时先 `APP_EndTransmission()` 再 `APP_HandleEndTransmission()` 放掉载波，页面不动。
## J. 接管期间的上行亚音：`0x0774` → `0x0775`

`0x076C` 那一帧里没有亚音字段，所以接管期间按 PTT 出去的亚音一直是固件里残留的那一个（上一颗星的 67.0 Hz，或干脆 OFF），有亚音的星（SO-50 / AO-27）根本不开门。`0x0774` 让 App 把选中那颗星的亚音显式写进来。

| 命令 | 方向 | 载荷 | 说明 |
|---|---|---|---|
| `0x0774` | App→固件 | `u16 tone10` | 上行亚音，10 Hz 单位，0 = 明确关掉 |
| `0x0775` | 固件→App | `u16 Tone10 + u8 State` | 回执；固件先回 `0x076D` 那一套，再发这一帧 |

**`Tone10` 是真正装进发射配置的那颗亚音，不是 App 发来的请求值。** 固件从 `FREQ_Config_t`（发射时用的那份）反查，所以它与射频状态不会走散。

`State` 四位（只在 `firmware/App/app/doppler.h` 的 `DOPPLER_TONE_ST_*` 定义一次）：bit0 `0x01` 值被接受（在 `CTCSS_Options[]` 表内，或 `tone10==0`）；bit1 `0x02` 已立即生效（接管中且 `radio_saved==true`）；bit2 `0x04` 值被拒（不在表内，固件按 OFF 出去）；bit3 `0x08` 暂存待接管。bit1 与 bit3 互斥，bit0 与 bit2 互斥。

对账表：

| 场景 | 期望回包 |
|---|---|
| 发 `670`，已接管 | `Tone10 = 670`，`State = 0x03` |
| 发 `670`，还没接管 | `State = 0x09`；`Tone10` 是此刻发射配置里本来就有的那颗 |
| 发 `0`，已接管 | `Tone10 = 0`，`State = 0x03` |
| 发 `0`，还没接管 | `State = 0x09`；`Tone10` 是信道自己原来带的音，不是 0 |
| 发 `1230`（表里没有） | `Tone10 = 0`，`State` 带 `0x04` |

proto 7 起 App 必须**先看 `State` 四位**，不能拿「回显不等于请求」当被拒（第 2、4 行就是合法请求但回显不等）。App 0.8 及以前把回显放在第一位，于是把「已记住、接管后生效」报成「这颗星的亚音电台不支持」。

## K. 帧校验（CRC）与 `0x0528` 的单位

帧格式 `AB CD Size(2) | 掩码(内层头+载荷) | 掩码(CRC-16 两字节) | DC BA`；CRC 是 CCITT-FALSE 去掉反射、初值 0、多项式 `0x1021`、MSB-first、无最终异或，算在**去掩码前的内层头+载荷**上。三端同一把尺：固件 `firmware/App/driver/crc.c`、App `RadioLink.crc16`、PC `radio_proto.crc16`。

历史上固件只校验请求，回包两字节恒填 `0xFFFF`；App 为兼容写成「`0xFFFF` 才跳过校验」。两边各自都合理，合起来的效果是**电台说的话被听错了没有任何一层能发现**。现在 `SendReply`/`SendReply_VCP` 真算，App 那个 `0xFFFF` 跳过分支保留（接老固件仍需），但不再是唯一路径。守住这件事的是 `verify_crc.py`（`verify_all.sh` 第 2 层，改坏 1 bit 必须被丢）。

`0x0527 → 0x0528` 的 RSSI 是**裸寄存器值**不是 dBm：回 `REG_67 & 0x1FF`（0…511），没有 `/2-160` 换算、没有频段修正、没有钳位。屏幕（主界面与过境页 `$D`）用的是换算+修正+钳位+8 次平均后的值。两者不同尺是故意的：`0x0528` 是上游原厂命令，原厂 PC 工具按裸寄存器解释。自己换算：`dBm = REG_67/2 - 160 + dBmCorrTable[band]`（表在 `firmware/App/misc.c`，`{-15,-16,-10,-4,-7,-6,-1}`），再钳 `[RADIO_DBM_FLOOR, RADIO_DBM_CEIL] = [-139, -53]`。下限以前是 -125，实测静默本底加完频段修正是 -129/-132，地板压在本底之上，于是没信号时整个弱信号区被夹成一个字符串。

## L. 受控清地：`0x0776` → `0x0777`

表区 `0x162000..0x172000` 在原厂机器上是 A-law 语音包中段，固件 `DPH_TableErase` 判 `DPH_SECTOR_FOREIGN` 就返回 `DPH_TBL_OCCUPIED`(4)——这是设计。要让「主人决定在这里装表」能被表达，加一条一次性解锁：

| 命令 | 方向 | 载荷 | 说明 |
|---|---|---|---|
| `0x0776` | PC/App→固件 | `u32 Token` | 令牌 `0x31555044`（`DPU1` 小端） |
| `0x0777` | 固件→PC/App | `u32 Token + u8 Credits` | 原样回显令牌 + 剩余擦除额度 |

- 令牌对 → 借出 **64** 次擦除额度（表区 16 扇区，4 倍余量）；令牌错或帧长 < 4 → `Credits = 0`。
- **额度在 RAM 里，掉电清零**：每次上电都要重新解锁，不存在「开一次永久畅通」。
- 额度只在闸门判 foreign 时扣一次；扣到 0 立刻回到「一律拒绝」。
- 它不是安全边界（能发 VCP 帧的人本来就能擦 flash），挡的是误帧、串口噪声和忘了自己发过什么的旧工具。

对账：先发错令牌，`Credits` 必须是 0；再发 `0x31555044`，`Credits` 必须是 64。`verify_link_ask.py` 用假电台把两条都测了，且它快照的是构造时的 `UNLOCK_TOKEN`——否则改模块常量会把「固件认的值」一起改掉，永远测不出错令牌。
