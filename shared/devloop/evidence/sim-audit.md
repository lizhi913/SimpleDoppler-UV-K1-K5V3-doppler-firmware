# 仿真审计：firmware/tests/sim vs 7.0 树 + 回贴 6.3 的 doppler.c

> **给谁看**：接手 `firmware/tests/sim` 的人。**解决什么**：把 2026-11-28 审计当时的红项和后来被提交修掉的项分开，别照旧结论重复劳动。**怎么用**：先读下面的结论摘要拿现状，需要证据链再往下翻「过程记录」。

术语：**绿门** = 会自动判失败的检查入口（`gate.sh` 第 2 步 `firmware/tests/sim/build.sh all`）；**负控** = 故意把代码改坏，看检查会不会红；**桩** = 仿真里替掉硬件的假实现。

## 结论摘要（2026-11-28 13:27 复核）

| 审计项 | 当时 | 现在 | 证据 |
|---|---|---|---|
| 1 三个源文件 40 个未定义符号 | 缺 `memcmp`/`strlen`/`strstr` | 已修（`08d3e87` 动了 `firmware/tests/sim/build.sh` 37 行） | 三个符号现在直接走 libc：`firmware/tests/sim/src/sim_gui.c:269`、`firmware/tests/sim/src/sim_hw.c:336`；`bash firmware/tests/sim/build.sh all` rc=0 |
| 2 影子头 `APP_SLOT_COUNT` | 48u，真头 64u | 已修 + commit `08d3e87`（改 `firmware/tests/sim/include/apps/app_overlay.h` 5 行） | 现两侧都是 `64u`：`firmware/tests/sim/include/apps/app_overlay.h:9` / `firmware/App/apps/app_overlay.h:69` |
| 3 样点步长硬编码 `k*6u` | 已改 `flash_pt_step()`（审计当场） | 沿用 | `firmware/tests/sim/src/sim_main.c` 的 `flash_pt_step` |
| 4 `negctl.sh` CTRL 11 锚点打不上 | 锚点失效 | 已修 + commit `08d3e87`（`negctl.sh` 396 行重写） | 锚点闸门现在在 `firmware/tests/sim/negctl.sh:261` 的 `exit 2` |
| A s4 不在 all 绿门 | 只单跑 | 已修 + commit `08d3e87`（提交标题「s4 修绿」） | `firmware/tests/sim/src/sim_main.c:2073` 在整趟路径调 `scenario_s4` |
| B 阳性对照 16 条 | 全红过 | 已修 + commit `08d3e87`（提交标题「负控重锚」） | `negctl_all.sh` 21 条 → 红 14 + 静态红 2，弃用 5 |
| C Bug2 双向断言 | 在 | 在 | `firmware/tests/sim/src/sim_main.c:1057-1089` |

**现状数字**（`shared/devloop/evidence/gate-2026-11-28_130853/summary.tsv` + 本轮实测）：

- 仿真 125 检查 / fail=0 / skip=1 —— `firmware/tests/sim/out/all.log` 末行 `RESULT: OK  (fail=0 skip=1)`，`[ PASS ]` 125 行、`[ FAIL ]` 0 行。
- 负控 `bash firmware/tests/sim/negctl.sh 9` → rc=1、`RESULT: FAIL  (fail=6 skip=0)`。**rc=1 和 FAIL 是期望值**，改坏了抓不到才是 bug。
- 唯一真 SKIP：`firmware/tests/sim/out/all.log:662` `[ SKIP ] s9 ppm 校准页：v7 的 9 页是时间校准，ppm 写盘已无 UI 入口（覆盖缺口）`，与 `gate.sh:26-30` 白名单的 s9-ppm 一条对得上。

**仍未修的三条**（原文 §10）：G 尾段钳位不可达；H s1h/m0 不在绿门；I 射频与 flash 时序硬缺口（`firmware/tests/sim/src/sim_hw.c:472-476` RSSI 恒 -80、`firmware/tests/sim/src/sim_hw.c:246-254` 写擦立即完成）。

**哪些是推测**：I 项「真机会落频/擦写时序出问题」是推测，仿真只证明「按当前模型跑通」；要确认只能上真机量 RSSI 与擦除耗时（[待确认] 本轮无设备，`python pctool/verify/verify_table_live.py` rc=2「找不到串口」）。

---

## 过程记录（2026-11-28 审计当天原文，行号对应本文件当前内容）

