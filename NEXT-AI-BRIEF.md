# 交接：给下一个 AI

> 写于 2026-11-28 13:21，交接人＝上一轮 lead。**读法**：先读第 0 节，再按第 5、6 节决定干什么。
> 本文是**交接件**，不是项目文档；项目文档见第 8 节。两者冲突时，实测 > 代码 > 文档 > 本文。

## 0 三十秒版

UV-K5 对讲机上的「多普勒」功能：卫星过境（AOS＝卫星升起进入视野；LOS＝落下）时跟踪补偿频偏并记录过境数据。
仓库三端：**固件**（`firmware/`，C，UV-K5）＋ **PC 工具**（`pctool/`，Python+打包 exe）＋ **手机 App**（`app/`，Kotlin 子模块）。
当前状态：多普勒功能已回到 6.3 原版逻辑并补 6 个修复；三端表格式升到 v6；有仿真电台、实时窗口、一键总闸门；闸门实测全绿。**未做真机验证**（等操作员烧机）。

## 1 项目是什么

- 硬件：UV-K5 手持电台，128×56 单色屏，STM32F 系列，BK4819 射频芯片。
- 本仓做的事：把上游 f4hwn 融合固件（v7.0 基线）里的「多普勒」子功能重做成 f4hwn 6.3 时代的成熟逻辑，并让 PC 工具与手机 App 能读写同一个「过境表」。
- 过境表（line table）住在 flash 固定区：基址 `0x001BA000`，样点区偏移 `+0x1000`（即 `0x1BB000`），容量 64 KiB。v5 表用 6 B 样点，v6 用 8 B 样点，v6 多出的 2 B 是方位角（uart 上只读 u16，不做归一）。
- 串口协议：`uart.c` 里 0x0760/0x0762/0x0764/0x076A 是表族命令；0x0741 抓屏、0x0742 注入按键、0x0720–0x0726 多启动槽位是 7.0 独有能力（**不能丢**）。

## 2 现在的事实状态

- 分支 `exp/paste-63-doppler`，HEAD `c90029e`（文档体检已提交；工作区可能只剩 `shared/devloop/evidence/` 下的运行日志与截图，属生成物）。
- 闸门 `bash gate.sh` 实测 `RC=0` 全绿，最新产物 `shared/devloop/evidence/gate-2026-11-28_133229/`，`summary.tsv` 末行就是整轮退出码（`0  整轮退出码  通过  rc=0`）。数字：固件编译 rc=0 / bin 127,462 B；仿真 125 检查 fail=0 skip=1；负控被抓 6 条；PC 14 层 OK=11 告警=2 跳过=1；App 205 用例 fail=0 skip=4、APK 18,625,050 B；已知跳过 6 条全部对上证据。
- 文档体检（2026-11-28）：根目录六份、`shared/` 十份、`pctool/app` 三份中文手册已逐条按证据重写并提交；三条历史错误结论（沙箱不能编 / doppler.c 差 2,526 行 / negctl 写死 6.3）在各文档里只以「已推翻」形式出现。
- 修掉的真 bug：`pctool/app/refresh_tle.py --check` 之前必崩（缓存坏行喂给 `period_min()` 抛 `ValueError`，traceback 落 `:130`），现返回 0；`--only`/`--skip` 也认空格形式。守卫 `pctool/verify/verify_tle_check.py`（含反控记录）。
- 固件产物 `firmware/build/Fusion/f4hwn.fusion.bin` 127,462 B；FLASH 117,368 B（97.13%）、RAM 13,600 B（83.01%）。
- **构建不可复现**：同一份源码两次编译 md5 不同（`9e01e6d1…` 与 `3fd72a76…`，字节数相同）。别拿 md5 当版本号，用 commit hash。
- push 被挡：`archive/snapshot-2026-11-12/多普勒-快照.tar.gz` 236,934,219 B 超 GitHub 100 MB 上限（GH001）。操作员说 GitHub 先不管；补丁在 `.tmp/patches/0001..0011`（88 K）。

## 3 这一轮干了什么（时间顺序）

