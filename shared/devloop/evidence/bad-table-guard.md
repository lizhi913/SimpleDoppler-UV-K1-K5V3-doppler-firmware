# v7.0.0 表项自检（坏表守卫）——实施与反控记录

日期：2026-11-28 · 分支 exp/paste-63-doppler · 闸门 gate-2026-11-28_135331（rc=0，66 s → 现 72 s 量级）

## 1 问题（缺口③ 畸形输入防御）

改前固件只校验表头（doppler.c DOPPLER_ReloadTable:427-433：magic / version 5~6 / hdr_size==16 / data_off / count 1~102），
dph_load_entry 只夹 step_ms、dur_s，样点地址直接用 cur_entry.data_off 读 flash。
后果：flash 里坏 1 个字段（写表中断、位翻转、半扇区被覆盖）就能把采样读指针带到 64 KiB 表区外，
或者把电台调到 freq10=0 这种没有频点的表项上；App 与 PC 都在写入前会拒，但"已经躺在 flash 里的坏表"没人挡。

## 2 改了什么

- firmware/App/app/doppler.h:54 —— 新增 DPH_PTS_MAX（64 KiB 表区最多装得下的样点数，v6 宽度 = 7680）。
- firmware/App/app/doppler.c:191-207 —— 新增 static bool dph_entry_valid()：pts 为 0 或 >DPH_PTS_MAX、freq10==0、
  data_off 不在 [DPH_BASE_ADDR+DPH_SAMPLE_OFF, DPH_REGION_END)、span=pts*pt_size 越区或 data_off+span 越尾 → false。
- firmware/App/app/doppler.c:210-227 —— dph_load_entry 改成 static bool：先 memset，读项后过自检；
  不合格则清空 cur_entry、hdr_valid=false、phase=DPH_PHASE_EMPTY、返回 false（整表按空表处理，不跳过坏项继续跑）。
- 三处调用补齐返回值：ReloadTable（只有 hdr_valid 才回 READY，doppler.c:444）、上下键切换（只有装载成功才调谐）、
  手机交还控制权（只有装载成功才重置 elapsed/last_freq 并调回标称频点）。
- 编译：bin 127,630 B / image 118,424 B（改前 127,462 / 118,256，+168 B）。

## 3 三面守卫 + 反控

| 面 | 用例 | 结果 | 删掉守卫后 |
|---|---|---|---|
| 固件（仿真） | firmware/tests/sim/src/sim_main.c:2033 scenario_s13：好表→READY；pts=0xFFFF / data_off 落表头区 / freq10=0 三种坏法→EMPTY 且上下键不产生新的 EV_RX_FREQ；换回好表→READY | 8 检查全过，RESULT: OK fail=0 | negctl.sh 22 → RESULT: FAIL fail=6，rc=1 |
| 固件（负控脚本） | negctl.sh:250 ctrl=='22' 删掉 dph_entry_valid 调用 | — | 反控成立（见上） |
| PC | pctool/verify/verify_table_fit.py 第 4b 段：对真表逐字段变异 15 条（magic/版本/表头长/条目数/名字/下行频率/样点地址/pts 两种/间隔/时长/仰角/截尾）全部必须被 validate_table 拒；样点内容改 1 B 必须仍放行（记录边界） | 15/15 拒 + 1 条边界放行 | 删掉 pts 判据 → "采样点只有 1 个"那条变 ✗，rc=1；删掉 pts 后 0xFFFF 那条仍被"样点越界"抓住（判据有冗余，已注释说明） |

反控记录原文：
- 固件：`bash negctl.sh 22` → `RESULT: FAIL (fail=6 skip=0)`，PIPE_RC=1。
- PC：临时把 validate_table 的 `if not (2 <= pts <= 20000):` 改成 `if False:` → `✗ 条目 1 采样点只有 1 个（<2，且跨度不越界） 竟然被 validate_table 放行`，
  脚本 rc=1；跑完立即用备份复原，md5 前后都是 dff6dfa8b67b9d95f31dd206af01f296，git status 对 pctool/app/doppler_core.py 干净。

## 4 闸门（gate-2026-11-28_135331）

步骤1 固件编译 通过 13 s bin 127,630 B · 步骤2 仿真 通过 fail=0 skip=1 checks=133（原 125，+8）
步骤3 负控 通过 FAIL fail=6（CTRL 22）· 步骤4 PC 层=14 OK=11 告警=2 跳过=1
步骤5 App 205 cases fail=0 skip=4 · 步骤6 跳过审计 6/6 · 退出码 0。

## 5 顺手修的脚本债务

- negctl.sh CTRL 1 的锚点固定写死 12 空格缩进，doppler.c 交还控制权那段被包进 if 之后缩进变 16 空格 → 已重锚（否则会报"锚点过期"exit 2）。
  验证：`bash negctl.sh 1` → RESULT: FAIL fail=1，rc=1。

## 6 没做的事（留给下一轮）

- 固件侧没有对 hdr.date / ctcss / max_el 做范围检查（不影响读指针与调谐安全，优先级低）。
- 样点内容（方位角、多普勒）没有校验和：PC 与固件都只看结构，坏在内容里查不出来。要补得在表头加 CRC32 并让三端同时认。