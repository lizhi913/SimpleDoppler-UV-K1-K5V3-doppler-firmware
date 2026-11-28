# RUN 页重排（把大字号频点从屏幕顶边挪下来）

日期 2026-11-28 · 闸门 gate-2026-11-28_153657（rc=0）

## 约束（先用证据定死边界，再动手）

- 帧缓冲只有 7 个 band：`firmware/App/driver/st7565.h:25` `#define FRAME_LINES 7`、`st7565.h:28` `gFrameBuffer[FRAME_LINES][LCD_WIDTH]` → 可用 56 行，不是 64 行。
- 版面静态守卫按 128×56 判出屏：`firmware/tests/sim/check_layout_overlap.py`（闸门第 2 步「静态守卫 1/2」）。
- 进度条项有固件夹取上限：`shared/devloop/evidence/gate-2026-11-28_153533/4-pcverify.log:66` —— 固件把整条夹到 x≤39 / y≤49，编辑器只裁像素，两边画出来位置不同 → bar 的 y 必须 ≤49。

## 重排后 page 1 坐标（pctool/layouts/doppler_6_3.json → gen_layout.py 生成）

| 项 | 旧 y | 新 y |
|---|---|---|
| RX $F（bold） | 4 | 8 |
| $L | 5 | 6 |
| TX $Y / $Q / $Z | 12 | 16 |
| BW $- | 20 | 23 |
| $D + dB（bold） | 24 | 24 |
| EL $E | 27 | 29 |
| $G km | 33 | 35 |
| $O Hz / $*s | 38 | 35 |
| $H km/s | 39 | 41 |
| bar | 47 | 47 |
| $P% | 48 | 47 |

顶部空出 8 行（band 0），底部仍落在 56 行内。重叠/出屏检查：`check_layout_overlap.py` → OK 79 项 / 9 页。

## 走过的一条错路（别再犯）

把 `sim_main.c` dump_fb 从 56 行改成 64 行，想「补回被裁的底部」——错的：`gFrameBuffer` 只有 7 个 band，读 `gFrameBuffer[7]` 是越界，图上那排小圆点和左下角乱码就是越界内存。已回退成 56 行（`sim_main.c:909-910`）。

## 闸门

gate-2026-11-28_153657：步骤1 bin 127,698 B / 13 s；步骤2 仿真 checks=133 fail=0 skip=1；步骤3 负控 fail=6；步骤4 PC 层 14 层 OK=11 告警=2 跳过=1；步骤5 App 205 fail=0 skip=4（APK 18,625,050 B）；步骤6 跳过审计 6/6。

截图：`shared/devloop/evidence/layout-pages-6.png`（六页合成，128×56）、`shared/devloop/evidence/layout-run-before-after.png`（RUN 页前后对照）。
