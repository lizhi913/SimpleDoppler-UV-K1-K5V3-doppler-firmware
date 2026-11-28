# doppler.c 五条已知行为 bug —— 待验清单

> **给谁看**：要复核「五条 doppler.c 行为 bug 修没修」的人。**解决什么**：每条 bug 的修法、commit、判据，以及哪些已经能自证、哪些还要真机。**怎么用**：结论摘要看现状，表 1 查 commit，§7 只留需要操作员拍口径的。

## 结论摘要（2026-11-28 13:28 复核）

- **五条 bug 的修法全部有 commit**：①`7101b2b` ②`3b4a16e`+`d65903c` ③`4f68f0e`→`fea7823`(revert)→`8d42f76`(reapply) ④`18375a7`+`75a6dd0` ④b`2a49626` ⑤`91479b1`；`git log -1 --format=%s <hash>` 逐个命中（12 个 hash 全部存在，含测试提交 `08d3e87`/`59276d6`）。
- **编译自证已成立**（推翻原文第 0 节与 §7 第 4 条）：`cmd.exe /c build_fw.bat` rc=0、15 s、`firmware/build/Fusion/f4hwn.fusion.bin` 127,462 B，与 gate 快照一致。
- **后续提交没动过这两个文件**：`git diff --stat 2a49626..HEAD -- firmware/App/app/doppler.c firmware/App/app/doppler.h` 为空，所以本清单结论不受之后的 `08d3e87`（仿真）/`59276d6`（桩）/`c9da0da`（gate.sh）/`2c6c0d4`（本文档同步）影响。
- **仍未验的是真机行为**：射频、交还、侧键物理沿、DTMF 尾音；要真机 + `dev_call` 抓屏（§8）。
- **需要操作员拍口径的只剩一条**：交还时要不要保留手机设过的亚音（§7 第 2 条，涉及 `dph_load_entry`，原文标 `firmware/App/app/doppler.c:194`）。

---

## 过程记录（2026-11-28 审计当天原文，行号对应本文件当前内容）

分支 `exp/paste-63-doppler`，基线 `fc7d1e3`（我动手时的 HEAD，不是交接写的 ce6daf5），当前 HEAD `2a49626`。
**本轮只碰三个文件**：`firmware/App/app/doppler.c`、`firmware/tests/sim/src/sim_main.c`（只加 s10 一条断言）与本文件；`doppler.h` 零改动。
（`git diff --name-only fc7d1e3..HEAD` 里的 `HANDOFF.md`、`build_fw.bat` 来自 `ad71777 chore(build)`，不是我改的。）

| # | HANDOFF:261-262 原文 | 本树对应位置 | commit | 状态 |
|---|---|---|---|---|
| 1 | 手机交还后停在 AOS 偏移 | `DOPPLER_SetExtControl(false)` + `DOPPLER_ExtPush` 就地改写 `cur_entry` | `7101b2b` | 已改，待真机 |
| 2 | `DPH_TuneSafe` 只看 `gCurrentFunction` | 本树没有 TuneSafe，调频点一律裸 `dph_set_freq` | `3b4a16e` + `d65903c` | 已改（全站覆盖），待真机 |
| 3 | `sub != 0` 时武装倒计时被挂起 | tick 武装闸门 L875 的 `!cal_mode && !info_mode` | `4f68f0e` → `fea7823` revert → `8d42f76` **Reapply** | 已改（lead 拍板后贴回），待真机 |
| 4 | 侧键一长按重复回调 | `DOPPLER_KeySide1` 无沿状态 | `18375a7` + `75a6dd0` | 已改，待真机 |
| 4b | 侧键二长按重复回调（本轮新发现，非 HANDOFF 原列） | `DOPPLER_KeySide2` 无沿状态，音环每次投递走一档 | `2a49626` | 已改，仿真已验 |
| 5 | `DPH_Enter()` 不清 `ptt_down` | 本树的 Enter = `DOPPLER_Start()` | `91479b1` | 已改，待真机 |

## 0. 当时在沙箱内做的自证（当时没编译；编译能力已在 2026-11-28 实测成立）