- 分支：`exp/paste-63-doppler`（HEAD 已含 6.3 回贴，`git diff --stat -- firmware/App/app/doppler.c` 为空）
- 审计人：eng-sim（子代理）｜日期：2026-11-28
- 口径：HANDOFF 4.10 实测 > 读码 > 文档 > 口头。每条标 [实测]/[读码]。
- 复现命令（宿主已加 mingw64/bin 到 PATH）：
  - `bash firmware/tests/sim/build.sh all` → 末行 `RESULT: OK  (fail=0 skip=1)`，PASS 125 行，日志 `.tmp/logs/sim_all_final.log`
  - `bash firmware/tests/sim/build.sh s4` → `RESULT: OK  (fail=0 skip=0)`（已修绿并纳入 all，见 §7.1 / §9.9）
  - `PYTHONIOENCODING=utf-8 python firmware/tests/sim/check_layout_overlap.py` → `结果：OK（74 格 / 9 页，最坏串下无重叠、无出屏）`
  - `bash firmware/tests/sim/negctl_all.sh` → `阳性对照：红 14 + 静态红 2，弃用 5，失败 0` / `RESULT: OK —— 每一条活的守卫都红过`（见 §7.2）
  - nm 双验：`nm -u out/doppler.o` = 40，`nm --defined-only out/sim_hw.o out/sim_main.o` = 168，`comm -23` 只差 `memcmp/strlen/strstr`

## 1. 结论表

| # | 必查项 | 结论 | 一句话证据 |
|---|---|---|---|
| 1 | build.sh 源清单 / 桩层覆盖 | **跟上了**（有设计性缺口） | 3 个源（build.sh:109,114-116）；40 个未定义符号里 37 个非 libc 全被桩层定义，缺的 3 个是 `memcmp/strlen/strstr` |
| 2 | tests/sim/include 影子头 | **落后（已修 1 处）** | `include/apps/app_overlay.h:8` 曾写 `APP_SLOT_COUNT 48u`，真头 `App/apps/app_overlay.h:69` 是 `64u`；audio.h 逐字节同真头，gpio/scheduler 语义等价 |
| 3 | 表几何与常量 | **跟上了 + 有 1 个 bug（已修）** | mktable.py 已 v6/0x1BA000/0x1000/`<hBHbH`；`data/table_sim.bin` 实测头 `44 50 54 31 06 02 10 00 00 b0 1b 00`（DPT1、ver=6、count=2、data_off=0x1BB000）。bug：`src/sim_main.c` 样点步长硬编码 6 字节 → 已改为按版本选 8/6 |
| 4 | 版面守卫数据来源 | **跟上了（守卫），对照脚本落后** | `check_layout_overlap.py:29` 直接读 `App/app/doppler_layout.h`，实跑 74 格 / 9 页 OK；但 `negctl.sh` CTRL 11 的锚点是老版面行，打不上补丁 |
| 5 | 新行为断言 | **跟上了（6 条全在，且都红过）** | `BK4819_SetAF`（s1）、`RADIO_ClampDbm` 上/下/区间三条（s1）、子页闸门到点开跑（s11 d）、侧键一边沿锁（s5）、交还重装回标称频点（s11 c）、侧键二边沿锁连投十次（s10，eng-fw 2026-11-28 落地 `doppler.c:634-636`）。改后 125 PASS / 0 FAIL / 1 SKIP |
| 6 | 跳过项与真实缺口 | **只剩 1 条真 SKIP** | s9 的 SKIP 现在只覆盖"v7 没有 ppm 校准 UI"（`sim_main.c:1455`）；CAL 记录的 CRC 读回路径已成真断言（`sim_main.c:1437`）。无射频：`sim_hw.c:356-360` RSSI 恒 -80；无 flash 时序：`sim_hw.c:246-254`/`260-266` 立即完成 |
| A | `all` 绿门覆盖面 | **已修** | s4 已进 all（`sim_main.c:2031`，s11 之前），期望按 `last_freq` 去重语义重写，10 PASS / 0 FAIL（见 §7.1）；s1h、m0 仍不在绿门（见 §10.D） |
| B | 阳性对照层 | **已修：16 条活对照全部红过** | `negctl_all.sh` 实测红 14 + 静态红 2，弃用 5（4/5/7/14/18，理由在脚本与 §7.2），失败 0。第一轮是 3 红 / 16 锚点失效 |
| C | Bug 2（发射中不写 PLL，`dph_tune_safe`） | **已补双向断言** | s5：跑 6 s（RX 条数在涨）→ 按住 PTT 6 s（条数冻结、芯片停在上行频点）→ 松手（条数继续涨、芯片回过境段），`sim_main.c:1057-1089` |

## 2. 项 1：build.sh 编什么、桩层够不够

