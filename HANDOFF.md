# 多普勒 —— 交接总文档（唯一真源）

> 每次交接只改这一份。原来的 `WORKFLOW.md` 与 `docs/项目说明.md` 已并入本文并删除（git 可找回）。
> 工作区：`C:/Users/13766/Documents/deepseek-harness/doppler`（纯 ASCII 是硬要求）
> 项目：给 F4HWN SSTV 电台（v7.0.0 Fusion 基座）加「卫星多普勒跟踪」页 + PC 工具 + 安卓 App。作者 BG0FPJ。

---

# 第一部分 · 项目是什么

业余卫星低轨，过境几分钟，多普勒频移让 FM 话音从清楚变噪声。传统做法是电脑实时喂频率给电台。
本项目把这件事前置：**过境前在 PC 上算好整趟频率变化，写成表烧进电台外部 flash**，电台自己按表改频，
全程不需要电脑，也不碰静噪和音频通路。

- 表区 `0x1BA000..0x1CA000`（64 KiB），校准页 `0x1B9000`，样点区偏移 `0x1000`；串口协议 proto 7
- 表格式：**固件读 v6（8 字节/样点，含方位角 AZ）**；PC/APP 均已跟到 v6（8 字节，含方位角）——2026-11-28 收口
- 播放：电台每 10 ms 一拍，把按表算出的频率字写进 BK4819（收/发两路）

## 组成

| 组成 | 位置 | 技术 | 干什么 |
|---|---|---|---|
| 固件 | `firmware/` | C（ARM） | 多普勒页、串口协议、按表改频、抓屏 0x0741 / 按键注入 0x0742 |
| PC 工具 | `pctool/app/` + `pctool/verify/` | Python | 算过境、生成表、写表、校验、回归网 |
| 排版器 | `pctool/scripts/layout_editor.html` | HTML+JS | 拖版面 → 导出 JSON → 同时落固件与 App |
| 安卓 App「多普勒 NG」 | `app/` | Kotlin + Compose | 查卫星、看过境、生成写表、SSTV、天图、地图、设置 |

固件入口 `firmware/App/app/doppler.c` / `doppler.h`；路由搜 `DISPLAY_DOPPLER`（`app.c`）；串口在 `App/app/uart.c`。

---

# 第二部分 · 地图

```text
doppler/
  HANDOFF.md            本文（唯一真源）
  AGENTS.md             6 行，只指向本文（harness 会自动加载它）
  firmware/             v7.0.0 Fusion 源码；build/Fusion/ 产物；tests/sim/ 假电台
  app/                  安卓 App（app/ 模块、tools/、build.bat、verify.sh）
  pctool/app/           PC 工具主程序（doppler_tool.py、doppler_core.py、radio_proto.py、sat_freq.py、
                        i18n.py、refresh_tle.py、tle_sources.py、serial_bridge.py、probe_fw.py、
                        F4HWN-Doppler-Tool.spec、入口 bat、ico/ tools/ 音频工具/ 硬件测试/ sat_pics/ _d3/）
  pctool/scripts/       生成器（gen_layout.py、layout_editor.html、gen_sat_freq.py、embed_transponders.py、
                        make_sdp4_truth.py、_build_fonts.py、打开排版器.bat）
  pctool/verify/        回归网（verify_*.py 17 个 + verify_all.sh，脚本自己算 ROOT）
  docs/                 UI-定案、真机安装-安卓、外部参考-Look4Sat、流程图/按键映射、交接-*
  data/                 sat_freq.json（频点唯一真源）、amateur_allow.json
  artifacts/            当前交付：一对 bin + exe + 两个 apk + README.md + MANIFEST
  shared/tools/         抓 AMSAT/PaleWire 频点、生成白名单
  shared/devloop/       checks/ goldens/ evidence/ fixtures/ table-backups/ + dump_layout.py、gapmap.py
  archive/              历史保真区（进库、只追加）：firmware-7.0.0-base/（上游官方基座 4,830 文件）、
                        firmware-6.3.0/（上一代基线 4,604 文件，合并参考）、coast/（海岸线 bin）、
                        snapshot-2026-11-12/（整仓 tar.gz 226 MB + 当时未提交清单）。见 archive/README.md
旧树（已全部导入 archive/，磁盘上仅作对照；_park 可删）：
  ../default-workspace/多普勒/                      6.3 时期工作区
  ../default-workspace/fw-v7/                       7.0 源码原位置（已复制为 firmware/）
  ../default-workspace/doppler-ng/                  安卓原位置（已复制为 app/）
  ../default-workspace/_park/固件源码/uvk1-v6.3.0   6.3 源码，与 firmware 的 doppler.c 忽略空白仅差 52 行（2,527 是缩进假象）
```

