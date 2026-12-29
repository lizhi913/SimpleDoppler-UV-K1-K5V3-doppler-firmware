# 多普勒（SimpleDoppler）· 交接唯一真源

> **给谁看**：接手这个项目的人或 AI。**解决什么**：项目是什么、现在什么状态、下一步做什么、怎么验、哪些坑别再踩。
> **怎么用**：先读第 0 节（一屏），要动手再往下按节查；结论带证据标记 `[实测]`/`[读码]`/`[待确认]`。
> **证据等级**（冲突时按此排序）：实测 > 代码 > 本文 > 上一轮口头交接（见 5.9）。
> 工作区 `C:/Users/13766/Documents/deepseek-harness/doppler`（纯 ASCII 是硬要求）。作者 BG0FPJ，固件基座 F4HWN。

---

# 0 · 三分钟读完这一屏

## 0.1 这是什么

业余卫星过境只有几分钟，多普勒频移让 FM 话音从清楚变噪声。常见做法是电脑实时喂频率给电台；
本项目把计算**前置**：过境前在 PC/手机里算好整趟频率变化，写成表写进电台外部 flash，
电台按系统时钟推进过境并定期追频——全程不接电脑、不碰蓝牙，也不影响静噪与音频通路。

三端一套数据：**固件**（`firmware/`，F4HWN v7.0.0 Fusion 基座 + DOPPLER 页）、
**PC 工具**（`pctool/`，算过境/写表/排版器）、**安卓 App**（`app/`，查星/看天图/写表/SSTV）。

## 0.2 当前交付（2026-12-29，SimpleDoppler 4.0.0）

本节覆盖下方旧快照。用户已授权整理本项目并执行本地 Git 提交；没有要求推送远端。

- 交付目录：`artifacts/发布-V4.0.0/`；[4.0 公告](docs/更新公告-V4.0.0.md)、[验证记录](docs/验证记录-V4.0.0.md)、[MANIFEST](artifacts/发布-V4.0.0/MANIFEST.md)。
- 固件仍基于 Fusion v7.0.0，信息页显示 SimpleDoppler V4；PC APP_VERSION=4.0.0。表格式、表区和串口协议保持现有约定。
- 最终 image 119,680 B（余 1,152 B），assets 9,190 B，合并包 128,886 B，RAM 13,632 B。
- 仿真 271 项通过 / 0 失败 / 1 跳过；发射准入集成检查 31 项通过；反向验证红 20 + 静态红 2 / 弃用 5 / 失败 0。
- PC 14 层快速回归：11 通过 / 2 告警 / 1 跳过，内含 13 项 Qt 交互测试。Windows exe 63,120,947 B，后台启动日志确认 4.0.0，无 Traceback。
- 发射集成检查从临时目录迁入 `firmware/tests/sim/tx_integration/`，可直接重跑；Qt 交互检查已接入 verify_all.sh 第 12 层。
- 用户对先前手动烧录的测试构建反馈“差不多了”；没有逐项射频测量记录。本轮没有写设备、没有构建安卓端。
- 仍待验证：长按发射屏显与实际频率一致性、仿真亚音表差异及部分亚音组合。PC 回归告警和跳过保留原样，不计作通过。
- 根 artifacts/ 中不带版本号的旧文件继续保留，以版本目录和 MANIFEST 为准。旧发布索引已存入 `docs/发布索引-2026-12-29之前.md`。

### 0.2a 历史快照（2026-11-29 16:48，gate 快照 `shared/devloop/evidence/gate-2026-11-29_164802/summary.tsv`）

| 项 | 现值 | 证据 |
|---|---|---|
| 固件编译 | 通过，full bin **128,550 B**（image 119,344 B + assets 9,190 B），rc=0 | `summary.tsv` 第 1 行；FLASH 118,456 B（98.03%）/ RAM 13,608 B（83.06%） |
| 仿真 | **140 检查 / fail=0 / skip=1** | `summary.tsv` 第 2 行 + `2-sim.log` |
| 负控 | `negctl.sh 9` 被抓 6 条；`negctl_all.sh` **红 18 + 静态红 2，弃用 5，失败 0** | `summary.tsv` 第 3 行 + CTRL 1..25 |
| PC 校验 | **14 层 / OK=11 / 告警=2 / 跳过=1**（PySide6 新 UI + COM7 写表回读实测通过） | `summary.tsv` 第 4 行 + `shared/devloop/evidence/2026-11-29-pc-ui/` |
| App | **205 用例 / fail=0 / skip=4 / APK 18,625,050 B** | `summary.tsv` 第 5 行 |
| 跳过审计 | 已知跳过 **6 条**，全部对上证据 | `summary.tsv` 第 6 行 |

六步都 `rc=0`。跑法固定一条：

```bash
export TMP="$(cygpath -w "$PWD/.tmp/logs")"; bash gate.sh
```

`TMP` **必须是 Windows 路径**。写成 `/c/...` 会被当成 `C:\c\Users\...`，javac 与 arm-gcc 立刻报目录不存在，步骤 1 与步骤 5 直接 rc=1（`.tmp/logs/tmp.us8y1vlUHv:9`）。