[读码] `firmware/tests/sim/build.sh`
- `:109` `SRC="${DOPPLER_SRC:-$APP/app/doppler.c}"` —— 固件源码原样编，零改动；`DOPPLER_SRC` 只给 negctl 的 `out/neg/` 副本用。
- `:114-116` `for f in sim_hw.c sim_main.c` —— 桩层两个源。
- `:119-120` 三者链成 `out/doppler_sim.exe`。**没有 app.c、没有 radio.c/bk4819.c/py25q16.c/audio.c** —— 全部由桩顶掉。
- `:78-88` `FW_INC` 与 `compile_commands.json` 同序；`:101` `-I "$SIM/include"` 抢在上游前面，只顶掉 4 个同名头（`driver/gpio.h`、`scheduler.h`、`apps/app_overlay.h`、`audio.h`）。
- `:57`/`:69` 的 `-D` 集从 `build/Fusion/compile_commands.json` 里 doppler.c 那条抽（`firmware/.defs_full.txt` 当前不存在）。

[实测] 符号覆盖（编译期 + nm 双验）：
```
doppler.o  UNDEF   = 40
sim_hw.o + sim_main.o  DEFINED = 168
comm -23 → memcmp, strlen, strstr      （仅 libc，链接器从 zig 自带 CRT 取）
```
→ 37/37 个非 libc 外部符号都有桩，**编译过 + 链接过不等于覆盖**这条已经排掉（覆盖表来自 nm，不是来自"编译成功"）。
结论：**跟上了**。唯一缺口是 app.c 不编，派发层靠 `check_dispatch.py:3-8` 静态守（它守的是 `app.c` 里 `gCurrentFunction == FUNCTION_TRANSMIT` 分支把 PTT 交回 `DOPPLER_ProcessKeys`），静态守能挡"改坏顺序"，挡不住"运行时永不执行"。

## 3. 项 2：影子头 vs 真实头

逐字段对比（被判分的结构全在真头里，影子只顶 4 个头）：

| 影子头 | 真头 | 结论 |
|---|---|---|
| `tests/sim/include/apps/app_overlay.h:8` `APP_SLOT_COUNT 48u` | `App/apps/app_overlay.h:69` `64u` | **落后，已修** → 现 64u，注释同步（`REGION_BASE 0x00102000u` / `STRIDE 0x00002000u` 两边本来就一致） |
| `tests/sim/include/audio.h` | `App/audio.h` | `diff --strip-trailing-cr` = 0 行，**未落后**（整份副本，只因它 include `driver/gpio.h` 才必须同级） |
| `tests/sim/include/driver/gpio.h` | `App/driver/gpio.h` | 4 个 PIN 语义等价：`GPIO_PIN_PTT=(1,1<<10)`→`GPIOB_PIN10`、`BACKLIGHT=(5,1<<8)`→`GPIOF_PIN8`、`FLASHLIGHT=(2,1<<13)`→`GPIOC_PIN13`、`AUDIO_PATH=(0,1<<8)`→`GPIOA_PIN8`；只省了 LL 实现体 |
| `tests/sim/include/scheduler.h` | `App/scheduler.h` | 影子无条件声明 `SCHEDULER_GetTick10ms()`，真头只在 `ENABLE_FEAT_F4HWN_OVERLAY_APPS \|\| ENABLE_FEAT_F4HWN_K5VIEWER` 下声明；doppler.c 恒用到 → 对判分等价，**未落后** |

被判分的结构（`dph_header_t`/`dph_item_t`/`dph_cal_t`/`gEeprom`/VFO）**全部来自真头**（`App/app/doppler.h`、`App/settings.h`），没有影子副本，所以不存在"结构字段漂移"这一类风险 —— 风险只在上面 4 个宏/声明头。

## 4. 项 3：表几何与常量

[读码] `firmware/tests/sim/mktable.py`：`BASE=0x1BA000`、`SOFF=0x1000`、`TBL=0x1BB000`、`HDR_FMT '<4sBBHII'`、`ENT_FMT '<16sIIIHHHHHBB'`、`PT_FMT '<hBHbH'`（int16 Hz / uint8 仰角 / uint16 km / int8 径向速度 / uint16 方位角），头 `version=6`、`data_off=TBL`。无 `0x162000`、无 6 字节、无 ver 5。

[实测] `data/table_sim.bin`（65,536 B）头 16 字节：`44 50 54 31 | 06 | 02 | 10 00 | 00 b0 1b 00 | 61 35 00 00` → magic `DPT1`、ver 6、count 2、hdr_size 16、data_off `0x001BB000`、date 0x3561。与 `doppler.h:41-52`（`DPH_VERSION 6u`、`DPH_PT_SIZE 8u`、`DPH_PT_SIZE_V5 6u`）一致。