- `doppler.h` 改动 0 行，花括号平衡（`2a49626` 时点重数：**197/197**）。
- 新增符号只有三个，**都是 static**，不外泄：`firmware/App/app/doppler.c:131 static void dph_tune_safe(uint32_t freq10)`、`:53 static bool side1_down`、`:55 static bool side2_down`。`doppler.h` 的 29 个声明逐个都有定义（含 `DOPPLER_Start/KeySide1/KeySide2/SetExtControl/ExtPush/ExtSetTone/SetClock/...`）。
- 仿真侧只动一处：`firmware/tests/sim/src/sim_main.c` 的 `scenario_s10` 内加一条断言（+24 行），没有改任何被断言的逻辑。
- 用到的外部标识符此前已可见：`gCurrentFunction`/`FUNCTION_TRANSMIT`（`firmware/App/functions.h:26`、`:37`，本文件 L19 已 include `functions.h`）、`GENERIC_Key_PTT`（`app/generic.h`）、`PY25Q16_ReadBuffer`/`BK4819_*` 沿用原文件既有调用。
- ~~arm 固件一行都没编译~~ **这条已被推翻**：本机有 arm 工具链，`cmd.exe /c build_fw.bat` 实测 rc=0、15 s 出 `firmware/build/Fusion/f4hwn.fusion.bin` 127,462 B。工具链 Arm GNU 14.2.1 在 `%USERPROFILE%\.platformio\packages\toolchain-gccarmnoneeabi\bin`，查找顺序见 `build_fw.bat`。编译通过只说明不炸，下面每条行为仍要真机确认。
- **PC 侧仿真跑过**（不是 arm 固件）：`bash firmware/tests/sim/build.sh all` → `RESULT: OK  (fail=0 skip=1)`，EXIT=0；s10 新断言实测 `# 连投十次：1413 → 0，后九次里又动了 0 次`。
- **负控也跑了**：把守卫临时改成 `if (0 && bKeyPressed == side2_down)`（等价于改前无沿锁），同一套 sim → `RESULT: FAIL (fail=1)`、`# 连投十次：1413 → 0，后九次里又动了 7 次`、`[ FAIL ] 连投十次的其余九次不再改音`；改回后重跑恢复 `RESULT: OK`。这条断言确实咬得住。

频率单位：`ExtPush` 的 rx10/tx10 是 **10 Hz 单位**，435.500 MHz = `43550000`，合法窗 `1800000..130000000`。

---

## 1. 手机交还后的频点（`7101b2b`）

**症状**：手机外部控制（proto 7）放手回到 READY，屏幕写的是表项标称频率，实际接收机停在最后一颗样点上（收不到星，听感是空载频/底噪位置错）。
**根因**：`DOPPLER_ExtPush` 就地改写表项（`doppler.c:977` `cur_entry.freq10 = rx10;`、`:982` `cur_entry.up10 = tx10;`），而 `DOPPLER_SetExtControl(false)` 只把 `phase` 翻回 READY，既不重装表项也不清时间轴，于是「屏幕=标称、芯片=AOS 尾点」。
**改法**：交还分支 `active && hdr_valid` 时 `dph_load_entry(cur_idx)` 从 flash 重装（操作员用 ▲▼ 选的 `cur_idx` 不动）、清 `elapsed_ms/step_ms_acc/post_idle_10ms/last_freq`、按表项重调接收频点、`gUpdateDisplay`。

**重装值与手机改写前是否逐 Hz 相等**（lead 要的证据）：`dph_load_entry` 就是整结构体原样回读 ——
`doppler.c:188` `uint32_t addr = DPH_BASE_ADDR + DPH_HDR_SIZE + (uint32_t)idx * DPH_ENTRY_SIZE;`
`doppler.c:189` `PY25Q16_ReadBuffer(addr, &cur_entry, sizeof(cur_entry));`
`doppler.c:194` `cur_tone10 = cur_entry.ctcss10;`（唯一一处派生赋值）
写侧 `doppler.c:974-982` 的 rx10/tx10 由 `p[0..7]` 小端拼出、无任何换算；`DPH_TableWrite`/`DPH_TableRead` 按字节搬运。**结论：逐 10 Hz 相等**（10 Hz 是本固件最细粒度，不存在亚 10 Hz 误差）。也就是说手机没改过的表项，重装回来的就是操作员烧进去的那对频点。