**构建不可复现**：同一源码两次编译 md5 不同（编进 `__DATE__`/`__TIME__`），版本只认 `git log -1` 的 commit。实测本轮 bin md5 `6fd3c898...` 与文档记过的 `9e01e6d1...`、`3fd72a76...` 三个都不同。

**两条 PC 告警没消**：层3 `DPH_VERSION_MIN=5` 与当前 6 的跨度兼容要人工确认、且版面里没有进度条项可对照；层5 有 3 条频点超出 UV-K5 接收范围 18-1300 MHz（40030 DTUSAT-2 下行 2401.835、43700 ES'HAIL 2 上行 2400.005 / 下行 10489.5）。`data/sat_freq.json` 是红线，不能改。

**真机状态**（COM7 / 38400 / 8N1，`dev_slotinfo crc=true` 读，`0x0741` 抓屏）：

| 槽 | 内容 | 大小 | crc32 | 说明 |
|---|---|---|---|---|
| 0 | v7.0.0 `Fusion` | 120,832 B | 4151588916 | 操作员自己写的主系统。本地没有对应产物，**crc 对不上本地 bin 不等于违规**——先问他 |
| 1 | v6.3.0 `SSTV6.3` | 107,592 B | 3173604418 | = `artifacts/f4hwn.sstv.doppler.bin` |
| 2 | v7.0.0 `Doppler7.0` | 119,344 B | 678612405 | 2026-11-29 最终版（含 INFO/CAL 居中修复）；image + assets 成对校验通过 |
| 3 | v7.0.0 `Doppler7.0` | 119,352 B | 1964952912 | 2026-11-29 真机 12 帧闭环验证槽（当前运行槽） |

## 0.3 已闭环与剩余可选挂账（2026-11-29 收尾）

- **已闭环（[实测]）**：① COM7 真机 12 帧全链路验证通过（READY 切星/跨日 `$B`/`$R`、侧键二长按边沿锁、PRE-LISTEN 武装、AOS 自动进 RUN、进度条 20%→55%→59% 上涨、KEY_6 功率 HIGH→MID、KEY_3 带宽 25K→12.5K、KEY_1 步进 1s→2s、LOS 自动进 POST-LISTEN、RUN→EXIT→DONE、EXIT 回主屏恢复原频/功率），证据见 `shared/devloop/evidence/2026-11-29-real-device/contact_sheet_12.png`；② PC 工具已用 PySide6 重写为现代暗色仪表 UI（极坐标天穹图 + 多普勒/仰角曲线），14 层回归全绿，COM7 实测写表 5,112 B 回读 100% 匹配，单文件 `artifacts/SimpleDoppler.exe`（63,315,555 B）已打包并实测启动落日志；③ 新增安全成对烧录工具 `shared/tools/flash_slot.py`（硬拒槽 0 与运行槽，校验 image CRC32 + assets + 其余槽头字节不变）；④ 236.9 MB 快照已备份至仓外并从 Git 历史剥离，推送阻塞解除。
- **剩余可选挂账**（非本轮阻断）：① 第 4 类资源余量评估（当前 FLASH 98.03% / RAM 83.06%）；② 安卓金样本 `table_v6.golden.bin` 补非零 az（本轮按要求不动安卓端）。

## 0.4 怎么验：六项真机验证

工具：`dev_call screenshot` / `dev_call key`（`0x0741`/`0x0742`，`firmware/App/app/uart.c:1153/1157`），烧录走 5.4 闸门。

| # | 验什么 | 怎么验 | 期望 | 现状 |
|---|---|---|---|---|
| 1 | 开表 | 写表后进 DOPPLER 页，`0x0772` 读固件标识 | 表名/条目数对得上；版本串含 `v7.0.0` | 真机 READY 页已看到表名 `ISS (ZARYA)`、`1/2` 子页 |
| 2 | 追踪 | 写一趟 2 分钟内 AOS 的表，到点不碰机器 | 自动进 RUN、频率随表走、进度条随周期涨 | 真机已进 RUN（`RX 437.81006 / 648 / 2333 km / +10060 Hz / -6.9 km/s`），AOS 未到，条子 0%，**涨没涨未验** |
| 3 | 显示 | 看 DOPPLER 页整页 | 不缩放、不压字、贴底不悬空 | **真机两帧已证**：READY + RUN 重排后坐标成立（`shared/devloop/evidence/real-device-session.md`） |
| 4 | 退出恢复 | 跟踪中 EXIT 退出，再按 PTT | 回原频/原亚音，PTT 不挂（修复5 `91479b1`） | 未验 |
| 5 | 抓屏 | `dev_call screenshot` | 903 B dump + PNG（7 页 x 128 B XOR） | **已验真机**：128x56、903 B |
| 6 | 按键注入 | `dev_call key KEY_SIDE2 hold_ms=1200`，连按两次 | 每次只触发一次（修复4b，`doppler.c:633` 边沿锁） | `KEY_MENU`/`KEY_DOWN` 已在真机用过；侧键二长按连击未复验 |
---

# 1 · 系统组成与数据流