[读码] `doppler.c:197-200` `return (hdr.version >= 6u) ? DPH_PT_SIZE_V6 : DPH_PT_SIZE_V5;`；`:219-233` 按 psz 读样点；`:235-263` 方位角只在 ver>=6 读；`:401` 校验 `hdr.data_off == DPH_BASE_ADDR + DPH_SAMPLE_OFF`。

**bug（已修）**：`src/sim_main.c` 的 `flash_sample()` 用 `k * 6u` 定位第 k 个样点 —— v5 步长硬编码。v6 表 120 点、每点 8 B，k>0 全部错位（例如第 6 点读的是第 4.5 点）。修法：新增 `static uint32_t flash_pt_step(void)`（`sim_main.c:139-146`），读头第 5 字节 `h[4] >= 6u ? DPH_PT_SIZE : DPH_PT_SIZE_V5`，与 `doppler.c:197-200` 同口径；`flash_sample` 改用 `k * flash_pt_step()`。→ s4 由 6 红降到 5 红（"`末条 RX_FREQ 等于 LOS 样点频点`" 转 PASS）。

**文档落后（已修）**：`tests/sim/README.md:37` 原写"造一张 v5 合规表 … 0x162000..0x172000"（老值）；`:44` 原写"46 个未定义符号"；`:50` 原写"doppler.c 仍是交接-26 的 49 insertions" —— 三行已按实测更新（读 `firmware/App/app/doppler.c` 现行原文，diff 为空）。

## 5. 项 4：版面守卫的数据来源

[读码] `tests/sim/check_layout_overlap.py:29` `LAYOUT = os.path.join(ROOT, 'App', 'app', 'doppler_layout.h')` —— **直接读固件真头，零硬编码**；算法按 `DPH_DrawPage` 复算字宽（font0 4 px、font2 7 px、font3 `DPH_BIG_STEP=13`、align 1 居中 / align 2 右对齐），占位符按最坏串展开（`$Y`="1267.99000"、`$Z`="T254.0"）。
[实测] 实跑：`结果：OK（74 格 / 9 页，最坏串下无重叠、无出屏）` —— 与版面同步后的 74 条 9 页对得上。
[实测] `build.sh all` 每次都先跑它和 `check_dispatch.py`（静态守卫，不需编译器）。
**落后点（未修）**：`negctl.sh` CTRL 11 想用 `{ 1, 0, 0, 46, 39, "$*s" }` 造重叠，那行在版面重排后已不存在（现在 `doppler_layout.h:27` 是 `{ 1, 0, 2, 126, 31, "ST $*s" },`），于是 CTRL 11 变成 `AssertionError: 0`。守卫本身没问题，是对照的锚点没跟。

## 6. 项 5：五条新行为断言

补前：5 条**全部没有**直接断言（旧断言只看"芯片频点/相位"，行为改回去也不一定红）。补后（行号全在 `firmware/tests/sim/src/sim_main.c`）：

| 新行为 | 断言位置 | 实测 |
|---|---|---|
| `BK4819_SetAF(BK4819_AF_FM)`（`doppler.c:108/593/607`） | `:446-451`（s1，查 EV_APP 的 `a==1`/`b==1`，`BK4819_AF_FM=1u`，bk4819.h:29） | PASS "开静噪时调了 BK4819_SetAF(BK4819_AF_FM)" |
| `RADIO_ClampDbm` 上下限（`radio.h:31-32` -139/-53） | `:428-436`（s1，上钳 -53 / 下钳 -139 / 区间内原样 -80） | 3 条 PASS |
| 子页闸门到点开跑（`doppler.c:874-891`） | `:1700-1721`（s11 d 段：SetClock(9802,1) → Start → 长按 M 武装 → `key_tap(KEY_0)` 开信息页 → 推到 AOS 之后） | PASS "信息子页开着也照样到点进跟踪页"、PASS "进 RUN 之后武装位已被清掉"；日志 `# 子页开着、AOS 之后 phase = 2` |
| 侧键边沿锁不双触发（`doppler.c:615-624`） | `:1023-1030`（s5，`count_ev_a(EV_RADIO,1)` 前后不变） | 2 条 PASS；日志 `# 重复按下之后 EV_RADIO(1) 条数：2 → 2` |
| 交还重装回标称频点（`doppler.c` 的 `DOPPLER_SetExtControl(false)` 路径） | `:1625-1641`（s11 c 段：`SetExtControl(false)` 后比芯片频点 + 找一条 `a==e->freq10` 的 EV_RX_FREQ） | 2 条 PASS；日志 `# 交还后芯片 = 14580000（表项标称 14580000）` |

