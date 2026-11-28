# doppler.c 五条已知行为 bug —— 待验清单

分支 `exp/paste-63-doppler`，基线 `fc7d1e3`（我动手时 HEAD，非交接时写的 ce6daf5）。
本次只改 **firmware/App/app/doppler.c** 一个文件，`doppler.h` 零改动。

| # | HANDOFF:263-264 原文 | 本树对应位置 | commit |
|---|---|---|---|
| 1 | 手机交还后停在 AOS 偏移（`DOPPLER_SetExtControl` 末尾） | `DOPPLER_SetExtControl(false)` + `DOPPLER_ExtPush` 就地改写 `cur_entry` | `7101b2b` |
| 2 | `DPH_TuneSafe` 只看 `gCurrentFunction` | 本树没有 TuneSafe，相位切换一律直呼 `dph_set_freq` | `3b4a16e` |
| 3 | `sub != 0` 时武装倒计时被挂起 | tick 武装闸门的 `!cal_mode && !info_mode` | `4f68f0e` |
| 4 | 侧键一长按可能重复回调 | `DOPPLER_KeySide1` 无沿状态 | `18375a7` |
| 5 | `DPH_Enter()` 不清 `ptt_down` | 本树的 Enter = `DOPPLER_Start()` | `91479b1` |

## 沙箱内已做的自证（不是编译验证）

- `git diff --name-only fc7d1e3..HEAD` → 只有 `firmware/App/app/doppler.c`；`doppler.h` 改动 0。
- 花括号平衡 197/197；顶层定义与基线逐条 diff，**只多出 `static void dph_tune_safe(uint32_t)`**（static，不外泄符号）；新增变量 `static bool side1_down`。
- 逐个确认用到的外部标识符都已在本文件之前可见：`gCurrentFunction`/`FUNCTION_TRANSMIT`（`firmware/App/functions.h:26,37`，本文件 L19 已 include）、`GENERIC_Key_PTT`（`app/generic.h`）、`cal_digit_cnt`、`cal_mode`、`info_mode`、`dph_load_entry`、`dph_tune_safe`（定义在 L129，首次使用 L665 之后）。
- **没有编译**：沙箱禁 arm 工具链，本机也找不到 `gcc/clang/cc`。下面的行为全部待操作员 `cmake --fresh --preset Fusion && cmake --build --preset Fusion -j` 后真机确认。

频率单位约定（写脚本时别弄错）：`ExtPush` 的 rx10/tx10 是 **10 Hz 单位**，435.500 MHz = `43550000`；合法窗 `1800000..130000000`。

---

## 1. 手机交还后的频点（commit `7101b2b`）

**症状**：手机外部控制（proto 7）释放后回到 READY，屏幕是表项标称频率，实际接收机停在最后一颗样点的频点上（`DOPPLER_ExtPush` 把 rx10 直接写进了 `cur_entry.freq10`）。
**根因**：`DOPPLER_ExtPush` L987/L992 就地写 `cur_entry.freq10/up10`；`DOPPLER_SetExtControl(false)` 只翻 `phase`，不重装表项、不清 `elapsed_ms/last_freq`、不重调频点。
**改法**：交还分支里 `active && hdr_valid` 时 `dph_load_entry(cur_idx)` 从 flash 重装（按键选的 `cur_idx` 保留）、清 `elapsed_ms/step_ms_acc/post_idle_10ms/last_freq`、`dph_set_freq(cur_entry.freq10)`。

**真机复现**
1. 进多普勒页，选一颗表项记下标称下行频率 F0（抓屏 `dev_call{cmd:"screenshot"}` 或用 `0x0741` dump）。
2. 手机发 `ExtControl(true)` → `ExtPush(rx10=43550000, tx10=145900000)` → 再发 `ExtControl(false)`（或干脆停心跳 30 s 让它超时自动交还）。
3. 看 READY 页实际接收频率。

**改后应见**：接收机回到 F0（不是 435.500），`elapsed_ms` 归零（进度条从头、`DPH_PhaseGet` 回 READY），`ExtState() & 0x01 == 0`；再按 ▲▼ 换星频率正常跟随。
**失败回退点**：`git revert 7101b2b`。若只是"频点回了、进度条不对"，看 `elapsed_ms/step_ms_acc` 是否被后续 tick 重写（READY 不跑 RUN 分支，正常不会）。
**副作用提醒**：`dph_load_entry` 会把 `cur_tone10` 重设为表项 `ctcss10`——见"需操作员确认"第 3 条。

---