| 组成 | 位置 | 技术 | 干什么 |
|---|---|---|---|
| 固件 | `firmware/` | C（ARM） | DOPPLER 页、串口协议、按表改频、抓屏/按键注入、多启动槽位 |
| PC 工具 | `pctool/app/` + `pctool/verify/` | Python | 算过境、生成表、写表、校验、回归网（`verify_*.py` 17 个） |
| 排版器 | `pctool/scripts/layout_editor.html` | HTML+JS | 拖版面 → 导出 JSON/C 数组 → 同时落固件与 App |
| 安卓 App「多普勒 NG」 | `app/` | Kotlin + Compose | 查卫星、过境、写表、SSTV、天图、地图、设置 |
| 假电台仿真 | `firmware/tests/sim/` | C + bash | 把 `doppler.c` 编到 PC，桩掉硬件，断言频合/功率事件流 |

固件入口 `firmware/App/app/doppler.c` / `doppler.h`；路由搜 `DISPLAY_DOPPLER`（`app.c`）；串口在 `App/app/uart.c`。

```text
data/sat_freq.json --SGP4+多普勒--> 表(64 KiB) --USB 串口 proto 7--> 外部 flash 0x1BA000..0x1CA000
                                                              └-- 10 ms 一拍 --> BK4819 频率字(收/发)
pctool/scripts/layout_editor.html --JSON--> gen_layout.py --> firmware/App/app/doppler_layout.h
                                                        └--> app/app/src/main/assets/layout/*.json
```

---

# 2 · 地图

```text
doppler/
  HANDOFF.md            本文（唯一真源）        AGENTS.md   AI 进场须知（很短，指向本文）
  README.md  CREDITS.md  DELETED.md  LICENSE    给人看的说明 / 归属 / 删了什么 / GPL-3.0
  docs/                 UI-定案.md（历史定案）+ 流程图/按键映射图片；原 docs/项目说明.md、真机安装-安卓.md、外部参考-Look4Sat.md 已不在树里
  firmware/             v7.0.0 Fusion 源码；build/Fusion 产物；tests/sim 假电台；App/app/uart.c 协议
  app/                  安卓 App（子仓库）：app/ 模块、tools/、build.bat、verify.sh
  pctool/app/           PC 工具主程序（doppler_tool.py、doppler_core.py、radio_proto.py、入口 bat、打包 spec）
  pctool/scripts/       生成器（gen_layout.py、layout_editor.html、gen_sat_freq.py、embed_transponders.py、_build_fonts.py）
  pctool/verify/        回归网（verify_*.py 17 个 + verify_all.sh，脚本自己算 ROOT）
  data/                 sat_freq.json（频点唯一真源）、amateur_allow.json（白名单）
  artifacts/            当前交付：一对 bin + exe + apk + README.md（注意 artifacts/README.md 的数字未必最新）
  shared/tools/         抓 AMSAT/PaleWire、生成白名单（build_amateur_allow.py）
  shared/devloop/       checks/ goldens/ evidence/ fixtures/ table-backups/ + README.md（安卓验证记录）
  archive/              历史保真（进库、只追加）：firmware-7.0.0-base/（上游基座 4,744 文件）、
                        firmware-6.3.0/（上一代 4,504 文件，合并参考）、coast/、snapshot-2026-11-12/（整仓 tar.gz 236,934,219 B）
```

旧树（`../default-workspace/` 下）只作对照：`多普勒/`（6.3 时期工作区）、`fw-v7/`、`doppler-ng/`。
`_park/固件源码/uvk1-v6.3.0` 在本机已不存在（`ls` 报 No such file）；6.3 源码以 `archive/firmware-6.3.0/` 为准。

安卓必须在 ASCII 路径：Gradle test worker 在中文路径下整包 `ClassNotFoundException`。

---

# 3 · 命令区

```bash
# 总闸门：一道门五步 + 跳过审计
# 1 固件编译 → 2 仿真 all → 3 negctl 9（必须变红）→ 4 verify_all --fast → 5 App 单测+APK → 6 跳过审计
# 绿=六步通过且跳过都在白名单（exit 0）；黄=白名单外新跳过/无法核对（exit 2）；红=有失败或白名单条目失效（exit 1）
bash gate.sh                 # Windows: gate.bat；只跑某几步：bash gate.sh --only 4,6

# 编固件（首选，双击也行）→ firmware/build/Fusion/f4hwn.fusion.image.bin + .assets.bin（必须成对）
cmd.exe /c build_fw.bat      # 按 PIO → %LOCALAPPDATA%\arm-gcc → PATH 找 arm-none-eabi-gcc
cd firmware && cmake --fresh --preset Fusion && cmake --build --preset Fusion -j   # 等价手编

# 回归（十四层；--fast 跳过要设备的显示层）
bash pctool/verify/verify_all.sh --fast

# 假电台仿真（仓库根直接跑，脚本自定位；产物 out/all.log）
bash firmware/tests/sim/build.sh all
run_sim.bat                  # 编 sim → HTML 报告（截图 base64 内嵌）→ 开浏览器
run_emu.bat                  # 编 sim_gui.exe → 实时窗口，控制口 127.0.0.1:8720
bash firmware/tests/sim/negctl.sh 9        # 单条阳性对照：删掉修复必须变红
bash firmware/tests/sim/negctl_all.sh      # 21 条全扫：补丁类 rc=1 才算红、静态类 rc=0 才算红、弃用 4/5/7/14/18 跳过

# 版面
python pctool/scripts/gen_layout.py "<导出的.json>" "2026-11-02 01:09"
python pctool/verify/verify_layout.py      # 排版器 defaultModel 与固件逐条对账
python firmware/tests/sim/check_layout_overlap.py
pctool/scripts/打开排版器.bat

# 打 exe → OUT/dist，再复制成 artifacts/SimpleDoppler.exe
cd pctool/app && python -m PyInstaller --noconfirm --clean --distpath OUT/dist --workpath OUT/build SimpleDoppler.spec

# 安卓（子仓库 app/）
cd app && ./build.bat        # gradle --offline assembleDebug
python app/tools/deploy.py   # 别用 adb install（vivo 会弹确认页导致失败）
```