**真机复现**
1. 进多普勒页，记下标称下行 F0（抓屏 `dev_call{cmd:"screenshot"}` 或 `0x0741` dump）。
2. 手机发 `ExtControl(true)` → `ExtPush(rx10=43550000, tx10=145900000)` → `ExtControl(false)`（或干脆停心跳 30 s 让看门狗自动交还）。
3. 看 READY 页实际接收频率。

**改后应见**：接收机回到 F0（不是 435.500），进度条从头（`elapsed_ms` 归零），`DPH_PhaseGet()` 回 READY，`ExtState() & 0x01 == 0`；随后 ▲▼ 换星频率正常跟随。
**失败回退点**：`git revert 7101b2b`。若「频点回来了但进度条不对」，查 `elapsed_ms/step_ms_acc` 是否被别的分支重写（READY 不跑 RUN 段，正常不会）。

---

## 2. 发射中不写 PLL（`3b4a16e` + `d65903c`）

**症状**：按着 PTT（或按住侧键一 SO-50、或处在 DTMF 尾音里）跨相位 —— 进预听、AOS 开跑、步进、进尾音、回就绪、待机页换星、手机推频点、手机交还 —— 载波跟着被挪走，对面听到的是跳频。
**根因**：这些调频点原来全是裸 `dph_set_freq`。7.0 的 `DPH_TuneSafe` 判据只有 `gCurrentFunction == FUNCTION_TRANSMIT`（`firmware/tests/sim/out/neg/doppler.c:1989-2016` 有原始实现与注释），而松手之前、DTMF 窗口、侧键 SO-50 这些时机它还没翻成 TRANSMIT，于是照样写 REG_38/39。收发共用同一组频合寄存器 —— 发射中写它等于当场改载波。
**改法**：`doppler.c:129-134` 新增
```c
static void dph_tune_safe(uint32_t freq10)
{
    if (ptt_down || so50_tx || gCurrentFunction == FUNCTION_TRANSMIT)
        return;
    dph_set_freq(freq10);
}
```
判据是「**本页自己认为在发**（`ptt_down`/`so50_tx`）**或全局认为在发**」，任一成立就只改数字不碰 PLL。

**全站覆盖清单**（`grep -n 'dph_tune_safe(\|dph_set_freq(' firmware/App/app/doppler.c` 可复现）：
- 走 `dph_tune_safe` 的 11 处：`:503` 进页、`:673` 长按 M 进预听、`:679`、`:751` 回就绪、`:815`、`:833`、`:884` AOS 开跑、`:899` RUN→POST、`:903` RUN 步进、`:913` 尾音超时回 READY、`:945` 手机交还、`:989` 手机 ExtPush。
- 仍然是裸 `dph_set_freq` 的 4 处，**都有理由**：`:115` 是定义本身、`:133` 在 `dph_tune_safe` 内部、`:576` 是本页发起射（必须真写 TX 频点）、`:589` `:603` 是松手分支（松手后必须真把芯片拉回来 —— 这正是跳过时不留下错频的保证）。
- 上一版漏的是「进页」「ExtPush」「交还」三处，`d65903c` 已补齐；进页与交还先 `last_freq = 0`，万一该次被跳过，下一次调频因为缓存已归零必定真写 PLL。

**真机复现**
1. READY 页按住 PTT（或按住侧键一）不放，同时按 ▲▼ 换星。
2. RUN 中按住 PTT，等到 LOS 自动进 POST。
3. 在别的屏幕按住 PTT，然后按进多普勒页那一拍。
4. 按住 PTT 时让手机 `ExtPush` 一个新 rx10；再按住 PTT 等手机心跳 30 s 超时自动交还。

**改后应见**：上述四种情况**发射频率一律不动**；松手瞬间落到该相位的接收频点（READY→表项标称、PRE→样点 0、POST→最后样点）。
**失败回退点**：`git revert d65903c` 只收回三处补齐（保留相位切换那 9 处）；`git revert 3b4a16e` 全撤。若「松手后频点错」，问题在松手分支（`phase` 与 `dph_rx_freq_at` 的对齐）或 `last_freq = 0` 的时点，不在 TuneSafe。

