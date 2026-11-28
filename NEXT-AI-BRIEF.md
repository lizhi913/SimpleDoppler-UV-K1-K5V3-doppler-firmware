# 交接：给下一个 AI

> 写于 2026-11-28 19:45，交接人＝本轮 lead。**读法**：第 0 节看状态，第 3 节看坑，第 5 节看挂账。
> 冲突时顺序不变：**实测 > 代码 > 文档 > 本文**。本文所有数字都是本次实测，没实测的标 `[待确认]`。

## 0 三十秒版

UV-K5 对讲机上的「多普勒」功能：卫星过境（AOS＝升起进入视野，LOS＝落下）时按卫星轨迹补偿频偏，把过境数据记录成「过境表」。仓库三端：**固件** `firmware/`（C，UV-K5）＋ **PC 工具** `pctool/`（Python + exe）＋ **手机 App** `app/`（Kotlin，独立子模块）。

现在的位置：逻辑回到 6.3 原版并补 6 个修复；三端表格式 v6；**本轮补上了坏表守卫、6.3 版面复原、仿真进度条、RUN 页重排，并第一次在真机上跑起来**（槽 2 跑的就是本轮构建）。闸门全绿，真机 RUN 页已验证，POST/DONE 还没抓。

## 1 现场

- 分支 `exp/paste-63-doppler`，HEAD `5a33bec`。**本轮改动全部未提交**（清单见第 4 节），别以为工作区是干净的。
- 最新全绿闸门 `shared/devloop/evidence/gate-2026-11-28_153657/`：rc=0；固件 bin 127,698 B（13 s）；仿真 checks=133 fail=0 skip=1；负控 FAIL 6 条；PC 14 层 OK=11 告警=2 跳过=1；App 205 用例 fail=0 skip=4、APK 18,625,050 B；跳过审计 6/6。
- **构建不可复现**：同一源码多次编译 md5 各不同（127,462 B 时是 `6fd3c898a7a66b894e908b0249885623`），版本只认 commit hash。
- FLASH/RAM 占用随版面变大而变，**以当轮 gate 输出为准**；127,462 B 时是 117,368 B / 97.13%、RAM 13,600 B / 83.01%。

### 真机状态（COM7，38400，8N1）

| 槽 | 内容 | 大小 | crc32 | 说明 |
|---|---|---|---|---|
| 0 | 操作员自己的 v7.0.0 主系统 "Fusion" | 120,832 B | 4151588916 | **永不动**。本地没有这个产物，crc 对不上本地任何 bin 是正常的，别当违规报 |
| 1 | v6.3.0 "SSTV6.3" | 107,592 B | 3173604418 | 等于 `artifacts/f4hwn.sstv.doppler.bin` |
| 2 | **本轮构建** v7.0.0 | 118,492 B | 3325672429 | 等于 `firmware/build/Fusion/f4hwn.fusion.image.bin`；资源区有效（`0x0750`→status=0、running=02、loaded=1、payload 9,158） |
| 3 | 空 | — | — | MB_ERR_MAGIC |

真机跑出来的两屏（帧证据 `shared/devloop/evidence/after_web_flash.png`、`run_page_real2.png`、`run_progress_now.png`）：

- READY：`ISS (ZARYA) 10:47 1/2 / RX 437.80000 0s / TX 145.99000 T67.0 / EL 75 BW 25K / SW 650s DUR 650s / M:RUN EXIT`
- RUN（按 MENU 进）：`RX 437.81006 648 / TX 145.97994 HIGH T67.0 / BW 25K / -80dB / EL 0 / 2333 km / +10060 Hz 1s / -6.9 km/s / 进度条 0%`，两帧之间 648→647、-80→-81dB，进度条按 y=47 画出来、没压字。

交接时设备状态：**RUN 还在跑（剩 ~647 s），我没按 EXIT**，谁接谁先看一眼屏再决定停不停。

## 2 本轮干了什么（都可复现）