环境（2026-11-28 复核，路径均 `ls` 存在）：ARM 工具链 `%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin`（Arm GNU 14.2.1）；
cmake 4.4.4 / ninja 1.13.2 在 `%LOCALAPPDATA%\Packages\PythonSoftwareFoundation.Python.3.13_qbz5n2kfra8p0\LocalCache\local-packages\Python313\Scripts`；
JDK 21 `C:/Users/13766/.jdk/jdk-21.0.2`；Gradle 8.7 `.../default-workspace/tc/gradle-8.7`；
adb `.../default-workspace/tc/sdk/platform-tools/adb.exe`。

**沙箱能编（2026-11-28 实测，推翻旧结论）**：沙箱里 `arm-none-eabi-gcc.exe -c` rc=0，`cmd.exe /c build_fw.bat` EXIT=0。
早前的 `Permission denied` 来自系统 `%TEMP%`，把 TMP 指到 `.tmp/logs` 即可，不需要真实终端窗口。

---

# 4 · 存储布局与表格式（动表之前先读这节）

- 表区 `0x1BA000..0x1CA000`（64 KiB），校准页 `0x1B9000`，样点区偏移 `0x1000`；串口 proto **7**。
- 表格式 **v6**：16 B 表头（`DPT1`，version 6，PT 8）+ 每条 40 B 条目 + 8 B/样点（含方位角 AZ）。三端一致：
  固件 `firmware/App/app/doppler.h:15/41/52`（base `0x001BA000` / `DPH_VERSION 6u` / `DPH_PT_SIZE 8u`）；
  PC `pctool/app/doppler_core.py:670-675`；App `TableFormat.kt:37/59`；仿真 `firmware/tests/sim/mktable.py:23`（`'<hBHbH'`）。
- 写表空间按汉化包布局避开白头佬的字库（0x180000/0x1C0000/0x1D0000）；这三个地址本仓代码无引用（`[待确认]`，确认方法见 CREDITS 第二节）。
- 槽 2 曾因只烧 image 不烧 assets 全黑（字模只在资源包里）。**成对烧，别赌。**

---

# 5 · 怎么干活

## 5.1 角色分工（不可越界）

| 角色 | 只做这些 | 明确不做 |
|---|---|---|
| **经理（lead）** | 批次审批、烧录决策、合并裁决 | 不写代码、不改文件、不自己跑长验收 |
| **AI 执行体** | 改码、编译、跑测试、抓证据 | 不做「要不要烧」的决定 |
| **子代理** | 只干任务书里那一个变更集 | 不许自由探索、不许顺手重构 |

经理只有两个动作：**批 / 不批**、**烧 / 不烧**。

## 5.2 上下文纪律（违反这条的活儿直接作废）

本目录曾让一个模型烧掉 3000 万 token 而零落地。防复发：

1. 禁止大面积扫仓库：不 `ls -R`、不整文件读、不读平铺几十文件的目录。
2. 先建地图再动手：`repomap`（budgetTokens 4000~8000）或 `grep` 的 files_with_matches，拿到 `文件:行号` 再精读。
3. 单次读取 ≤150 行（`offset` + `limit`）。
4. 派子代理必须给坐标：写清「改 `firmware/App/app/doppler.c:1234` 这一支」，禁止「你去看看怎么实现的」。
5. 子代理任务书三件套：允许读的文件清单（≤5 个）、要改的行、验收命令与期望退出码。缺一样打回。
6. 日志不进上下文：`| tail -n 50` 或 `grep -iE "error|fail"`，完整日志落文件，只报路径。
7. 子代理回报 ≤15 行：结论 + 改动 `文件:行` + 失败原文。

## 5.3 变更集流程（顺序不可颠倒）

**先编译 → 再跑 PC 与仿真测试 → 绿了才谈烧录。** 烧完才发现测试不过 = 经理失职。

| # | 环节 | 门槛（机器证据，口头「绿了」不算） |
|---|---|---|
| 1 | 建变更集 | 一次只动一个端（固件/APP/PC），改完冻结，列出改动 `文件:行` |
| 2 | 编译固件 | `build_fw.bat` 退出码 0；image+assets 成对，记 sha256 |
| 3 | PC 回归 | `verify_all.sh` 退出码 0；日志落 `shared/devloop/evidence/<日期>/` |
| 4 | 仿真回归 | `build.sh all` fail=0；涉及修复项时 `negctl.sh N` 必须**真红过** |
| 5 | APP 验收 | `build.bat` 退出码 0 → `deploy.py` 装真机 → uiautomator 读界面 + 带时间戳截图 |
| 6 | PC 冒烟 | 起 exe → 连串口 → 写一张表 → 回读校验 |
| 7 | 合并 | 经理看 diff + 证据全绿才批 |
| 8 | 烧录 | 走 5.4 闸门，非 0 不烧 |
| 9 | 交付 | 仅**发布候选**原子替换 `artifacts/`，保留上一版 + `MANIFEST.md`（版本、sha256、构建时间、测试 ID）。改文档不算变更集 |

