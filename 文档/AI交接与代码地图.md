# SimpleDoppler v7.0.0 移植交接与精准定位地图

> 目标：让下一任 AI **不扫全仓**，直接按功能查表定位到「文件 + 行号/函数」，并在子代理派单时避开高 token 雷区。

---

## 一、三端核心功能定位表（改哪里直接查这里）

### 1. 固件端（`../fw-v7`，纯 ASCII 路径，F4HWN v7.0.0 Fusion 基座）

| 功能模块 | 文件路径 | 关键符号 / 行号 |
| --- | --- | --- |
| Flash 地址与表格式常量 | `App/app/doppler.h` | `DPH_TABLE_BASE` (`0x1BA000`), `DPH_CAL_ADDR` (`0x1B9000`), `DPH_SAMPLE_OFF` (`0x1000`), `dph_phase_t` |
| 多普勒状态机 / 频合 / PTT 闸门 | `App/app/doppler.c` | `DOPPLER_Start`, `DPH_Enter`, `DPH_PttEvent`, `DPH_TxApply`, `DPH_StepKey`, `DPH_CycleTone`, `DPH_Progress` |
| UI 渲染与 SetFnt 字体族适配 | `App/app/doppler.c` | `DPH_DrawPage` (`font 0/1/2/3/4`), `UI_DisplayDoppler` |
| 9 个页面坐标表（生成物，勿手改） | `App/app/doppler_layout.h` | `dph_layout[]`（由 `PC工具/多普勒工具/gen_layout.py` 生成） |
| 按键派发（短按/长按/PTT/侧键） | `App/app/app.c` | 搜 `DISPLAY_DOPPLER`（`ProcessKeysFunctions`, PTT 抬起, Side1/Side2） |
| 串口协议 `0x0760..0x0779` | `App/app/uart.c` | `UART_HandleCommand` (~L1443-1790), `SendReply` / `SendReply_VCP` (CRC 在 Obfuscation 前) |
| 编译开关与源码清单 | `App/CMakeLists.txt` | `ENABLE_FEAT_F4HWN_DOPPLER ON`, `app/doppler.c` |
| 字体与小字/频率绘制接口 | `App/font.h`, `App/ui/helper.h` | `FontBigDigits_t`, `UI_PrintStringSmallNormal/Bold`, `UI_DisplayFrequency` |

### 2. PC 工具端（`多普勒/PC工具/多普勒工具/`）

| 功能模块 | 文件路径 | 关键符号 / 说明 |
| --- | --- | --- |
| 表打包、Flash 分区守卫 | `doppler_core.py` | `TABLE_BASE = 0x1BA000`, `guard()`（防越界到 `0x1CA000` FW_ASSETS） |
| 串口读写与校验 | `probe_fw.py`, `verify_crc.py`, `verify_table_live.py`, `verify_three_way.py` | `0x1BA000` / `0x1B9000` 地址同步 |
| 布局生成与一致性校验 | `gen_layout.py`, `verify_layout.py`, `layout_editor.html` | 33/33 布局项与 `doppler_layout.h` 对齐 |
| 分区容量回归 | `verify_table_fit.py` | `FW_ASSET_REGION_BASE = 0x1CA000`, `SONIC_REGION_BASE = 0x1DE000` |
| 14 层离线回归入口 | `verify_all.sh --fast` | 含 i18n、CRC、layout、search、queue_refresh、table_fit |

### 3. 安卓 App 端（`../doppler-ng`，纯 ASCII 路径）

| 功能模块 | 文件路径 | 关键符号 / 说明 |
| --- | --- | --- |
| 表格式与 Flash 地址 | `app/src/main/java/.../TableFormat.kt` | L52-54（`0x1BA000` / `0x1B9000`） |
| UI 文案中的地址说明 | `res/values/strings_u.xml`, `res/values-en/strings_u.xml` | `0x1BA000` |
| 单元测试与回归 | `verify.sh` | 174/174 全绿；`DemoLinkTest.kt` 需 `ZhTxtStub.install()` |

### 4. 仿真与守卫（`多普勒/tests/sim/`）

| 功能模块 | 文件路径 | 关键符号 / 说明 |
| --- | --- | --- |
| 仿真构建与静态守卫 | `build.sh` | `FW="../fw-v7" bash tests/sim/build.sh all` |
| 76 条行为断言（s1..s9） | `src/sim_main.c` | `count_pixels` 前需先 `UI_DisplayDoppler()` |
| 芯片/UI 桩函数 | `src/sim_hw.c`, `include/sim.h` | `UI_PrintStringSmallBold`, `UI_DisplayFrequency` 等 |

---

## 二、过度消耗 Tokens 的雷区与避坑经验

1. **禁止中文路径编固件**：`arm-none-eabi-objdump` 在含中文的路径（如 `固件源码/`）下会直接在 `check_mb_ramfunc.cmake` 报错。v7 固件必须放在纯 ASCII 路径（如 `../fw-v7`），安卓仓同理（`../doppler-ng`）。
2. **禁止子代理全仓乱扫**：派发子代理前，主线必须用 `grep` / `repomap` 先锁定**精确文件路径 + 行号范围**，直接写进 Prompt。无坐标的宽泛任务会让子代理反复 `glob`/`grep`，单次烧掉数百万 tokens。
3. **复用老子代理，别重复开新坑**：同一模块（如 `v7-fix-build` 管编译、`v7-sim-fix` 管仿真、`android-addr-sync` 管安卓）用 `send_message` 复用，上下文已有积累，无需重新读文件。
4. **卡死立即止损**：子代理在同一报错打转超过 3 步或长时间无响应，立即 `interrupt_agent` 终止，拆小后重派。
5. **批量合并调用**：主线排查统一用 `run_code` + `Promise.all` 并发读/查，避免一轮只做一件事。
6. **及时压缩上下文**：每完成一个阶段（如“三端地址对齐”、“sim 收敛”），立即调用 `compress` 折叠已消费的中间输出，保持主线轻量与高缓存命中率。