仍未覆盖（列差量 D）：
- **Bug 2 `dph_tune_safe`（`doppler.c:129-133`：`ptt_down || so50_tx || FUNCTION_TRANSMIT` 时不写 PLL）**：没有任何断言。可用 s5 加一条——按住 PTT 时切相位（RUN→POST），断言 EV_RX_FREQ 条数不变。
- **侧键二没有边沿锁**：`doppler.c:626-649` `DPH_KeySide2` 只有 `if (!bKeyPressed || !hdr_valid) return;`，长按连发会连续换音环；真机 app.c 是否把 held 连发送到它未验（[推测] 风险）。

## 7. 附加发现（不在六项内，但更重）

### 7.1 s4 长期不在绿门 → 已修绿并纳入 all

`all` 的场景清单 `sim_main.c:1924-1947` = s1,s2,s3,s5,s6,s7,s8,s9,s10,s12,s11（s11 最后，因它会置 `clk_valid`）。**s4、s1h、m0 不在绿门内**，只有显式指定才跑。

[实测] `build.sh s4` → 5 红 + 关键数字：
```
# 事件共 132 条
# RX_FREQ 事件 113 条，范围 14579680 .. 14580314，反向跳变（>=5 单位）51 次，方向翻转 1 次
# TX_FREQ 事件 1 条
# 首条 RX_FREQ = 14579691，AOS 样点算出来是 14579680
[ FAIL ] 整趟有足够多的 RX_FREQ 事件                 (要求 >1000，实际 113)
[ FAIL ] RX_FREQ 极值与表内多普勒范围吻合             (表 14579680..14580315，实测到 14580314)
[ FAIL ] 首条 RX_FREQ 落在 AOS 样点（±2 个 10 Hz 单位内）(差 11 单位 = 110 Hz)
[ FAIL ] 过境尾段不再回放（交接-27：越界钉在 LOS 样点）
[ FAIL ] 30 s 发射里 TX_FREQ 条数约 30 条            (实际 1 条)
```
性质判断 [读码+实测]：这 5 条期望值全是按"每拍都写频点"的老固件写的。6.3 的 `dph_set_freq` 有 `freq10 == last_freq` 去重（`doppler.c:115-121`），表 5 s 一步、600 s 只有 ~113 次真实换频；TX 只在按下时写一次（`doppler.c:575-579`），`tx_div` 的 100 拍节流随重写一起消失；`rx_backs` 的判据 `f > rx_prev + 5u` 把表 SIM-PASS-A **对称抛物线**（-3200 → +3146 → -3200）的 59 步上升段全算成"回跳"。所以这是**仿真期望没跟上去重语义**，不是固件退步。

已修（只动期望，不改固件行为，`sim_main.c` 的 s4 段）：
- RX 条数 `> 1000` → `pts-12 .. pts+4`（≈ 样点数）
- 极值 `==` → 允许 ±2 个 10 Hz 单位（`hz2ten` 与固件取整方向不同，实测 14580314 vs 表 14580315）
- 首条 `±2` → `-2 .. +40`（READY 阶段已把芯片调到样点 0，RUN 首写被 `last_freq` 去重）
- 删掉 `rx_backs == 0`（判据本身在抛物线上无意义），改结构性 `rx_turns <= 1`（单峰）+ 既有 `rx_last == LOS 样点` —— 尾段钳位被删时 idx 越界，末条立刻不等于 LOS
- TX 条数 `25..35` → `1..8`
- 结果 [实测]：`build.sh s4` → `RESULT: OK  (fail=0 skip=0)`，10 PASS；已加进 all（`sim_main.c:2031`，s11 之前）。

### 7.2 阳性对照层曾大面积失效（违反 HANDOFF 4.6）→ 已全部重锚

[实测] 逐条跑 `negctl.sh 1..21` 分类：
- **红成立**：CTRL 15（`▼ 挪的是时间轴…` 变红）、CTRL 19（`武装被拒时有双响…` 变红）、CTRL 21（`表值 885 第 1 下：$Z = T67.0` 变红）
- **静态守 OK**：CTRL 10（`check_dispatch.py` 变红）
- **能打补丁但破坏不了行为**：CTRL 1（注释掉 `dph_set_freq` 的 `last_freq = freq10;` 之后 s1 依然全绿 —— 去重路径重排后"少一次去重"对任何断言都不可见）
- **锚点失效（打不上补丁）**：CTRL 2,3,4,5,6,7,8,9,11,12,13,14,16,17,18,20 —— 共 16 条