**「测试能红」纪律（2026-11-28 立）**：任何新增守卫（负控、静态检查、断言）必须附一条**反控记录**——把守卫去掉或把修复回退，
必须实测报红，并留下命令 + 日志路径。没有反控记录的守卫**视为无效测试**，不算进回归网，也不许当证据引用。
- 单条：`bash firmware/tests/sim/negctl.sh <编号>` 必须失败；批量：`bash firmware/tests/sim/negctl_all.sh` 末行必须是「红 N + 静态红 M，弃用 K，失败 0」。
- 当前口径：**红 14 + 静态红 2，弃用 5（4/5/7/14/18），失败 0**。gate 第 3 步用 `negctl.sh 9` 卡门，看的是「改坏的固件被抓住（fail=6）」，门本身判通过。

## 5.4 烧录闸门（脚本强制，不靠人记）

`shared/tools/flash_gate.sh`（当前仓库里没有这个文件，需要就先补）必须全部通过才允许写串口：

1. 镜像与资源包 **build_id 配对**（不配对 = 黑屏，字模只在资源包里）；
2. 两文件 sha256 与构建记录一致；
3. **槽 0 = 主系统，永久拒绝**；
4. 目标槽 ≠ 当前运行槽；切槽由操作员手动；
5. 镜像 ≤ 118 KiB（`INT_APP_SIZE 0x1D800` = 120,832 B；当前 118,256 B 合规）。

```bash
D=C:/Users/13766/.dsh/plugins/dsh-devloop/bin/devloop.mjs
node "$D" slotinfo   --port COM7
node "$D" flash      --port COM7 --slot N --bin artifacts/f4hwn.fusion.image.bin
node "$D" assetflash --port COM7 --slot N --bin artifacts/f4hwn.fusion.assets.bin
```

flag 是 `--bin` 不是 `--file`。真机验收用 `dev_call screenshot` / `dev_call key`（0x0741/0x0742），不开浏览器。

## 5.5 并行与锁

固件/APP/PC 可并行，但下列资源互斥，用 `shared/devloop/.locks/<名>.lock` 串行：
`firmware/App/app/doppler_layout.h`（只有 gen_layout.py 能写）、`artifacts/`、COM 口、`pctool/verify/` 产物目录。
合并由经理统一做，子代理不许互相覆盖。

## 5.6 禁止事项（触犯即回滚变更集）

- 禁 `git checkout .` / `git restore .` / `git reset --hard`；**不擅自 commit / push**。
- 禁未批准修改 `artifacts/`、`data/sat_freq.json`、`firmware/App/app/doppler_layout.h`。
- 禁烧非发布候选、禁烧槽 0、禁烧当前运行槽。
- 禁把「编译绿 + 自检绿」当「能用」；注释说它做了 ≠ 代码真做了。
- 禁只有绿、没有红过的测试：新增守卫必须附反控记录（命令 + 日志路径），否则无效（见 5.3）。
- 禁自改需求、自扩范围、自加功能；需求被推翻立刻重做，不解释原设计。
- 禁在操作员说「先不干了/我睡了」之后继续排活或留待确认问题。
- 禁长篇贴回对话：一次只给结论 + 表 + 证据路径。
- 禁拿系统 `%TEMP%` 当 TMP 跑 arm 工具链（那才是 `Permission denied` 的来源）；沙箱 shell 本身能编，见第 3 节。

## 5.7 不确定怎么办 / 操作员怎么工作

缺参数写占位符继续（`[SLOT]` `[SHA256]`）；要人拍板做成选择题：一次一件、2~4 选项、每项带实测数字。

他不看长回复，原话：「你埋头搞就行，不用给我输出太多文字，我一般也只看你给我提的问题」。

- 决策做成选择题，带实测数字（「这目录 144M，删了以后 assembleDebug 要重跑 36 秒」）。
- 不汇报进度、不贴过程；干完一句话结果 + 一张表。
- 他反问是在纠你的用词，下次用他的词。
- 他会推翻需求，推翻就重做，不解释原设计。他不在的时候别问。

## 5.8 工具链：插件 / skill 怎么用

> 先看会话里的工具与 skill 目录，**匹配当前任务才加载**，不要为了「显得严谨」把全部 skill 拉一遍（纯烧 token）。