1. **坏表守卫（缺口③）**：`doppler.h` 加 `DPH_PTS_MAX=7680`；`doppler.c` 加 `static bool dph_entry_valid()`（pts 0/越界、freq10==0、`data_off` 不在 `[DPH_BASE_ADDR+DPH_SAMPLE_OFF, DPH_REGION_END)`、span 越区 → 拒），`dph_load_entry` 改返回 bool，三处调用（重载表、上下键、手机交还）都判返回值。仿真 s13 三种坏表 8 断言；反控 `negctl.sh` ctrl 22 证明删掉守卫会红（fail=6）；PC 侧 `pctool/verify/verify_table_fit.py` 第 4b 段 15 条变异全被 `validate_table` 拒，样点内容改 1 B 仍放行。证据 `shared/devloop/evidence/bad-table-guard.md`。
2. **6.3 版面复原**：用 `.tmp/layout_6_3.json` 跑 `python pctool/scripts/gen_layout.py .tmp/layout_6_3.json 2026-11-28`，生成 79 项 / 9 页的 `firmware/App/app/doppler_layout.h`，同一次调用回写 `pctool/scripts/layout_editor.html` 的 defaultModel。7.0 原版面只有 74 项，RUN 页丢了进度条 `$P%`/dB/距离/TX 等项。
3. **仿真进度条是空的（真 bug）**：`firmware/tests/sim/src/sim_hw.c` 里 `UI_DrawLineBuffer`/`UI_DrawRectangleBuffer` 原来是两个空桩，而 `DPH_Progress`（`doppler.c:1108-1124`）全靠它们画 → 仿真帧里永远没有进度条。现在按 band 位写 `sim_pixel()`，两个函数真实现（Bresenham + 四条边）。
4. **RUN 页重排**：可用高度只有 **56 行**（`firmware/App/driver/st7565.h:25` `FRAME_LINES 7`，每 band 8 行），不是 64。新坐标：RX `$F` y=8、`$L` y=6、TX 行 y=16、`BW` y=23、dB y=24、EL y=29、距离 y=35、Hz/`*` y=35、km/s y=41、进度条 y=47、`$P%` y=47。真机已验证不压字。
5. **`write_assets.py`（新工具，未提交）**：串口写「资源区」（每槽 16 KiB，字库/菜单字模），因为 `dev_flash` 只覆盖槽镜像，而 `doppler.h` 里 `LCD_BLANK() (!FW_ASSETS_IsValid())` —— 只烧 image 就是黑屏。用法：

```
python pctool/scripts/write_assets.py --port COM7 --slot 2 --bin firmware/build/Fusion/f4hwn.fusion.assets.bin
python pctool/scripts/write_assets.py --port COM7 --slot 0xFF ...   # 0xFF = 当前运行槽
```

流程：0x0514 握手拿时间戳 → 0x0752 擦区 → 0x0754 按 128 B 写 payload 到 offset 32 → 最后写 32 B 包头到 offset 0 → 0x0756 校验（对运行槽会重载资源）。`--dry` 只解析包不上串口。

## 3 坑（血泪，别重走）