安卓必须在 ASCII 路径：Gradle test worker 在中文路径下整包 `ClassNotFoundException`。

## 数据怎么流

```text
data/sat_freq.json --SGP4+多普勒--> 表(64 KiB) --USB串口 proto7--> 外部 flash 0x1BA000..0x1CA000
                                                                  └--10ms一拍--> BK4819 频率字(收/发)
pctool/scripts/layout_editor.html --JSON--> gen_layout.py --> firmware/App/app/doppler_layout.h
                                                         └--> app/app/src/main/assets/layout/*.json
```

---

# 第三部分 · 命令

```bash
# 编固件 → firmware/build/Fusion/f4hwn.fusion.image.bin + f4hwn.fusion.assets.bin（必须成对）
cd firmware && PATH=<workspace>/tc/root/mingw64/bin:$PATH \\
  cmake --fresh --preset Fusion && cmake --build --preset Fusion -j

# 回归（九层；--fast 跳过要设备的显示层）
bash pctool/verify/verify_all.sh --fast

# 假电台仿真
FW=<workspace>/firmware bash firmware/tests/sim/build.sh all
FW=<workspace>/firmware bash firmware/tests/sim/negctl.sh 9   # 阳性对照：删掉修复必须变红

# 版面
python pctool/scripts/gen_layout.py "<导出的.json>" "2026-11-02 01:09"
python pctool/verify/verify_layout.py
python firmware/tests/sim/check_layout_overlap.py
pctool/scripts/打开排版器.bat

# 打 exe → OUT/dist，再复制成 artifacts/SimpleDoppler.exe
cd pctool/app && python -m PyInstaller --noconfirm --clean --distpath OUT/dist --workpath OUT/build F4HWN-Doppler-Tool.spec

# 安卓
cd app && ./build.bat        # gradle --offline assembleDebug
python app/tools/deploy.py   # 别用 adb install（vivo 弹确认页会失败）
```

环境：固件工具链 `<workspace>/tc/root/mingw64/bin`；JDK 21 `C:/Users/13766/.jdk/jdk-21.0.2`；
Gradle 8.7 `<workspace>/tc/gradle-8.7`；adb `<workspace>/tc/sdk/platform-tools/adb.exe`；
回归后三层要真机（vivo iQOO Neo3 / Android 11，1080x2340@480）或 MuMu。真机细节见 `docs/真机安装-安卓.md`。

**沙箱限制**：本沙箱 shell 里 `arm-none-eabi-gcc.exe` 写临时文件一律 Permission denied
（`The C compiler identification is unknown` / `can't create .tmp/t2.o`）。编译必须在 `terminal_open` 开的真实终端里跑。

---

# 第四部分 · 怎么干活

## 4.1 角色分工（不可越界）

| 角色 | 只做这些 | 明确不做 |
|---|---|---|
| **经理（lead）** | 批次审批、烧录决策、合并裁决 | 不写代码、不改文件、不自己跑长验收 |
| **AI 执行体** | 改码、编译、跑测试、抓证据 | 不做「要不要烧」的决定 |
| **子代理** | 只干任务书里那一个变更集 | 不许自由探索、不许顺手重构 |

经理只有两个动作：**批 / 不批**、**烧 / 不烧**。

## 4.2 上下文纪律（违反这条的活儿直接作废）

本目录曾让一个模型烧掉 3000 万 token 而零落地。防复发：