## 2. 发射中不写 PLL（commit `3b4a16e`）

**症状**：按住 PTT（含侧键一 SO-50、DTMF 窗口）跨相位——进预听、开跑、步进、进尾音、回就绪、待机页按 ▲▼ 换星——载波跟着被挪走。
**根因**：本树这些调频点全是光杆 `dph_set_freq`；7.0 的 `DPH_TuneSafe` 只看 `gCurrentFunction == FUNCTION_TRANSMIT`，而松手前/DTMF/侧键 SO-50 时机里该变量可能还没翻。
**改法**：新增 `static void dph_tune_safe(uint32_t)`，判据 `ptt_down || so50_tx || gCurrentFunction == FUNCTION_TRANSMIT` → 跳过 PLL；替换 9 处相位切换调频（`List` 见 diff）。发射/松手分支的 `dph_set_freq` 保留（松手必须真调）。

**真机复现**
1. READY 页按住 PTT（或按住侧键一）不放，同时按 ▼▲ 换星；听/测发射频率是否随新星变化。
2. RUN 中按住 PTT，等到 LOS 自动进 POST（尾音），听发射频率是否被拉到下行。

**改后应见**：按住期间发射频率保持不变；一松手立刻落到该相位的接收频点（READY→标称、PRE→样点 0、POST→最后样点）。第二条要盯 `phase` 变 POST 后**没有**换频、松手后才换。
**失败回退点**：`git revert 3b4a16e`。若"松手后频点错"，问题在松手分支（`phase` 与 `dph_rx_freq_at` 的对齐），不在 TuneSafe；先看 `phase == READY` 时是否落到 `cur_entry.freq10`。

---

## 3. 子页里武装倒计时被挂起（commit `4f68f0e`）

**症状**：长按 M 武装后进子页（KEY_9 校准 / KEY_0 INFO），AOS 到点不开跑；过站后 `auto_armed` 永久挂真（ExtState bit3 一直是 1）。
**根因**：tick 武装闸门是 `clock_set && !ext_ctrl && !cal_mode && !info_mode`，子页把整段倒计时跳过；且闸门只在 `left <= 0 && left >= -dur` 窗口内动手，窗口滑过去后 `auto_armed` 没有落地点。
**改法**：闸门去掉 `!cal_mode && !info_mode`；开跑那一刻关子页（`cal_mode=false; cal_digit_cnt=0; info_mode=false;`）；补 `left < -dur` 时 `auto_armed = false`。

**真机复现**
1. 选一颗 AOS 在 2~3 分钟后的表项，`DOPPLER_SetClock` 已对时。
2. 长按 M 武装（ExtState bit3 = 1），立刻按 KEY_9 进校准页并开始输数字。
3. 等过 AOS 时刻，再看 `ExtState()` 与屏幕。

**改后应见**：到点自动进 RUN（`ExtState & 0x02`），校准页被关掉、屏幕回跟踪页；武装位 bit3 落地。另测：把表项 AOS 设在过去超过 `dur_s` 再长按 M，`auto_armed` 必须在 1 拍内落回 0，不再永久武装。
**失败回退点**：`git revert 4f68f0e`。若"到点了但进 RUN 后频点不动"，是第 2 条 TuneSafe 在发射中跳过了 PLL，松手即恢复——不是这条的锅。

---

## 4. 侧键一长按重复回调（commit `18375a7`）

**症状**：侧键一按住不放时 `dph_handle_tx` 被反复调用（重复写亚音、重复 `GENERIC_Key_PTT(true)`），松手后偶发载波不收；页外抬起后重进页按一下无反应。
**根因**：`DOPPLER_KeySide1` 直接透传 `bKeyPressed`，无沿状态；`app.c:2693` 只挡了第一次自动重复（`bKeyPressed && bKeyHeld → goto Skip`）。
**改法**：文件级 `static bool side1_down` 边沿锁，只在 0→1/1→0 调 `dph_handle_tx`；KEY_EXIT 退页与 `DOPPLER_Start` 进页各清一次。

**真机复现**
1. RUN（或 PRE）页按住侧键一 3 s 不放，再松手。
2. 按住侧键一的同时按 EXIT 退页，重进页面再按一下。

**改后应见**：按住 3 s 只有一次起发、松手一次收尾（电流表/监视机看不到抖动）；重进页第一下就能起发（不会因为锁残留而哑掉）。
**失败回退点**：`git revert 18375a7`。若"按一下没反应"，检查是不是进页路径没走到 `DOPPLER_Start`（例如手机 `ExtPageSet(true)` 抢先建页），那就要在 `ExtPageSet` 里也清锁。