---

## 3. 子页里武装倒计时挂起 —— 已按「到点必须开跑」落地（`8d42f76` Reapply）

> 当前状态：lead 拍板后 `8d42f76` 把这处贴回，闸门现在是 `if (clock_set && !ext_ctrl)`，
> 进 RUN 前先 `cal_mode = false; cal_digit_cnt = 0; info_mode = false;` 把子页关掉。
> 仿真 s11 已断言「信息子页开着也照样到点进跟踪页」并通过。下面保留当初的取证，
> 因为下一段 `sub` 的结论仍是这处的判据依据。

`4f68f0e` 已被 `fea7823` revert（auto-merge 干净，-11/+1），当前 `doppler.c` 这一块是**原样**：

```
874|    if ((phase == DPH_PHASE_PRE && auto_armed) || phase == DPH_PHASE_READY) {
875|        if (clock_set && !ext_ctrl && !cal_mode && !info_mode) {
876|            int32_t left = dph_aos_left_sec();
877|            if (left <= 0 && left >= -(int32_t)cur_entry.dur_s) {
878|                auto_armed = false;
879|                phase = DPH_PHASE_RUN;
880|                elapsed_ms = (-left) * 1000;
881|                post_idle_10ms = 0;
882|                last_freq = 0;
883|                dph_set_squelch(true);
884|                dph_tune_safe(dph_rx_freq_at(elapsed_ms));
885|                gUpdateDisplay = true;
886|            }
887|        }
888|    }
```
（`884` 那行的 `dph_tune_safe` 是第 2 条的改动，不属于本条。）

### 表达式里每个变量的真实含义

| 变量 | 声明 | 真实含义 | 与亚音/编码有关？ |
|---|---|---|---|
| `phase` | `doppler.h:64-71` 枚举 `DPH_Phase_t`：OFF=0/READY=1/RUN=2/DONE=3/EMPTY=4/EXT=5/PRE=6/POST=7 | 页面相位（待机/跟踪/结束/空表/手机接管/预听/尾音） | 否 |
| `auto_armed` | `doppler.c:73` | 长按 M 置真（`:810`），表示「等 AOS 自动开跑」 | 否 |
| `clock_set` | `doppler.c:74` | 时间源是否已对时（`DOPPLER_SetClock` 置真） | 否 |
| `ext_ctrl` | `doppler.c:30` | 手机外部控制是否接管 | 否 |
| `cal_mode` | `doppler.c:67` | 14 位数字输入子页；输满 14 位会调 `DOPPLER_SetClock`（`:713`），即**对时/校准页** | 否 |
| `info_mode` | `doppler.c:76` | KEY_0 开的 INFO 子页 | 否 |
| `cur_entry.dur_s` | `doppler.h:80` `uint16_t dur_s` | 表项过境时长（秒）；窗口下沿用它算 | 否 |
| `elapsed_ms` / `post_idle_10ms` / `last_freq` | `doppler.c:40/77/42` | 时间轴、尾音计时、PLL 去重缓存 | 否 |

**结论：`sub` 与亚音/编码无关，它是「子页选择器」。** 本树 `firmware/App/app/doppler.c` 里**已经没有 `sub` 符号**（`grep '\bsub\b'` 只命中我写的注释）；整个 `firmware/App` 里也**没有 `gSubInput/SubInput`**。亚音状态在这份代码里叫 `cur_tone10`（`doppler.c:75`）、`ext_tone10`（`:54`），写芯片走 `BK4819_SetCTCSSFrequency`/`BK4819_ExitSubAu`，VFO 侧走 `gTxVfo->freq_config_TX.CodeType/Code`。