1. 禁止大面积扫仓库：不 `ls -R`、不 `cat` 整文件、不读 48 文件的平铺目录。
2. 先建地图再动手：`repomap`（budgetTokens 4000~8000）或 `grep` 的 files_with_matches，拿到 `文件:行号` 再精读。
3. 单次读取 ≤150 行（`offset` + `limit`）。
4. 派子代理必须给坐标：写清「改 `firmware/App/app/doppler.c:1234` 这一支」，禁止「你去看看怎么实现的」。
5. 子代理任务书三件套：允许读的文件清单（≤5 个）、要改的行、验收命令与期望退出码。缺一样打回。
6. 日志不进上下文：`| tail -n 50` 或 `grep -iE "error|fail"`，完整日志落文件，只报路径。
7. 子代理回报 ≤15 行：结论 + 改动 `文件:行` + 失败原文。

## 4.3 变更集流程（顺序不可颠倒）

**先编译 → 再跑 PC 与仿真测试 → 绿了才谈烧录。** 烧完才发现测试不过 = 经理失职。

| # | 环节 | 门槛（机器证据，口头「绿了」不算） |
|---|---|---|
| 1 | 建变更集 | 一次只动一个端（固件 / APP / PC），改完冻结，列出改动 `文件:行` |
| 2 | 编译固件 | 真实终端跑 cmake，退出码 0；image+assets 成对，记 sha256 |
| 3 | PC 回归 | `verify_all.sh`，退出码 0；日志落 `shared/devloop/evidence/<日期>/` |
| 4 | 仿真回归 | `build.sh all` fail=0；涉及修复项时 `negctl.sh N` 必须**真红过** |
| 5 | APP 验收 | `build.bat` 退出码 0 → `deploy.py` 装真机 → uiautomator 读界面 + 截图带时间戳 |
| 6 | PC 冒烟 | 起 exe → 连串口 → 写一张表 → 回读校验，退出码入账 |
| 7 | 合并 | 经理看 diff + 证据全绿才批 |
| 8 | 烧录 | 走 4.4 闸门，非 0 不烧 |
| 9 | 交付 | 仅**发布候选**原子替换 `artifacts/`，保留上一版 + `artifacts/MANIFEST.md`（版本、sha256、构建时间、测试 ID）。改文档不算变更集 |

## 4.4 烧录闸门（脚本强制，不靠人记）

`shared/tools/flash_gate.sh`（若无先补）必须全部通过才允许写串口：

1. 镜像与资源包 **build_id 配对**（不配对 = 黑屏，字模只在资源包里）；
2. 两文件 sha256 与该次构建记录一致；
3. **槽 0 = 主系统，永久拒绝**；
4. 目标槽 ≠ 当前运行槽；切槽由操作员手动；
5. 镜像 ≤ 118 KiB（`INT_APP_SIZE 0x1D800`）。

```bash
D=C:/Users/13766/.dsh/plugins/dsh-devloop/bin/devloop.mjs
node "$D" slotinfo   --port COM7
node "$D" flash      --port COM7 --slot N --bin artifacts/f4hwn.fusion.image.bin
node "$D" assetflash --port COM7 --slot N --bin artifacts/f4hwn.fusion.assets.bin
```

flag 是 `--bin` 不是 `--file`。真机验收用 `dev_call screenshot` / `dev_call key`（0x0741/0x0742），不开浏览器。

## 4.5 并行与锁

固件/APP/PC 可以并行干活，但下列资源互斥，用 `shared/devloop/.locks/<名>.lock` 串行：
`firmware/App/app/doppler_layout.h`（只有 gen_layout.py 能写）、`artifacts/`、COM 口、`pctool/verify/` 产物目录。
合并由经理统一做，子代理不许互相覆盖。

## 4.6 禁止事项（触犯即回滚变更集）

- 禁 `git checkout .` / `git restore .` / `git reset --hard`；**不擅自 commit**。
- 禁未批准修改 `artifacts/`、`data/sat_freq.json`、`firmware/App/app/doppler_layout.h`。
- 禁烧非发布候选、禁烧槽 0、禁烧当前运行槽。
- 禁把「编译绿 + 自检绿」当「能用」；注释说它做了 ≠ 代码真做了。
- 禁只有绿、没有红过的测试。
- 禁自改需求、自扩范围、自加功能；需求被推翻时立刻接受重做，不解释原设计。
- 禁在操作员说「先不干了/我睡了」之后继续排活或留待确认问题。
- 禁长篇贴回对话：一次只给结论 + 表 + 证据路径。
- 禁沙箱里硬跑 arm 工具链（Permission denied，见第三部分）。