1. **v6 表格式三端升级**：固件权威在 `firmware/App/app/doppler.h`（`DPH_VERSION=6`、`DPH_PT_SIZE_V6=8`、`DPH_BASE_ADDR=0x001BA000`，样点 `struct "<hBHbH"`＝偏移Hz/仰角/斜距km/径向速度0.1/方位角）；PC 改 `pctool/app/doppler_core.py`；App 改 `app/app/src/main/java/com/f4hwn/doppler2/protocol/TableFormat.kt`（`VERSION=6`、`PT=8`、`BASE=0x001BA000`，`ptSizeOf(ver)`/`baseOf(ver)` 兼容 v5 只读）。
2. **6.3 多普勒逻辑回贴**：整份 `archive/firmware-6.3.0/App/app/doppler.c` 覆盖到 `firmware/App/app/doppler.c`，补缺符号 `RADIO_ClampDbm`（`firmware/App/radio.h:25` 常量 −139/−53，`radio.c:50` 实现）。注意：7.0 与 6.3 的 doppler.c 去空白只差 52 行，真差异 7 组（音频通道用 `BK4819_SetAF(BK4819_AF_FM)`、退出直进 DONE、10 ms 周期静噪、`$C` 倒计时、`$K` 上电时长、`$D` 钳位、三角标版面定位）。
3. **6 个 bug 修复**（都在 `firmware/App/app/doppler.c`）：①交还控制权回表项标称频点 ②调频只在非发射时（`dph_tune_safe`，判据 `ptt_down || so50_tx || gCurrentFunction == FUNCTION_TRANSMIT`）③分页/子页开着到点也开跑 ④侧键一边沿锁 ④b 侧键二边沿锁（`side2_down`，进页/退页清锁）⑤进页先收 PTT/载波再存原值。
4. **仿真电台补全**：`firmware/tests/sim/`，把固件真源码编进主机程序（`sim_hw.c` 顶替硬件），125 项断言覆盖进页/预听/PTT/回位/接管/武装/AOS/到点开跑/退页/表读写/版面守卫/按键派发顺序/CTCSS。给出六张截图 `out/shots/01-ready…06-table.png` 与 `shared/devloop/evidence/sim-report.html`（自包含，可双击看）。字体是把 `firmware/App/font.c`+`font_alt.c` 原样编进仿真，字形可信。
5. **实时窗口**：`run_emu.bat` 起 Win32 窗口（128×56 放大 6 倍），键盘就是电台按键；控制口 `127.0.0.1:8720` 文本协议：`KEY <UP|DOWN|MENU|EXIT|PTT|SIDE1|SIDE2> <hold_ms>`、`PRESS/RELEASE <name>`、`STATE`（回 JSON：phase/page/armed/freq_hz/chip_freq10/ptt_down/table_ok...）、`DUMP [label]`、`CLOCK <days> <local_sec>`、`WAIT <ms>`、`QUIT`。长按判定 500 ms。
6. **假绿清算 + 总闸门**：负控脚本原本 21 条阳性对照里有 16 条锚点随回贴失效（在空转）；`verify_three_way.py` 找不到源码只 note 一句仍 exit 0；`verify_table_live.py` 版本判据还是 v5；App 的 `verify.sh` 四处能假通过。全修，并立规矩：**新增守卫必须附「去掉它就报红」的反控记录**。总闸门 `gate.sh`/`gate.bat` 五步一张表（固件→仿真→负控→PC→App）+ 第六步「已知跳过审计」，白名单 `KNOWN_SKIPS`（`id|原因|证据文件|ERE|期望条数`）；跳过≠通过，白名单 0 命中判 STALE 红。
7. **文档体检**：`HANDOFF.md` 28 处对齐（`1cabfcc`），逐条依据在 `shared/devloop/evidence/handoff-diff.md`；另有三份文档正在被三个子代理改写（见第 10 节）。

## 4 关键坐标（省你搜索）

- 固件表格式与常量：`firmware/App/app/doppler.h`。
- 固件多普勒逻辑：`firmware/App/app/doppler.c`（约 1250 行；`dph_load_entry`/`dph_save_entry` 读写，`DPH_TuneSafe` 在 `doppler.c:129`，侧键锁 `doppler.c:55`）。
- 串口命令族：`firmware/App/app/uart.c`。
- PC：`pctool/app/doppler_core.py`（`DPH_VERSION=6`、`DPH_PT=8`、`DPH_PT_V5=6`、`validate_table`）、`pctool/app/doppler_tool.py`（CLI/GUI）。
- App：`TableFormat.kt`（`normAz` 取模归一）、`TableParser.kt`（按 ver 分派样点宽度与基址）、`TableBuilder.kt`、`PassCalc.kt`。
- 仿真：`firmware/tests/sim/src/sim_main.c`（断言所在）、`sim_hw.c`（硬件桩）、`sim_gui.c`（窗口）、`negctl.sh`（反控）、`build.sh`（`all` 是绿门）。
- 闸门与证据：`gate.sh`、`shared/devloop/README.md`、`shared/devloop/evidence/`。

## 5 挂账（按能否自己解决分类）

**自己能关的**
- PC 层 2 条告警（层3 布局、层5 数据）未清零；层9 需真机。
- `shared/tools/flash_gate.sh` 文档提到但实测不存在（要么补，要么删文档）。
- `table_v6_az.golden.bin` 未重生成（现有金样本 az 全 0，方位角覆盖不全）。
- `sat_freq.json` 到底 210 条还是旧文写的 110 条，未核。
- 仿真跳过 1 条：s9 ppm 校准页（7.0 无该入口），白名单已登记。

**要操作员拍板/动手的**
- 真机六项验证（等烧机）：开表能跑 / 追踪页频率跟着动 / `$C` 是倒计时 / `$K` 是上电时长 / 退页回原值 / 追踪页按住侧键二 3 秒只换一档。
- `0x0741` 抓屏（903 B）只有 `uart.c` 注释，从未真机跑通过。
- 回贴分支的真机四项（进页/追踪/显示/退出恢复）同样未验。
- push 路线（剥 100 MB 以上 blob / 补丁人工落 / 换远端）。