**`sub` 存在过的原始证据**（都在只读归档/参考里）：
- `archive/firmware-6.3.0/App/_bak_20261031/doppler.c:184` `static uint8_t sub; /* 0 tracking, 1 clock, 2 calibrate, 3 info */`；同文件 `:2419` 武装闸门 `if (sub == 0u && phase == DPH_READY && auto_armed && !ext_ctrl)`。
- `firmware/tests/sim/out/neg/doppler.c:295` 同一行声明；`:3169` `if (sub == 0u && (phase == DPH_READY || phase == DPH_PRE)`；`:3158` 背光条件的 `|| sub != 0u`；`:3783` `if (sub == 3u)`（INFO 子页）。
- `archive/firmware-7.0.0-base` **没有 doppler.c**（那是 7.0 上游基线，不含本特性）；`find archive -name doppler.c` 只命中 6.3 那两个。

**本树等价映射**：6.3 的 `sub` 四态在本树塌缩成两个 bool —— `sub != 0` ⇔ `cal_mode`（`sub==1` 时钟页与 `sub==2` 校准页合体，KEY_9）`|| info_mode`（`sub==3`，KEY_0）。`sub==1` 的独立时钟页在本树已不存在（对时改由手机 `DOPPLER_SetClock` 或 14 位输入驱动）。

**口径已定**：按 (a) 落地 —— HANDOFF 的 `sub != 0` 指的就是这些子页，「挂起」是 6.3/7.0 的原设计（`archive/.../_bak_20261031/doppler.c:2419` 与 `sim/out/neg/doppler.c:3169` 都带 `sub == 0u`），既然约定是到点必须开跑，就不让子页挡路，改为真开跑时把子页关掉。
(b) 那条更早被视为备选的可能（「亚音不为 0」被误写成 `sub`）不成立：`sub` 与音无关已由上面声明行注释钉死。

**顺带记下的 7.0 副作用**（供判定参考，不改）：`:871` 的刷屏守卫也带 `!cal_mode && !info_mode`，子页里屏幕不刷；`left < -dur_s` 之后窗口永久闭合，`auto_armed` 会一直挂着（这是「永久武装」的来源，不是子页的锅）。

---

## 4. 侧键一长按重复回调（`18375a7` + `75a6dd0`）

**症状**：侧键一按住不放时 `dph_handle_tx` 被反复调用（重复写亚音、重复 `GENERIC_Key_PTT(true)`），松手偶发载波不收；还有一种：READY 页按一下（按设计拒发、双响），按住不放退页再进，之后按侧键一不起载波，要按第二次。
**根因**：`DOPPLER_KeySide1` 直接透传 `bKeyPressed`（无沿状态）；`app.c:2693-2699` 只挡了自动重复（`if (bKeyPressed && bKeyHeld) goto Skip;`），挡不住「同一逻辑按下被重放」。第二个症状是沿锁自己带来的：锁清空被写在 `if (ptt_down || so50_tx)` 里面，而 READY 页的按下被 `dph_tx_allowed()` 拒掉、两个标志都是假，锁就跟着页面留下来了。
**改法**：文件级 `static bool side1_down`（`doppler.c:53`），`DOPPLER_KeySide1` 只认边沿：
```c
if (bKeyPressed == side1_down) return;
side1_down = bKeyPressed;
dph_handle_tx(bKeyPressed, true);
```
清锁点两处：退页分支 `doppler.c:760`、进页 `DOPPLER_Start` `doppler.c:488`（**无条件清**，`75a6dd0`）。

**「长按侧键一进页会不会按下即被清→松手再触发一次」——不会双触发**：
- 按下那一拍本页还没建起来：`app.c:2693` 的派发条件是 `(gScreenToDisplay == DISPLAY_DOPPLER || DOPPLER_Side1Held()) && Key == KEY_SIDE1 && !gWasFKeyPressed`，那时屏幕不是多普勒页、`DOPPLER_Side1Held()`（`doppler.c:647-650`，返回 `so50_tx`）也是假，**这次按下根本不进本页**。
- 进页清锁后抬起事件到达：`bKeyPressed == false == side1_down` → 守卫直接 `return`，不会凭空补一次 `dph_handle_tx(false)`。
- 真正会「按住跨页」的情形（PRE/RUN 上起发、`so50_tx` 真 → 按住按 EXIT）：`doppler.c:755-760` 先清两个标志并 `GENERIC_Key_PTT(false)`，再清锁；之后抬起被守卫吞掉，不会二次收尾。
- **不变式**：**锁被清空永远与「真的放手」成对出现**（控制流上清锁的出口必然在同一段里先 `GENERIC_Key_PTT(false)`）。上一版唯一的破口就是 READY 页被拒发的按下，`75a6dd0` 把进页改成无条件清即补上。