根因：这些 old 串引用的是 v6 树时代 doppler.c / doppler_layout.h 的原文，6.3 回贴把 `DPH_TxApply` 并进 `dph_set_freq()`、相位枚举改名 `DPH_PHASE_*`、音环改成静态数组（`doppler.c:630`）、版面重排成 74 条 9 页，锚点全断。
**已当场修**：给补丁段加闸门（`negctl.sh:103` 附近），锚点打不上时不再只抛 `AssertionError`，而是：
```
!! 对照 N 的补丁锚点在当前 App/app/doppler.c 里找不到（6.3 回贴后 negctl.sh 的 old 串过期）
!! 这是脚本落后，不是固件退步：按现行原文重锚该条 old 串后重跑
exit 2
```
CTRL 1/19/21 也已按现行原文重锚。

**第二轮：16 条全部重锚，`bash firmware/tests/sim/negctl_all.sh` 一键判定** [实测]

| # | 破坏对象（现行锚点） | 期望场景 | 红在哪 |
|---|---|---|---|
| 1 | `DOPPLER_SetExtControl(false)` 里的 `dph_tune_safe(cur_entry.freq10)`（`doppler.c:965`） | s11 | 交还控制权没有下发标称频点的 RX_FREQ（Bug 1） |
| 2 | RUN/PRE/POST → READY 的 `dph_tune_safe(cur_entry.freq10)`（`doppler.c:687`） | s5 | 回就绪页芯片 14579702，应为 14580000 |
| 3 | 四处 `OUTPUT_POWER_HIGH` 赋值（`doppler.c:158/163/495/497`） | s3 | 页内确实把功率顶到了 HIGH |
| 6 | 松手分支两处 `GENERIC_Key_PTT(false)` | s5 | 准入失败时的松手没有调 PTT(false)（E1） |
| 8 | `up10 == 0 && strstr(text,"$Y")` 的跳过（`doppler.c:1268`） | s6 | 纯接收条目上 $Z 那格是空的（E2） |
| 9 | `if (next_ms < 0) next_ms = 0;`（E5） | s7 | 按一下 ▲ 直接跳进尾音页 |
| 10 | app.c 的 PTT 抬起回调 | 静态 | `check_dispatch.py` 变红 |
| 11 | 版面 `ST $*s` 拖到 x8/y38 压 `VEL $H` + 删 page 7/8 的 `TX $Y` | 静态 | `check_layout_overlap.py`：3 处重叠/出屏 |
| 12 | 把 `DPH_PHASE_READY` 塞回 `dph_tx_allowed()` | s5 | 就绪页按 PTT 起不了载波（交接-31） |
| 13 | 含 `$*` 的整条不画（E9） | s7 | 跟踪页一进来就印出步进 |
| 15 | `dir = (Key == KEY_UP) ? -1 : 1` 反过来 | s7 | ▼ 挪的是时间轴、连按两下推过终点（E7） |
| 16 | CAL CRC 读出侧改成 `sizeof(cal) - sizeof(cal.crc)` | s9 | CAL 记录 CRC 正确时不被接受（ppm = 42 → 0） |
| 17 | `BK4819_SetCTCSSFrequency(cur_tone10)` 预写 | s10 | CTCSS 74.4 在 PA 打开之前落地 |
| 19 | 武装失败的双响（`doppler.c:818`） | s11 | 武装被拒时没有双响 |
| 20 | `if (!clock_set \|\| ext_ctrl)` | s11 | 手机接管时谎报武装（bit3） |
| 21 | 音环去掉 `0u` 那一站 | s12 | 表值 885 第 1 下：$Z = T67.0 |

弃用 5 条（脚本里保留编号 + 理由，不参与判定）：
- **4** 尾段钳位 `idx >= cur_entry.pts`：锚点还活着，但**现表几何下不可达** —— 项 0 = 120 点 × 5 s = 600 s、项 1 = 20 点 × 5 s = 100 s，与 `dur_s` 精确相等，而 Tick10ms/StepKey 都把 elapsed 钳在 `total-1`（`doppler.c:849-851`、`915-920`），idx 永远 ≤ pts-1。破坏它不会让任何场景变红，留着就是假对照（见 §10.D）。
- **5** 短按 M：6.3 改成 `menu_tap_pending` → 抬手执行，与旧"当场 BeginRun"同一拍，破坏不出差异；语义由 19/20 + s11 d 段覆盖。
- **7** 纯接收星双响早退：音环已并进 `DOPPLER_KeySide2`，该形态不存在；由 21 + s12 + s10 覆盖。
- **14** 与 12 共用 `dph_tx_allowed()` 闸门，重复。
- **18** `DPH_GuardVfo` 在 6.3 不存在（改成直接写 `gTxVfo->freq_config_TX` + 显式 `SetCTCSSFrequency`）。