## 4.7 不确定怎么办

缺参数写占位符继续（`[SLOT]` `[SHA256]`）；要人拍板做成选择题：一次一件、2~4 选项、每项带实测数字。

## 4.8 操作员怎么工作

他不看长回复，原话：「你埋头搞就行，不用给我输出太多文字，我一般也只看你给我提的问题」。

- 决策做成选择题，带实测数字（「这目录 144M，删了以后 assembleDebug 要重跑 36 秒」）。
- 不汇报进度、不贴过程；干完一句话结果 + 一张表。
- 他反问是在纠你的用词，下次用他的词（「卫星列表里那 627 颗」而非「catalog」）。
- 他会推翻需求，推翻就重做，不解释原设计。
- 他不在的时候别问。

## 4.9 工具链：插件 / skill / 本机指令怎么用

> 先看会话里的工具与 skill 目录，**匹配当前任务才加载**，不要为了「显得严谨」把全部 skill 拉一遍（那是纯烧 token）。

| 工具 | 什么时候用 | 注意 |
|---|---|---|
| `repomap` | 接手陌生代码、找符号在哪 | 只给签名+行号，不给实现；`budgetTokens 4000~8000`，别开满 |
| dsh-ops 的文件 API（`ops_glob`/`ops_grep`/`ops_inspect_local_file`/`ops_read_files`/`ops_edit_file`） | 所有列目录、搜、读、改 | 程序**首行必须** `// plan: ...`；缺的 API 要上一轮 `ops_load_sdk` 加载，本轮才生效 |
| batching-guidance | 一次要做几件互不依赖的事 | 无依赖 `Promise.all` 并行，有依赖按顺序 await，别一次一问 |
| billion-context（`compress`/`search_context`/`decompress`） | 消化完的工具输出、长日志 | 折叠已消费内容，不是避免用工具；压缩摘要要能独立读懂 |
| dsh-verify（Witness） | 只用于 Web：`pctool/scripts/layout_editor.html` | Playwright 三引擎、spec JSON、出 report.html+截图，退出码 0/1；**碰不到固件/串口/真机** |
| devloop 本机指令（`dev_open` `dev_slotinfo` `dev_flash` `dev_call` `dev_check` `dev_wait`） | 烧录、抓屏、按键注入、验收 | 槽 0 硬拒；`dev_flash` 拒写当前运行槽；抓屏 `dev_call screenshot`、注入 `dev_call key` |
| skill `flash-firmware` | AI 自判：编出新 bin、设备版本与本地不符、断言像没生效 | 走串口直烧，不开浏览器；烧前先过 4.4 闸门 |
| skill `embedded-systems` | 改固件、时序、外设、中断 | — |
| skill `android-automation` | 装 App、点界面、抓屏对比 | ADB + uiautomator，APP 验收第 5 步靠它 |
| skill `reva-reverse` | 反汇编已烧的 bin，确认某段代码真在镜像里 | 冷启动 Ghidra，别常驻 |
| skill `task-decomposition` | 判「自己干 / 写循环 / 开子代理 / 编排」 | 拆不拆先算账，别默认开一堆子代理 |
| skill `grill-me` | 需求含糊、方案有岔路 | 一次一问把决策树走完，再开工 |
| skill `karpathy-guidelines` | 改代码要收窄范围 | 外科手术式改动，不做顺手重构 |

skill 正文与本文冲突时：**以实测为准**，并把结论回写进本文（见 4.10）。

## 4.10 这份文档不是圣旨（允许推翻前任）

写这份文档的也是 AI，会错。**随着轮次增加，错的东西会被反复继承，那才是真正的灾难。** 规则：