**真机复现**
1. PRE 或 RUN 页按住侧键一 3 s 不放，再松手。
2. READY 页按一下侧键一（听到双响），按住不放按 EXIT 退页，松手，重进页面按一下。

**改后应见**：第 1 种只有一次起发、一次收尾（电流表/监视机看不到抖动）；第 2 种重进后第一下就能正常起发（不会因锁残留而哑掉）。
**失败回退点**：`git revert 75a6dd0` 回到「有条件清锁」；`git revert 18375a7` 全撤。若按一下没反应，先查是不是走了 `ExtPageSet` 等旁路建页而没经过 `DOPPLER_Start`。

---

## 4b. 侧键二长按重复回调（`2a49626`，本轮新发现）

**症状**：按住侧键二不放，上行亚音自己转圈（67.0 → 74.4 → 141.3 → 关 → 67.0 …），松手时停在哪一档看按键栈投了几次；跨页按住再回来还会补跳一档。
**根因**：`doppler.c:629 DOPPLER_KeySide2` 原来只有 `if (!bKeyPressed || !hdr_valid) return;`，没有边沿状态。`doppler.c:617-619` 的注释已写明「按键栈会把 `bKeyPressed` 反复投递、没在本页释放过的按下还会重放」，而音环（`ring[] = { 670u, 744u, 1413u, 0u }`）每收到一次就跳到下一档 —— 与侧键一在 `18375a7` 修掉的是同一个病，只是侧键二漏了。
**改法**：`doppler.c:55` 加 `static bool side2_down = false;`（与 `:53` 的 `side1_down` 并列），`DOPPLER_KeySide2` 入口先判边沿再置锁：
```c
if (bKeyPressed == side2_down)
    return;
side2_down = bKeyPressed;
if (!bKeyPressed || !hdr_valid)
    return;
```
ring 与 `cur_tone10` 的推进逻辑一字未动。清锁两处：进页 `doppler.c:491`（紧接 `side1_down = false`）、退页 KEY_EXIT 分支 `doppler.c:770`。
**为什么不会「按下被清 → 松手补触发」**：与侧键一同构 —— 进页那一下物理按下在多普勒页建起来之前就被 `app.c:2693` 的条件挡在外面（那时 `gScreenToDisplay != DISPLAY_DOPPLER`，`DOPPLER_Side1Held()` 也假），抬起到达时 `false == side2_down` 被守卫吞掉。

**真机复现**：跟踪页（RUN 或 PRE）按住侧键二 3 s 不放，松手；再跨页按住（按住侧键二按 EXIT 退页、重进、松手）。
**改后应见**：整段按住只换一档，松手后不再补跳；重进页面后第一下就换下一档。屏幕上行亚音字段与 `DPPLER_ExtToneGet()` 读数一致。
**失败回退点**：`git revert 2a49626`。若改后「按一下完全没反应」，查是不是 `DOPPLER_Start` 没被走到（`ExtPageSet` 旁路建页），锁带着 `true` 进了页面。

---

## 5. 进页不清 `ptt_down`（`91479b1`）

**症状**：上一趟按着 PTT/侧键一退页后重进，侧键一只换亚音不起载波；严重时一进页就是发射态。
**根因**：`DOPPLER_Start()`（= 7.0 `DPH_Enter`）清了一堆状态但没清 `ptt_down/so50_tx`；残留为真时释放分支的 `if (!ptt_down)`/`if (!so50_tx)` 守卫会跳掉 `GENERIC_Key_PTT(false)`，而 `dph_save_radio()` 还会把半发射态 VFO 当成操作员信道存下来。
**改法**：`doppler.c:479-484`，在 `dph_save_radio()`（`:490`）**之前**：`ptt_down || so50_tx` 为真则清标志并 `GENERIC_Key_PTT(false)`。