绿门：`all` **不含** negctl（每条要重编一次，太慢）。单独一条命令：`bash firmware/tests/sim/negctl_all.sh`，全红才 `RESULT: OK`。

## 8. 项 6：跳过项与真实缺口（逐条影响面）

| 缺口 | 位置 | 影响面 |
|---|---|---|
| s9 ppm 校准跳过 | `sim_main.c:1344` `skip("s9 ppm 校准页：v7 的 9 页是时间校准，ppm 写盘已无 UI 入口（覆盖缺口）")` | v7 把 9 页改成 14 位时间校准（`doppler.c:698-735`、`796-801`），ppm 写盘没入口了，所以"ppm 校准读回"这条链路**没有任何端到端覆盖**（`dph_cal_t`/CRC/写盘/断电重读都不走）。CAL-CRC 类回归只能靠人读码。 |
| 无射频 | `sim_hw.c:472-476` `BK4819_GetRSSI_dBm() { return -80; }` | 后果：$D 字段恒 -80（钳位上下限走不到，只能单元断言桩本身，已在 s1 做）、静噪 `sql_open` 判定恒"有信号"、S 表数字全假、PA/AGC/失锁/邻道全不可测。凡是"信号强弱改变行为"的分支（S 表越界、弱信号保持发射、RSSI 抖动导致反复开关静噪）**在仿真里永远不进**。 |
| 无 flash 时序 | `sim_hw.c:246-254`（写：`memcpy` + `sim_emit(EV_FLASH,...)` 立即返回）、`260-266`（擦：`memset` 立即完成）、`270-283`（读写包装直通） | 没有 3 ms/页编程、45 ms/扇区擦、BUSY 轮询、写窗口越界、掉电半写、ECC、读回校验。后果：**掉电写坏表/校准、写超时、边写边读** 这一类真机会出事的地方全测不到；`DPH_LoadCal` 的"读回仍为 +76"这类断言只能证明 memcpy 语义对。 |

## 9. 已当场修的差量（全部已落盘，改完 `build.sh all` 全绿）

1. `firmware/tests/sim/include/apps/app_overlay.h:8`：`APP_SLOT_COUNT 48u` → `64u`，注释按 `App/apps/app_overlay.h:64-70` 重写（48 是 v6 树老值）。
2. `firmware/tests/sim/src/sim_main.c`：新增 `flash_pt_step()`（`:139-146`），`flash_sample()` 去掉 `k * 6u` 硬编码。
3. `sim_main.c:93-99` 新增 `find_app(a,b,from)`、`:101-110` 新增 `count_ev_a(kind,a)`。
4. s1 加 `RADIO_ClampDbm` 三条 + `BK4819_SetAF` 一条（`:428-451`）。
5. s5 加侧键边沿锁两条（`:1023-1030`）。
6. s11 c 段加交还回标称频点两条（`:1625-1641`）；s11 d 段整段新增子页闸门（`:1700-1721`）。
7. `negctl.sh`：补丁段加锚点失效闸门（exit 2 + 双行文案）；CTRL 1/19/21 按现行 doppler.c 重锚（19、21 现红成立）。
8. `tests/sim/README.md:37/44/50-51`：v5/0x162000、"46 个未定义符号"、"49 insertions" 三处老值按实测更新。

第二轮（m00404 的 A/B/C）追加：

9. s4 期望按 `last_freq` 去重语义重写，并加进 `all`（`sim_main.c:2031`）—— 最长端到端场景第一次进绿门。
10. s5 末尾加"RUN 短按 M 回就绪页芯片回表项标称频点"（`sim_main.c:1100`，CTRL 2 靠它变红）。
11. s9 加 CAL CRC 双向断言（`sim_main.c:1437-1452`）：坏 CRC 必须被拒（ppm 归 0）、好 CRC 必须被接受（ppm = 42，落在 `±DPH_PPM_MAX=76` 内）。这条路径以前零覆盖。
12. s6 删掉与 s10 重复的"侧键二重复投递只走一档"：eng-fw 的 s10 十连投（`sim_main.c:1591`）更强，两处写同一件事只会让红的时候分不清是哪份断言。SKIP 因此从 2 条降到 1 条（只剩 s9 的 ppm UI 缺口）。
13. `negctl.sh` 16 条全量重锚 + 5 条弃用留编号与理由；新增 `negctl_all.sh` 一键门（区分"场景红"与"静态守卫红"两类相反的退出码语义）。