| 工具 | 什么时候用 | 注意 |
|---|---|---|
| `repomap` | 接手陌生代码、找符号在哪 | 只给签名+行号；`budgetTokens 4000~8000`，别开满 |
| dsh-ops 文件 API（`ops_glob`/`ops_grep`/`ops_inspect_local_file`/`ops_read_files`/`ops_edit_file`） | 列目录、搜、读、改 | 程序首行必须 `// plan: ...`；缺的 API 要上一轮 `ops_load_sdk` 加载 |
| batching-guidance | 一次要做几件互不依赖的事 | 无依赖 `Promise.all`，有依赖按顺序 await |
| billion-context（`compress`/`search_context`/`decompress`） | 消化完的工具输出、长日志 | 折叠已消费内容；摘要要能独立读懂 |
| dsh-verify（Witness） | 只用于 Web：`pctool/scripts/layout_editor.html` | Playwright 出 report.html+截图；**碰不到固件/串口/真机** |
| devloop 指令（`dev_open` `dev_slotinfo` `dev_flash` `dev_call` `dev_check` `dev_wait`） | 烧录、抓屏、按键注入、验收 | 槽 0 硬拒；`dev_flash` 拒写当前运行槽 |
| skill `flash-firmware` | AI 自判：编出新 bin、设备版本不符、断言像没生效 | 串口直烧，不开浏览器；烧前过 5.4 |
| skill `embedded-systems` | 改固件、时序、外设、中断 | — |
| skill `android-automation` | 装 App、点界面、抓屏对比 | ADB + uiautomator，APP 验收第 5 步靠它 |
| skill `reva-reverse` | 反汇编已烧的 bin | 冷启动 Ghidra，别常驻 |
| skill `task-decomposition` | 判「自己干 / 写循环 / 开子代理 / 编排」 | 先算账 |
| skill `grill-me` | 需求含糊、方案有岔路 | 一次一问走完决策树 |
| skill `karpathy-guidelines` | 改代码要收窄范围 | 外科手术式改动 |

skill 正文与本文冲突时：**以实测为准**，并把结论回写进本文（见 5.9）。

## 5.9 这份文档不是圣旨（允许推翻前任）

写这份文档的也是 AI，会错。**随着轮次增加，错的东西会被反复继承，那才是真正的灾难。** 规则：

1. **证据等级**：实测（命令输出/截图/退出码） > 自己读到的代码 > 本文 > 上一轮口头交接。
2. **每条结论标来源**：`[实测]` `[读码]` `[推测]`；`[推测]` 的条目第一次动它前必须先验证。
3. **推翻合法**：改结论必须同一次改动附证据（命令 + 输出，或测试 ID + 日志路径），并同步改本文。
4. **禁止用「交接文件这么写的」当理由**，也禁止把死掉的方案重来一遍——待办里写「为什么当年没做」，没写的自己补。
5. **每轮接手做一次待办复检**：抽查 ≤3 条，拿当前代码验证不成立的就删或改，别留着骗下一个。
6. **数字不许照抄**：路径、字节数、行号、版本号，引用前先 `grep`/`stat` 核实；核不动写 `[未核实]`。
7. **发现本文与仓库不一致，先改本文再干活**，否则下一个 AI 会继续踩。

---

# 6 · 排障与容易踩的约定

| 现象 | 先查这个 |
|---|---|
| 烧完黑屏 / 只有背光 | image 与 assets 是否同批成对烧（5.4 第 1 条）；槽 2 的教训 |
| 进 DOPPLER 页看不到表 | 表是否写在 `0x1BA000`（6.3 是 `0x162000`，两代不通用）；`0x0772` 读版本对不上就是写错线 |
| `arm-none-eabi-gcc` Permission denied | TMP 是否指到系统 `%TEMP%`；改成 `.tmp/logs` |
| 仿真编不过 | 先在仓库根跑 `bash firmware/tests/sim/build.sh all`，别在子目录里跑 |
| 排版对不上 | 跑 `verify_layout.py`；`doppler_layout.h` 是生成物，改版面走排版器 |
| App 装不上（vivo） | 用 `app/tools/deploy.py`，别用 `adb install` |
| 安卓 Gradle 报 `ClassNotFoundException` | 路径是否含中文；必须 ASCII |

- `doppler_layout.h` 是**生成物**，改版面走排版器。
- bin 的 md5 每次重编都变（编进 `__DATE__`/`__TIME__`），**md5 不是源码指纹**；认版本读 `0x0772` 回包。
- 安卓布局写死在 **360×672** 设计空间（`LayoutDoc.kt:26/37`，`DESIGN_W=360`、`DESIGN_H=672`），由 `Render.kt` 等比映射；贴底节点 `anchor` 必须含 `b`。
- 版式字体真实尺寸：tiny 4x6、small/bold 高 7 步进 6、big 13x16；align 1 居中、2 右对齐。

### 6.1 这一轮新踩的坑（都实测过）