1. **证据等级**：冲突时排序 = 实测（命令输出/截图/退出码） > 自己读到的代码 > 本文档 > 上一轮的口头交接。
2. **每条结论尽量标来源**：`[实测]` `[读码]` `[推测]`。标 `[推测]` 的条目，第一次动它之前必须先验证。
3. **推翻合法**：结论可以改，但必须同一次改动里附证据（命令 + 输出、或测试 ID + 日志路径），并同步改本文。只在对话里说「其实不是这样」= 不算。
4. **禁止用「交接文件这么写的」当理由。** 也禁止把已经死掉的方案重来一遍 —— 所以待办里要写「为什么当年没做」，没写清的自己补。
5. **每轮接手做一次「待办复检」**：抽查 ≤3 条，凡是拿当前代码验证不成立的就删掉或改成新结论，别留着骗下一个。
6. **数字不许照抄**：路径、字节数、行号、版本号，引用前先用 `grep` 或 `stat` 核实；核不动就写 `[未核实]`。
7. **发现本文与仓库不一致，先改本文再干活**（一行改动即可），否则下一个 AI 会继续踩。

---

# 第五部分 · 状态与待办

## 当前状态（v7.0.0 基线，2026-11-27）

- 交付 = `artifacts/f4hwn.fusion.image.bin` 120,408 B + `f4hwn.fusion.assets.bin` 9,190 B，必须同批构建。
- 7.0 镜像内建抓屏 0x0741（7 页 x 128 B，XOR 混淆，903 B）与按键注入 0x0742。
- 烧录实录：槽 2 曾缺资源包 → 全黑（字模只在资源包）；补 assetflash 后正常。**教训：成对烧**。
- 版面由操作员自排：`pctool/scripts/layout_editor.html`（128x56、worst-case 告警、复制 JSON/C 数组）+ gen_layout.py。
- 数据（2026-11-13）：`data/sat_freq.json` 110 颗；AO-123 下行 436.210；`amateur_allow.json` keep 227。
- 6.3 时代的 17 条修复明细与行号已作废（v7 的 doppler.c 不是重写——缩进改过，忽略空白后与 6.3 只差 52 行（2026-11-28 实测 `git diff -w`））。行为约定仍成立：
  READY/预听页禁发射、侧键一/二不串发、▼ 前进 ▲ 后退、进度钳 `[0, total-1]`、预听与尾音页显示 TX 频率、越界样点钉 `pts-1`。

## 待办（技术挂账）

- **v5→v6 协议漂移（最高优先）[读码]**：固件权威 `firmware/App/app/doppler.h`（`DPH_VERSION 6u`、`DPH_PT_SIZE 8u`、
  `DPH_BASE_ADDR 0x001BA000`）；PC `pctool/app/doppler_core.py:30/33/814` 仍是 5/6/`"<hBHb"`；APP
  `app/.../TableFormat.kt:33/54` 仍是 5/0x162000；`firmware/tests/sim/mktable.py:23` 是 `'<hBHb'`。
  **金样本覆盖缺口（2026-11-28 记）**：`table_v6.golden.bin` 的 az 字节对全是 `00`（PC 侧这批 look 的方位角本来是 0），所以 az 只验了「写进去是 0」，没验「非零来回」。要补高强度覆盖，得让 `app/tools/gen_golden.py` 喂一组非零 az（如 10/200/359）重生成一份 `table_v6_az.golden.bin` 再做逐字节对比。

**已解决 2026-11-28**：PC/APP/夹具全升 v6（`DPH_VERSION 6` / `DPH_PT 8` / `"<hBHbH"`），金样本 `table_v6.golden.bin` 5,368 B md5 `1e0aa9791605e39475e89db6fdd4d539`；层1 三端 PT 8/8/8 与 VERSION 6/6/6 一致，`b_accept.py` exit 0，sim `RESULT: OK`。
- 排版器 defaultModel 与固件 `doppler_layout.h` 不同步（固件多 20 条 / 编辑器多 25 条），verify_layout 报 4 条漂移 [实测 v7 前旧树同样报，不是搬迁引入]。
- 6.3 → 7.0 两棵 `doppler.c` 忽略空白仅差 52 行（2,527 是缩进假象）（`_park/固件源码/uvk1-v6.3.0`，只读）[实测 diff]。
  当年没并：7.0 的 `doppler.c` 不是重写：已在新分支 `exp/paste-63-doppler` 回贴 6.3 版 + 补 `RADIO_ClampDbm`，待编译与真机验。