---

## 5. 进页不清 `ptt_down`（commit `91479b1`）

**症状**：上一趟按着 PTT/侧键一退页后重进，侧键一只换亚音不起载波；严重时一进页就是发射态。
**根因**：`DOPPLER_Start()`（= 7.0 `DPH_Enter`）清了一堆状态但没清 `ptt_down/so50_tx`；残留为真时释放分支的 `if (!ptt_down)`/`if (!so50_tx)` 守卫跳过 `GENERIC_Key_PTT(false)`，`dph_save_radio()` 还把半发射态 VFO 当操作员信道存下。
**改法**：`DOPPLER_Start` 在 `dph_save_radio()` **之前**：`ptt_down||so50_tx` 为真则清标志、清 `side1_down`、`GENERIC_Key_PTT(false)`。

**真机复现**
1. 进页 → 按住侧键一（或 PTT）→ 保持按住按 EXIT 退页 → 松开。
2. 重进多普勒页，按一下侧键一。

**改后应见**：重进后第一下就正常起发；进页瞬间无载波（电流表）；退页恢复的频点/功率是 RX 侧的值。
**失败回退点**：`git revert 91479b1`。若"进页仍有载波"，说明残留不是本页标志引起的（别处 `GENERIC_Key_PTT(true)` 没配对），继续查 `gCurrentFunction` 进页时是不是 `FUNCTION_TRANSMIT`。

---

## 回归清单（改完顺手过一遍，HANDOFF:248 的既有约定）

- READY/预听页 PTT 与侧键一必须拒发（双响），PRE/RUN/POST 必须能起发。
- 侧键一/侧键二不串发：按侧键一不应触发哑音环，按侧键二不应起载波。
- ▼ 前进、▲ 后退；进度钳 `[0, total-1]`，尾音页不回绕。
- 预听页与尾音页显示 TX 频率，READY 显示表项下行频率。
- 越界样点钉 `pts-1`。
- 退页恢复：频点/功率/发射亚音回到进页前。

## 需操作员确认（我没瞎改的部分）

1. **第 3 条的 `sub` 口径**：HANDOFF 写 `sub != 0`，那是 7.0 的变量（0=跟踪,1=时钟,2=校准,3=信息）。本树没有 `sub`，我按 `cal_mode`(KEY_9 校准) + `info_mode`(KEY_0) 映射。若你指的其实是「亚音/编码（`cur_tone10`）不为 0」，那是另一条完全不同的路径（`ExtSetTone`/`dph_handle_tx`），要重开一条。
2. **第 3 条附加的 `left < -dur → auto_armed = false`**：这条不在 HANDOFF 原文里，是我顺手堵的"永久武装"。若你希望过站后仍保留武装位（等下一趟同名卫星手动触发），说一声我撤掉这一段。
3. **第 1 条交还会重置 `cur_tone10`**：`dph_load_entry` 把亚音拉回表项 `ctcss10`。如果手机在控制期间用 `ExtSetTone` 设过亚音、且希望交还后保留，需要改成"重装频点但不覆盖 tone"。
4. **第 5 条没还原 `gTxVfo->freq_config_TX` 的 `CodeType/Code`**：7.0 的 `DPH_So50Release` 会还原操作员原亚音（可能是 DCS）。本树没有 `so50_own` 这一层，我只收了载波。要不要连亚音一起还原，需要你定。
5. **第 2 条只覆盖相位切换调频**：`DOPPLER_Start` L484 的进页调频与 `DOPPLER_ExtPush` L961 的手机推送调频没换（前者进页时按定义无载波，后者已有 `!ptt_down && !so50_tx` 守卫）。要不要统一成 `dph_tune_safe`，你定。
6. **编译与烧录**：沙箱无 arm 工具链，本机也无 `gcc/clang`，我一行都没编译过。真机验之前先 `cmake --fresh --preset Fusion && cmake --build --preset Fusion -j`，编红了把报错贴回来。
7. **双键同按**（HANDOFF:262 明确"决定不修"）没动。

## 一条命令行验证（可选，用镜像内建的 0x0742/0x0741）

进页后按 M 长按武装 → 按 KEY_9 进校准页 → 等 AOS → 抓屏对照三处：屏幕相位文案、`ExtState()` 的 bit1/bit3、以及进度条起点。按键注入用 `dev_call{cmd:"key", key:"KEY_MENU", hold_ms:1200}`，抓屏用 `dev_call{cmd:"screenshot"}`。
