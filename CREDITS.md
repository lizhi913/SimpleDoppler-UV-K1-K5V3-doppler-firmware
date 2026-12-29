# 致谢与来源

> **给谁看**：想知道「这堆代码站着谁的肩膀上」的人，以及发布前要核许可的人。**解决什么**：上游是谁、许可是什么、本仓到底改了哪部分。
> **怎么用**：发布/转载/二次开发前读一遍；引用具体行为规则请回 [HANDOFF.md](HANDOFF.md)。

## 一、固件基座

- **F4HWN**（GitHub 用户 armel）——UV-K5 / K1 / K5V3 的 SSTV 固件，GPL 授权。
  上游：<https://github.com/armel/uv-k1-k5v3-firmware-custom>（本仓 `firmware/README.md:34` 等 17 处引用此地址）
- 两条线并存：
  - **6.3.0**：DOPPLER 页的起点，SSTV 版镜像 `artifacts/f4hwn.sstv.doppler.bin`（107,592 B）来自这条线。
  - **7.0.0 Fusion**：当前基座，多系统槽位/资源包/串口调试命令由它提供；`firmware/CMakePresets.json:106` 的 `VERSION_STRING_2 = "v7.0.0"`。
- DOPPLER 页只加不改基座的多系统、字库、按键框架；与 6.3 原版的差异见第四节。

## 二、汉化与字库

- **白头佬（F4HWN CN 汉化）**——中文字库与汉化包。本仓表区 `0x1BA000..0x1CA000` 依据汉化包公布的 flash 布局避让
  16×16 字库（0x180000）、8×8 字库（0x1C0000）与拼音检索表（0x1D0000）。
  `[待确认]` 这三个地址在本仓代码里没有引用（`firmware/App/app` 下 grep 0 命中），只能以汉化包发布说明为准；
  确认方法：翻汉化包源码/README，或在真机上从这三个地址读一段比对字模。

## 三、卫星数据

- **SatNOGS**——频率与发射机目录（`data/sat_freq.json` 的主要来源，当前 210 颗）。
- **AMSAT**——在役业余卫星名单，用于白名单 `data/amateur_allow.json`（**keep 227 / drop 0**，2026-11-28 实测；旧文档写 222 已过期）。
- **CelesTrak**——TLE 轨道根数。

## 四、本仓相对上游改了什么

2026-12-29 的 SimpleDoppler 4.0 新增跨频段补偿、时钟追踪、收发准入及状态恢复修复，并整理 PC 选星与后台预测流程；详见 [更新公告](docs/更新公告-V4.0.0.md)。下表中的 6.3 回贴差异和旧提交列表是历史基线记录，不能当作 4.0 的完整差异统计。


| 层 | 位置 | 内容 |
|---|---|---|
| 固件 DOPPLER 页 | `firmware/App/app/doppler.c`、`doppler.h` | 6.3 版回贴 + **6 条行为修复**：①手机交还 AOS（7101b2b）②TuneSafe 只看 `gCurrentFunction`（3b4a16e + d65903c）③`sub!=0` 武装（4f68f0e → 8d42f76）④侧键一重复回调（18375a7 + 75a6dd0）④b 侧键二边沿锁（2a49626，`doppler.c:633`）⑤退出不清 `ptt_down`（91479b1）。清单 `shared/devloop/evidence/fw-bugs-check.md:7-14` |
| 与 6.3 的代码差异 | 同上 | 忽略空白 **52 行**（40 增 12 删），命令见 HANDOFF 7.2 |
| 表格式 | `doppler.h:15/41/52` | 表区 `0x1BA000` / `DPH_VERSION 6` / 8 B 样点；PC 与 App 同版（`TableFormat.kt:37`） |
| 7.0 调试能力（上游提供、本仓使用） | `firmware/App/app/uart.c` | 抓屏 `0x0741`(:1153)、按键注入 `0x0742`(:1157)、多启动槽 `0x0720..0x0726`(:1163-1245)、自检 `0x076A`(:1917)、表命令 `0x0760..0x0764`(:1614-1678) |
| PC 工具 | `pctool/app`、`pctool/scripts`、`pctool/verify` | `doppler_core.py` 表读写、`doppler_tool.py` GUI、过境计算、排版器 `layout_editor.html`（31,521 B）、14 层回归 |
| 安卓 App | `app/`（独立子仓库） | Compose 界面，360×672 设计空间（`LayoutDoc.kt:26/37`），3 个 Tab（`AppRoot.kt:63`），写表/SSTV/地图/天图 |
| 文档 | `HANDOFF.md`、`AGENTS.md`、`README.md`、`DELETED.md`、`docs/UI-定案.md` | 交接、AI 进场须知、用户说明、删除台账、UI 历史定案 |

## 五、算法

- **SGP4/SDP4**——Vallado 等《Revisiting Spacetrack Report #3》(2006)；实现基于 python-sgp4。

## 六、参考实现（只读，未复制代码）

- **Look4Sat**（rt-bishop，GPL-3.0）——commit `a471379` / v4.4.9。读过它的过境搜索、AOS/LOS 判定与多普勒补偿组织方式；
  本项目未包含其任何一行 Kotlin 代码。原文档 `文档/外部参考-Look4Sat.md` 已不在树里（2026-11-28 find 0 命中），
  相关结论以 HANDOFF 为准。

## 七、工具

- **BK4819** 寄存器定义与驱动来自 F4HWN 基座。
- **androguard**——仅用于早期调研，产物未入库。

## 八、许可

本仓以 **GPL-3.0** 发布（见 [LICENSE](LICENSE)），衍生自 F4HWN 的 GPL 固件；再分发时保留上游版权声明与许可文本。