- ~~`negctl.sh` 写死 6.3 路径~~ **已核实为误报（2026-11-28）**：`negctl.sh:32-35` 是 `SIM=$(cd $(dirname …))` 相对解析，全树 `*.sh`/`*.bat` grep `6.3`/`uvk1`/`firmware-6` 命中 0 条。
- 双键同按（决定不修）；APK 1.5 写的表判 `BAD LAYOUT`；zip 内 bin 仍是 6.3 的 `29b0684e…`。
- 手机交还后停在 AOS 偏移（`DOPPLER_SetExtControl` 末尾）；`DPH_TuneSafe` 只看 `gCurrentFunction`；
  `sub != 0` 时武装倒计时被挂起；侧键一长按可能重复回调；`DPH_Enter()` 不清 `ptt_down`。
- **编译环境（2026-11-28 解决）**：本机 `%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi` 里有 Arm GNU Toolchain **14.2.1**，直接拿来做固件编译即可；仓库根 `build_fw.bat` 双击就编（自动按 PIO → `%LOCALAPPDATA%\arm-gcc` → PATH 找工具链）。**沙箱不是不能编**，早前失败只是 PATH 里没有 `arm-none-eabi-gcc`。
- **回贴实验（已编译通过，2026-11-28）**：分支 `exp/paste-63-doppler` 已把 6.3 版 `doppler.c` 覆盖进 7.0，并补 `RADIO_ClampDbm`（`radio.h:25` / `radio.c:50`）。预检：95 个标识符全解析、22 个外部 API 零签名漂移、`doppler.h` 30 个函数全实现。缺 arm 工具链未编译，下一步＝操作员 `cmake --fresh --preset Fusion && cmake --build --preset Fusion -j`，然后真机验开表/追踪/显示/退出恢复四项。
- 仿真编不到：`app.c` 派发层只能静态守（`check_dispatch.py`）；`GENERIC_Key_PTT` 是桩，
  `RADIO_PrepareTX` 拒发闸门没走过；亚音只能语义观测。

## 版本库

- 仓已含全部历史保真资产：`git ls-files` 14,228 个文件、`.git` 约 331 MB（含 archive 里的 6.3/7.0 两棵源码与 226 MB 快照 tar.gz）。
- 提交线：`7aa4260`（重排 + HANDOFF 合并）→ `cbe1b64`（archive 导入）。重排前历史在 `31042f8`。
- 恢复任一旧文件：`git show <commit>:<path> > /tmp/x`；展开快照：`tar -xzf archive/snapshot-2026-11-12/多普勒-快照.tar.gz`。

## 临时文件放哪（硬规矩）

所有临时产物只放 `<repo>/.tmp/`，不进库（已 gitignore），细则见 `.tmp/README.md`：

- `.tmp/scripts/` —— 一次性脚本先写成文件再跑（探针、批处理、临时 .c/.s/.bat/.ps1），别在命令行现拼长脚本；用完即删。
- `.tmp/logs/` —— 构建/测试日志（cmake、gradle、adb、pip）重定向到这里，控制台只看 `tail`/`grep`。
- `.tmp/probe/` —— 权限/编译器/串口诊断的中间产物（.o、.i、.bin），诊断完立刻删。
- 要留档的证据放 `shared/devloop/evidence/<日期>-<主题>/`，不放 .tmp。
- TMP 不要用系统 %TEMP%：本机 Temp 目录曾让 arm 工具链 `Permission denied`；要用就 `export TEMP=$(cygpath -w $PWD/.tmp/logs)`。

## 容易踩的约定

- `doppler_layout.h` 是**生成物**，改版面走排版器。
- bin 的 md5 每次重编都变（编进 `__DATE__`/`__TIME__`），**md5 不是源码指纹**；认版本读 `0x0772` 回包。
- 安卓布局写死在 360x672 设计空间，由 `Render.kt` 等比映射；内容区实际约 644 dp，贴底节点必须 `anchor` 含 `b`。
- 版式字体真实尺寸：tiny 4x6、small/bold 高 7 步进 6、big 13x16；align 1 居中、2 右对齐。

## 交接开场白（贴给下一个对话框）

```text
工作区 C:/Users/13766/Documents/deepseek-harness/doppler，先读 HANDOFF.md（唯一真源）。
读完只做三件事：repomap 建框架 → 按我给的 文件:行号 定位 → 出变更集方案等我批。
禁止扫仓库、禁止整文件读、禁止派子代理自由探索、禁止自作主张开工。
```