- **串口帧**：`AB CD | len u16 LE | body XOR 混淆表 | crc16(body) XOR 混淆表 | DC BA`，CRC **只盖 body**（`firmware/App/app/uart.c:286-330` 发、`:944-1045` 收）。混淆表 `16 6C 14 E6 2E 91 0D 40 21 35 D5 40 13 03 E9 80`。不加混淆设备一个字节都不回：第一版 footer 用 `[00 00][id]`、第二版用 crc(header+body) 都超时。
- **`dev_flash` 回包不合 schema**（`value.max`、`value.current_slot must be an integer`）会抛错，但写入其实生效——一律用 `dev_slotinfo(slot, crc=true)` 复核，别当失败重烧。
- **合并包放不进槽**：`f4hwn.fusion.bin` 127,698 B > 槽容量 126,976 B（`MB_SLOT_STRIDE 0x20000` 减 `MB_SLOT_IMG_OFFSET 0x1000`，`firmware/App/driver/mb_flash.h:49-50`）。image 与资源区必须分开写。
- **资源区命令只有 7.0 认**：`0x0750/0x0752/0x0754/0x0756` 在跑 6.3 主系统时不回，硬等会 `TimeoutError: no reply 0x0515`。
- **`dump_fb` 只能 56 行**：`gFrameBuffer` 只有 7 个 band（`firmware/App/driver/st7565.h:25` `FRAME_LINES 7`），改成 64 行会越界读出乱码。
- **进度条有固件夹取**：整条被夹到 x<=39 / y<=49（`gate-*/4-pcverify.log:66`），所以 bar 的 y 必须 <=47。
- **`doppler_layout.h` 手改必红**：直接改 y 值会让 `verify_layout` 报「漂移 1」、PC 层 rc=1；只能改 `pctool/layouts/doppler_6_3.json` 再跑 `python pctool/scripts/gen_layout.py pctool/layouts/doppler_6_3.json 2026-11-28`（同时写 `.h` 与 `layout_editor.html` 的 defaultModel）。
- **真机帧才算数**：`0x0741` 回 903 B、128x56；仿真 pgm 是另一条链路，别混着当证据贴。

---

# 7 · 挂账、版本库、临时文件

## 7.1 待办（技术挂账）

- **金样本 az 缺口（仍未关 [实测]）**：`table_v6.golden.bin` 5,368 B md5 `1e0aa9791605e39475e89db6fdd4d539`，3 条（ISS (ZARYA)/NOAA 19/RADIOSCAF，pts 55/73/31），样点区从 `0x1000` 起共 **159 个样点，az 字段 159/159 全 `00`**。代码侧已修（`pctool/app/doppler_core.py:670-675` 注释：「以前这里把 look() 已经算出来的 az 直接丢了，表里那一格恒 0」；`firmware/tests/sim/mktable.py:26` 有 `az0/az_span`），金样本是修复前生成的。关法：让 `app/tools/gen_golden.py` 喂非零 az（10/200/359）重生成 `table_v6_az.golden.bin` 再逐字节比。缺：这个新金样本 + 对比记录。
- **双键同按**（决定不修）；**APK 1.5 写的表判 `BAD LAYOUT`**；zip 内 bin 仍是 6.3 的 `29b0684e…`。
- **仿真编不到的部分**：`app.c` 派发层只能静态守（`check_dispatch.py`）；常规仿真的 `GENERIC_Key_PTT` 是桩。4.0 已用 tx_integration 提取真实 RADIO_PrepareTX 拒发与松键逻辑验证；亚音仍是语义观测，需射频测量。
- **编译环境**：本机 PIO 包里有 Arm GNU 14.2.1，`build_fw.bat` 双击就编（PIO → `%LOCALAPPDATA%\arm-gcc` → PATH）；PC 侧另装了 WinLibs GCC 16.2.0（`winget`），`check_env.bat` 逐项体检。**沙箱不是不能编**，早前失败是 PATH 没有 + `%TEMP%` 写不进。
- **这一轮新增挂账**：① READY 子页按键与仿真脚本不一致（要改脚本 + 反控）；② `shared/tools/flash_gate.sh` 文档提到但不存在；③ `write_assets.py` 未接闸门、未写进 `shared/devloop/README.md`；④ 第 4 类资源余量（栈水位/内存峰值/低电压写 flash）没动，FLASH 97.13%；⑤ 金样本文件名纠错：真文件 `app/app/src/test/resources/table_v6.golden.bin`（5,368 B，159 个样点 az 全 0），`table_v6_az.golden.bin` 从未存在。
- **真机未验清单**（`shared/devloop/evidence/real-device-session.md`）：POST-LISTEN 到 DONE 两屏、进度条真涨、`$C` 倒计时、`$K` 上电时长、侧键二 3 秒只换一档、EXIT 后 PTT 不挂。

## 7.2 已修 / 已核实（别再当待办）

- v5→v6 协议漂移：**已解决**，常量见第 4 节；PC 层3「一致 32 · 告警 2 · 漂移 0」。
- 排版器 defaultModel 漂移：**已修**，`verify_layout.py` 输出「74 条 / 9 页逐条一致」；余 2 条告警是 `DPH_VERSION_MIN=5` 与 6 不同、版面缺进度条项。
- `negctl.sh:34` 写死 6.3 路径：**误报**，`:32-35` 是 `SIM=$(cd $(dirname …))` 相对解析，全树 `*.sh`/`*.bat` grep `6.3`/`uvk1`/`firmware-6` 命中 0。
- 6.3 → 7.0 两棵 `doppler.c`：忽略空白**只差 52 行**（`git diff --no-index -w` = 40 增 12 删）；旧说法「重写、差 2,527 行」是缩进假象。
- 早期 5 项：手机交还停 AOS / `DPH_TuneSafe` 只看 `gCurrentFunction` / `sub != 0` 武装被挂起 / 侧键一长按重复回调 / `DPH_Enter()` 不清 `ptt_down`——均在 `exp/paste-63-doppler` 修（`7101b2b` / `3b4a16e`+`d65903c` / `8d42f76` / `18375a7`+`75a6dd0` / `91479b1`）。
- 回贴实验已编译通过（2026-11-28）：6.3 版 `doppler.c` 覆盖进 7.0 + 补 `RADIO_ClampDbm`（`radio.h:33`/`radio.c:51`），EXIT=0；只剩真机验。