- **系统 TMP 必须是 Windows 路径**。`TMP=/c/Users/...` 会被解释成 `C:\\c\\Users\\...`，编译器直接 rc=1（证据 `.tmp/logs/tmp.us8y1vlUHv:9`）。用 `cygpath -w`。
- **`doppler_layout.h` 不许手改**。手改 y 值 → `verify_layout` 报「漂移 1」→ PC 层红（gate-2026-11-28_150949）。只能改 json 再跑生成器。
- **`dump_fb` 只能是 56 行**。`gFrameBuffer` 只有 7 个 band，写 64 行会越界读出乱码（图上那排小圆点就是）。已回退 `sim_main.c:909-910`。
- **进度条有固件夹取上限**：x≤39 / y≤49（`shared/devloop/evidence/gate-2026-11-28_153533/4-pcverify.log:66`），所以 bar 的 y 必须 ≤47。
- **串口帧要带混淆和 CRC**：`AB CD | len u16 LE | body XOR OBF | crc16(body) XOR OBF | DC BA`，CRC 只盖 body（`firmware/App/app/uart.c:286-330` 发、`:944-1045` 收，表在 `:1040` 前后）。不混淆 → 设备一个字节都不回（现象是 0x0514 超时）。我第一版就是用 `00 00 + id` 当 footer，全哑。
- **0x0750/0x0752 资源命令只有 7.0 固件才认**。当时机器跑的是别的槽 → 0x0720 回 78 B、0x0750 回 0 B。要写某槽资源，最好让 7.0 在跑，或先烧 image 再写。
- **`dev_flash` 回包字段不合 schema**（`value.max`、`value.current_slot must be an integer`）会抛错，但写入其实生效了 → 一律用 `dev_slotinfo(slot, crc=true)` 复核，别信异常。
- **合并包放不进一个槽**：`f4hwn.fusion.bin` 127,698 B > 槽容量 126,976 B（`mb_flash.h:49-50`，0x20000 减 0x1000）。image 和资源区必须分开写，这是设计，不是 bug。
- **crc 对不上别急着喊违规**：槽 0 是操作员自己写的 v7.0.0 主系统（120,832 B / 4151588916），本地没有对应产物。判断「谁烧进去的」先问他，别扣帽子。
- **READY 页有 1/2、2/2 两个子页**：`KEY_DOWN` 只切子页，`KEY_MENU` 才进 RUN。仿真脚本和文档里「DOWN=下一屏」的假设与真机不符，`[待确认]` 具体在 `firmware/tests/sim/src/sim_main.c` 哪几段要改。

## 4 未提交的改动（别丢，也别当成别人的）

- `firmware/App/app/doppler.h`、`firmware/App/app/doppler.c` — 坏表守卫
- `firmware/App/app/doppler_layout.h`（生成物，经 `.tmp/layout_6_3.json` + `pctool/scripts/gen_layout.py`）、`pctool/scripts/layout_editor.html`
- `firmware/tests/sim/src/sim_hw.c`（进度条真实现）、`firmware/tests/sim/src/sim_main.c`（s13 断言、dump_fb 回 56 行）
- `firmware/tests/sim/negctl.sh`（ctrl 22）、`pctool/verify/verify_table_fit.py`（4b 段）
- `pctool/scripts/write_assets.py`（新文件）
- 证据：`shared/devloop/evidence/bad-table-guard.md`、`ui-layout-run-reflow.md`、`*.png` 真机帧
- 未 commit、未 push（push 仍被 236,934,219 B 快照挡着，GH001，操作员说先不管；补丁目录 `.tmp/patches/`）

## 5 挂账

**能自己关**
- 文档/仿真里「`KEY_DOWN`＝翻屏」这条与真机不符，要改脚本 + 加一条按键派发断言（改前先跑反控）。
- PC 层 2 条告警：层3「`DPH_VERSION_MIN=5` 与当前 6 跨度内兼容要人工确认」；层5「3 条频点超出 UV-K5 接收范围 18–1300 MHz」（`data/sat_freq.json` 是红线，不能改）。
- `shared/tools/flash_gate.sh` 文档提到但不存在。
- `table_v6.golden.bin` 的方位角全 0（真实文件在 `app/app/src/test/resources/table_v6.golden.bin`，5,368 B，不是文档写的 `table_v6_az.golden.bin`）。
- `write_assets.py` 没进闸门、没接进 `shared/tools/`，也没写进 `shared/devloop/README.md`。

**要操作员拍板/动手**
- 真机剩余：POST-LISTEN→DONE 两屏没抓；AOS 前后进度条真涨没看到；`0x0741` 抓屏已通（本轮一直在用），但 `$C` 倒计时、`$K` 上电时长、侧键二 3 秒只换一档还没验。
- 步进要不要补 `ST` 前缀；`DPH_VERSION_MIN` 要不要 5→6。
- 切槽永远他手动，别代劳。