## 6 还差什么（上一轮 lead 的判断，供你接活）

1. **芯片与射频真实行为**：PTT 瞬间调频时序、弱信号静噪抖、BK4819 寄存器是否生效、发射时改频是否出杂散。仿真永远绿。
2. **数据正确性**：卫星频率表来源、TLE 过期行为、时区/闰秒/夏令时、AOS/LOS 计算误差。代码对不等于数字对。
3. **畸形输入防御**：表截断/改 1 bit/版本乱写/`data_off` 越界/方位角 65535。App 已有三条「改 1 bit 必须拒绝」，**PC 与固件端没有同等强度**。
4. **资源余量**：FLASH 97.1%、RAM 83.0%；无栈水位、无最坏路径内存峰值、无低电压 flash 写失败行为。
5. **工程化**：构建不可复现（已实测）、无 CI、无自动回滚、固件与资源包必须成对只靠文档约束。
6. **兼容矩阵**：6.3 设备 / 7.0 设备 / v5 表 / v6 表 / PC / App 四向互操作，只验了「新对新」。

建议顺序：3 → 4 → 2 → 1/5。理由：3、4 在沙箱内可完成且直接防死机；2 要查资料并需操作员确认口径；1、5 依赖真机与远端。

## 7 工作纪律（抄自本仓 AGENTS.md / HANDOFF 5 节，别违反）

- **三行汇报**：做完了啥 / 有没有问题 / 你要做啥。说人话：中文、短句、术语首次出现给解释。
- **实测 > 代码 > 文档 > 上一轮口头交接**。推翻结论要附证据并同步改文档。
- 不扫仓库、不整文件读（单次 ≤150 行带 `offset`+`limit`）；先 repomap/grep 定位再精读。
- 测试能红才算测试：新增守卫必须能演示「删掉守卫必红」。
- 槽 0 是主系统，永久不烧不擦；正在运行的槽也不烧；切槽由操作员手动。image 与 assets 必须成对烧（只烧 image 黑屏）。
- 固件编译：`cmd.exe /c build_fw.bat`（Arm GNU 14.2.1 在 PlatformIO 包目录，不在 PATH 也能编）；系统 `%TEMP%` 写不进是最大的坑，把 TMP 指到 `.tmp/logs`。
- 装机别用裸 `adb install`（vivo 会卡确认页），用 `python app/tools/deploy.py`。

## 8 文档地图

| 文档 | 看什么 |
|---|---|
| `HANDOFF.md` | 唯一真源：项目地图、命令、角色分工、烧录闸门、状态 |
| `AGENTS.md` | AI 进场须知：必读顺序、红线、三条已被推翻的假前提 |
| `README.md` | 给人看的总览：三端入口、怎么装、常见故障 |
| `shared/devloop/README.md` | 想跑哪条命令、看什么算通过 |
| `shared/devloop/evidence/*.md` | 各轮审计单（仿真、固件 bug、App 测试、HANDOFF 差异） |
| `pctool/app/多普勒使用说明.md` | PC 工具用户手册 |
| `UI-定案.md` | 历史定案（含过期结论，现状以 HANDOFF 为准） |

## 9 命令清单

- 全检：`bash gate.sh`（Windows 双击 `gate.bat`）。绿=能信，黄=有跳过，红=有失败。
- 只跑仿真：`bash firmware/tests/sim/build.sh all`；看报告：`run_sim.bat`；自己按：`run_emu.bat`。
- 反控（证明测试会红）：`bash firmware/tests/sim/negctl_all.sh`。
- 编固件：`cmd.exe /c build_fw.bat` → `firmware/build/Fusion/f4hwn.fusion.bin`。
- PC 校验：`bash pctool/verify/verify_all.sh --fast`。
- App：`cd app && ./verify.sh`（或 `./build.bat assembleDebug`）。

## 10 交接时现场状态（重要）

- 三路文档体检（根目录六份 / `shared` 十份 / `pctool/app` 三份手册）已全部提交：`1cabfcc`、`07baac3`、`c01258c`、`d94578a`、`c90029e`。**现在可以直接交接**。
- 工作区可能残留 `shared/devloop/evidence/` 下的 `gate-*` 目录、`*.log`、截图与 `sim-report.html`（闸门与仿真的生成物），保留作证据即可，不必提交也不必修。
- 接手的第一个动作：`git status --porcelain` + `git log --oneline -5`，确认 HEAD 是否又有人动过；**别直接 `git checkout .`**。
- 角色分工建议沿用：主 agent 只派活与裁决，子代理分头改（eng-fw 固件、eng-pc PC 工具、eng-app App、eng-sim 仿真、eng-doc 文档）。派子代理时在任务书写明思考档位，机械活给 low，禁止 max（AGENTS.md 第 7 节）。