**5 与 6.3 的对照（lead 要的）：6.3 也还原 `CodeType/Code`，靠的是同一对函数，所以我**没有**新增还原代码** ——
- 6.3：`archive/firmware-6.3.0/App/app/doppler.c:140-141` 存 `saved_tx_code_type/saved_tx_code`、`:158-160` 还原；`:463` Start 里 `dph_save_radio()`；`:727` 退页路径 `dph_restore_radio()`。
- 本树同构：`doppler.c:154-155` 存、`:173-174` 还原、`:490` Start 存、`:765` 退页还原。
- SO-50 写码（`doppler.c:539/553/563` 直接改 `gTxVfo->freq_config_TX`）inline **不**还原，与 6.3 一模一样，都靠退页 `dph_restore_radio()` 收尾。
- 已知局限（6.3 同样有，未改）：如果进页那一刻 VFO 上残留的是 SO-50 的码，`dph_save_radio` 会把它当成操作员原值存下来，退页「还原」成 SO-50 亚音。

**真机复现**
1. 进页 → 按住侧键一（或 PTT）→ 保持按住按 EXIT → 松开。
2. 重进多普勒页，按一下侧键一。

**改后应见**：重进瞬间无载波（电流表），第一下侧键一就在 PRE/RUN 正常起发；退页恢复的频点/功率是 RX 侧的值。
**失败回退点**：`git revert 91479b1`。若进页仍有载波，残留不是本页标志引起的（别处 `GENERIC_Key_PTT(true)` 没配对），继续查进页瞬间 `gCurrentFunction` 是否为 `FUNCTION_TRANSMIT`。

---

## 6. 回归清单（改完顺手过一遍，HANDOFF:248 的既有约定）

- READY/预听页 PTT 与侧键一必须拒发（双响），PRE/RUN/POST 必须能起发。
- 侧键一/二不串发：按侧键一不触发哑音环，按侧键二不起载波。
- 侧键一、侧键二各按住 3 s 不放：侧键一只有一次起发/收尾，侧键二只换一档（第 4/4b 条）。
- 武装到位：长按 M 武装后进 KEY_9 对时子页或 KEY_0 INFO 子页，AOS 到点仍必须自动进 RUN（第 3 条），进 RUN 时子页自动关闭。
- ▼ 前进、▲ 后退；进度钳 `[0, total-1]`，尾音页不回绕。
- 预听页与尾音页显示 TX 频率，READY 显示表项下行频率。
- 越界样点钉 `pts-1`。
- 退页恢复：频点/功率/发射亚音回到进页前。
- 手机侧：`ExtControl` 进/出各一次、`ExtPush` 两次、心跳超时一次，页面与频点都不跑偏。

## 7. 需操作员确认

1. **第 3 条口径**：已定并落地（`8d42f76` Reapply，闸门 `if (clock_set && !ext_ctrl)`，进 RUN 前关子页）。只剩真机复核，不需要再判。
2. **第 1 条交还会把 `cur_tone10` 拉回表项 `ctcss10`**（`dph_load_entry` `:194`）。如果手机控制期间用 `ExtSetTone` 设过亚音且希望交还后保留，需要改成「重装频点但不覆盖 tone」。
3. **第 2 条判据包含 `gCurrentFunction`**：只信本页标志会漏 DTMF 尾音（那时 `ptt_down` 是假），所以保留了全局判据。若你认为 DTMF 期间允许改数字显示以外的行为，告诉我。
4. **编译与烧录**：编译已实测通过（`cmd.exe /c build_fw.bat` rc=0、15 s、bin 127,462 B，与 gate 快照一致）；烧录要真机，命令见 `shared/devloop/README.md` 场景 C。
5. **双键同按**（HANDOFF:262 明确「决定不修」）没动。

## 8. 一条命令行验证（镜像内建 0x0741/0x0742）

进页后长按 M 武装 → 按 KEY_9 进对时子页（AOS 到点必须自己进 RUN，并顺手关掉子页 —— 这条同时验第 3 条）→ 抓屏对照三处：相位文案、`ExtState()` 的 bit1/bit3、进度条起点。
按键注入 `dev_call{cmd:"key", key:"KEY_MENU", hold_ms:1200}`，抓屏 `dev_call{cmd:"screenshot"}`。