## 6 剩下的六类缺口（上一轮判定，本轮关掉第 3 类的一半）

1. 芯片/射频真实行为（PTT 调频时序、静噪抖、BK4819 寄存器、发射改频杂散）—— 仿真永远绿，只能真机。**没动。**
2. 数据正确性（频率表来源、TLE 过期、时区、AOS/LOS 误差）—— 没动。
3. 畸形输入防御：**固件侧本轮补上**（`dph_entry_valid`），PC 侧 `validate_table` 判据齐全并补了 15 条变异测试，App 侧已有；剩下的是「跨版本兼容」与「表写坏后的恢复路径」。
4. 资源余量（栈水位、最坏路径内存峰值、低电压写 flash）—— 没动，FLASH 已 97%。
5. 工程化（构建可复现、CI、自动回滚、image/assets 配对只靠文档约束）—— `write_assets.py` 算半步，其余没动。
6. 兼容矩阵（6.3/7.0 设备 × v5/v6 表 × PC/App）—— 只验了「新对新」。

建议顺序不变：4 → 2 → 1/5；3 继续收尾（跨版本）。

## 7 纪律

- **别套汇报格式**。操作员明确不要「做完了啥/有没有问题/你要做啥」这种三行八股，已经被他从 AGENTS.md 删掉。直接讲结果、贴数字和路径，有问题直说是红还是黄。
- 实测 > 代码 > 文档 > 口头交接。推翻结论要带证据，并同步改文档。
- 不扫盘、不整文件读（单次 ≤150 行，带 `offset`+`limit`）；先 `repomap`/`grep` 定位再精读。
- 新增守卫必须附「删掉它就报红」的反控记录。
- 槽 0 = 操作员的主系统，永久不烧不擦；运行中的槽不烧；切槽他手动。image 与 assets 必须成对。
- 固件编译：`cmd.exe /c build_fw.bat`（Arm GNU 14.2.1 在 PlatformIO 包目录，不在 PATH 也能编）。
- 装机别用裸 `adb install`，用 `python app/tools/deploy.py`。

## 8 文档地图

| 文档 | 看什么 |
|---|---|
| `HANDOFF.md` | 唯一真源：项目地图、命令、角色分工、烧录闸门 |
| `AGENTS.md` | AI 进场须知：必读顺序、红线、三条已被推翻的假前提 |
| `shared/devloop/README.md` | 想跑哪条命令、看什么算通过 |
| `shared/devloop/evidence/*.md` | 各轮审计单、反控记录、真机帧说明 |
| `pctool/app/多普勒使用说明.md` | PC 工具用户手册 |
| `UI-定案.md` | 历史定案（含过期结论，现状以 HANDOFF 为准） |

## 9 命令清单

- 全检：`bash gate.sh`（`TMP` 用 Windows 路径！绿=能信，黄=有跳过，红=有失败）
- 只跑仿真：`bash firmware/tests/sim/build.sh all`；看报告 `run_sim.bat`；手动按 `run_emu.bat`
- 反控：`bash firmware/tests/sim/negctl_all.sh`
- 编固件：`cmd.exe /c build_fw.bat` → `firmware/build/Fusion/f4hwn.fusion.bin`
- PC 校验：`bash pctool/verify/verify_all.sh --fast`
- App：`cd app && ./verify.sh`
- 重排版面：改 `.tmp/layout_6_3.json` → `python pctool/scripts/gen_layout.py .tmp/layout_6_3.json 2026-11-28`
- 补字库：`python pctool/scripts/write_assets.py --port COM7 --slot 2 --bin firmware/build/Fusion/f4hwn.fusion.assets.bin`
- 抓真机屏：`dev_call screenshot`（走 `0x0741`，903 B，128×56）