修前修后：PASS 86 → 115 → **125**，FAIL 0，SKIP 2 → **1**；s4 从 5 红变 `OK (fail=0 skip=0)`。

## 10. 可修差量清单（第二轮后的现状）

> 原 A（s4 建模并进 all）、B（negctl 重锚）、C（Bug 2 断言）、D（侧键二无锁）、E（CTRL 1 语义）**已在第二轮做完**，见 §9.9-13。下面保留原文当历史，末尾 G/H/I 是**仍然没做**的。

A. **s4 重新建模并纳入 all**：`sim_main.c:631-840` 的期望改成去重语义（RX 事件 ≥100 条、首条允许 ±12 单位、TX 条数按换频次数而不是按秒数），并加进 `:1924-1947` 的 all 清单（放 s11 之前）。不修的话最长场景永远是"跑了但没人看"。
B. **negctl 剩余 15 条重锚**（2-9、11、12-14、16-18、20）：每条只换锚点、不改判定。已知现行候选：
   - CTRL 11（版面）：`doppler_layout.h:27` `{ 1, 0, 2, 126, 31, "ST $*s" },` → 把 x 拖回 10
   - CTRL 20：`old = "if (phase == DPH_PRE && !ext_ctrl && DPH_AosLeft() >= 0)"`
   - CTRL 16：`old = "if (c.crc != CRC_Calculate(&c, (uint16_t)offsetof(dph_cal_t, crc)))"`
   - CTRL 17/18：`"DPH_GuardVfo();\\nDPH_ToneApplyChip();\\n"`
   - 其余（2/3/4/5/6/7/8/9/12/13/14）需按 6.3 现行函数体逐条重写锚点（`DPH_PHASE_*`、`dph_tune_safe`、`dph_set_freq` 都已改名）
C. **补 Bug 2 断言**（`dph_tune_safe`）：s5 里按住 PTT 切相位，断言 EV_RX_FREQ 条数不变 —— 这是 6.3 的 5 条修复里唯一没被任何测试守住的。
D. **补侧键二无锁**：先在 s5 里把 `DPH_KeySide2(true)` 连发两次，看音环是否连跳；红了就说明真机长按也会连跳（`doppler.c:626-649` 缺 `side2_down` 边沿锁），需 lead 判是否要修固件。
E. **CTRL 1 语义重定义**：`last_freq` 去重已是 `dph_set_freq` 内联逻辑，"注释掉赋值"不可见；改成"删掉释放路径的 `last_freq = 0;`（`doppler.c:588/602/888/954`）"或直接改成守 `DOPPLER_SetExtControl(false)` 的重装频点。
F. **金样本方位角**：`table_v6.golden.bin` 的 az 全 0（HANDOFF:250-270 挂账），仿真读方位角的路径只验了 0；`mktable.py` 的 `make_samples` 已支持 `az_span`，建议造一份 az≠0 的样本再比。

G. **尾段钳位没有覆盖**（原 CTRL 4 因此弃用）：`dph_cur_off_hz()`（`doppler.c:277-279`）与 `dph_rx_freq_at()`（`doppler.c:290-292`）的"越过末样点钉在 LOS"在现表几何下不可达（项 0 = 120 点 × 5 s = 600 s、项 1 = 20 点 × 5 s = 100 s，`dur_s` 精确相等；Tick 与 StepKey 都把 elapsed 钳在 `total-1`）。要覆盖它，需要给 `mktable.py` 造一条 `pts*step_ms < dur_s*1000` 的条目（例如 30 点 / 5 s / `dur_s=600`），再在 s4 里跑到尾段断言"末条仍是 LOS 样点、且没有越界读 flash"。否则这条防线只在表被外部工具写坏时才起作用，而那种情况恰好是最需要它的时候。

H. **s1h / m0 仍不在绿门**：`all` 清单（`sim_main.c:2031`）现在 = s1,s2,s3,s4,s5,s6,s7,s8,s9,s10,s12,s11；s1h 与 m0 只有显式指定才跑。m0 是表镜像探针（最容易在 `mktable.py`/表头改动后先坏），建议加进 all 开头；s1h 若是 s1 的变体，重复度需要 lead 判是否保留。

I. **射频与 flash 时序缺口仍是硬缺口**（§8 两条）：RSSI 恒 -80、写擦立即完成。这两项不是"补断言"能解决的，要 lead 判是否给 sim_hw 做行为模型（可编程 RSSI 曲线 + 写延迟/BUSY/半写注入）。在那之前，S 表数字、弱信号保持、静噪抖动、掉电写坏表/校准这些分支在仿真里**永远不进**，报告里的"全绿"对它们不含任何信息。