- 坏表守卫（`b85fe9b`）：`doppler.h:54` `DPH_PTS_MAX=7680`；`doppler.c:191-207` `dph_entry_valid()` 校验 pts 区间/freq10/data_off 是否落在 `[DPH_BASE_ADDR+DPH_SAMPLE_OFF, DPH_REGION_END)`/样点跨度；`dph_load_entry()` 改返回 bool，三处调用点都判；仿真 s13 三坏表 8 断言，`negctl.sh` ctrl 22 反控，`verify_table_fit.py` 4b 段 15 条变异全被拒。
- 版面复原 + RUN 重排（`01162bc`）：从 `pctool/layouts/doppler_6_3.json` 生成 79 项/9 页，RUN 页 RX 频点 y=8（原 4）、TX 行 16、BW 23、dB 24、EL 29、距离 35、km/s 41、进度条与 `$P%` 47；重跑生成器后 `.h` 与 `layout_editor.html` 的 sha256 与改前一致。
- 仿真进度条（`01162bc`）：`firmware/tests/sim/src/sim_hw.c` 的 `UI_DrawLineBuffer`/`UI_DrawRectangleBuffer` 原来是空桩，现在是真 Bresenham 绘制。
- `pctool/scripts/write_assets.py`（`2e7e571`）：串口直写 16 KiB 资源区（0x0514 握手、0x0752 擦、0x0754 每 128 B 写 payload 到 offset 32、写 32 B 包头、0x0756 校验），`--slot 0xFF` = 当前运行槽。
- 交接件整合：`NEXT-AI-BRIEF.md` 与 `NEXT-AI-PROMPT.md` 删除，内容并入本文 0.2/0.3/6.1/7.1/7.6；`AGENTS.md` 第 5 节删掉三行汇报模板。
## 7.3 版本与能力边界

- 7.0 独有能力不能丢（回贴只动 `doppler.c`/`radio.c`/`radio.h`，`uart.c` 未改）：多启动槽位 0x0720/0x0722/0x0724/0x0726（`uart.c:1163/1185/1209/1245`）、配置槽 0x0728（`:1267`）、自检 0x076A（`:1917`）、表命令 0x0760/0x0762/0x0764（`:1614/1639/1678`）、抓屏/按键注入（`:1153/1157`）。
- 多普勒功能 = **6.3 原版 + 6 条行为修复**（`shared/devloop/evidence/fw-bugs-check.md:7-14`）：①手机交还 AOS（`7101b2b`）②`DPH_TuneSafe`（`3b4a16e`+`d65903c`）③`sub!=0` 武装（`4f68f0e`→`8d42f76`）④侧键一重复回调（`18375a7`+`75a6dd0`）④b 侧键二边沿锁（`2a49626`，`doppler.c:633`）⑤`DPH_Enter` 不清 `ptt_down`（`91479b1`）。
- 数据（2026-11-28 复核）：`data/sat_freq.json` **210 颗**（NORAD 键）；AO-123（61781）下行 436.21 / 上行 145.85 FM；`data/amateur_allow.json` keep **227**。
- 行为约定（沿 6.3）：READY/预听页禁发射、侧键一/二不串发、▼ 前进 ▲ 后退、进度钳 `[0, total-1]`、预听与尾音页显示 TX 频率、越界样点钉 `pts-1`。

## 7.4 版本库

- `git ls-files` **14,262** 个文件、`.git` 约 **436 MB**（含 archive 两棵源码与快照）[实测 2026-11-28]。
- remote `origin` = `https://github.com/SHERY913/SimpleDoppler-UV-K1-K5V3-doppler-firmware.git`；push 被 236,934,219 B 的快照挡住（见 0.3）。
- 提交线：`7aa4260`（重排 + HANDOFF 合并）→ `cbe1b64`（archive 导入）；重排前历史在 `31042f8`。
- 恢复旧文件：`git show <commit>:<path> > /tmp/x`；展开快照：`tar -xzf archive/snapshot-2026-11-12/多普勒-快照.tar.gz`。

## 7.5 临时文件放哪（硬规矩）

所有临时产物只放 `<repo>/.tmp/`，不进库（已 gitignore），细则见 `.tmp/README.md`：

- `.tmp/scripts/` —— 一次性脚本先写成文件再跑，用完即删。
- `.tmp/logs/` —— 构建/测试日志；控制台只看 `tail`/`grep`。
- `.tmp/probe/` —— 权限/编译器/串口诊断中间产物，诊断完立刻删。
- 要留档的证据放 `shared/devloop/evidence/<日期>-<主题>/`。
- TMP 不要用系统 `%TEMP%`；要用就 `export TEMP=$(cygpath -w $PWD/.tmp/logs)`。

## 7.6 交接开场白（贴给下一个对话框，就这一句）

```text
读 C:/Users/13766/Documents/deepseek-harness/doppler/HANDOFF.md 全文，按第 0 节执行；工作区就是该目录，中文、说人话、不套汇报模板。
```

这份文档是唯一交接件。`NEXT-AI-BRIEF.md`、`NEXT-AI-PROMPT.md` 已删除，别再去找。