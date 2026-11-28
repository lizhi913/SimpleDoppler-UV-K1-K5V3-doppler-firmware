# 真机会话记录 2026-11-28 晚

设备：COM7 / 38400 / 8N1，`F4HWN v7.0.0`（运行时）。

## 槽表（`dev_slotinfo`，2026-11-28 19:37）

| 槽 | name | size | crc32 | 判断 |
|---|---|---|---|---|
| 0 | "Fusion" | 120,832 | 4151588916 | 操作员自己的 v7.0.0 主系统，不动 |
| 1 | "SSTV6.3" | 107,592 | 3173604418 | 等于 `artifacts/f4hwn.sstv.doppler.bin` |
| 2 | "f4hwn.fusion.im" | 118,492 | 3325672429 | 本轮构建，等于 `firmware/build/Fusion/f4hwn.fusion.image.bin` |
| 3 | — | — | — | MB_ERR_MAGIC（空） |

## 资源区（0x0750）

`slot=02 status=0 running=02 loaded=1`，包头 `FWA1 / ver 01 / hdr_size 0x20 / payload 9,158`，与 `f4hwn.fusion.assets.bin`（9,190 B）一致。

## 屏幕实证（0x0741 抓屏，128×56）

1. `after_web_flash.png` — READY 页：`ISS (ZARYA) 10:47 1/2 / RX 437.80000 0s / TX 145.99000 T67.0 / EL 75 BW 25K / 11/24 21:48 / SW 650s DUR 650s / M:RUN EXIT`
2. `run_page_real2.png` — RUN 页（按 MENU 进入）：`RX 437.81006 648 / TX 145.97994 HIGH T67.0 / BW 25K / -80dB / EL 0 / 2333 km / +10060 Hz 1s / -6.9 km/s / 进度条 y=47 0%`
3. `run_progress_now.png` — 60 s 后同一页：倒计时 648→647、`-80dB`→`-81dB`，进度条仍 0%（AOS 未到）

结论：重排后的 RUN 页坐标在真机上成立，进度条按 y=47 真画出来（x 起点左对齐、右端 `$P%` 不压字），与仿真 `03-tracking` 帧一致。`0x0741` 抓屏（903 B）本轮反复跑通。

## 未验

- POST-LISTEN → DONE 两屏（RUN 还在跑，剩 ~647 s，没等完）
- 进度条真的涨（AOS 前一直是 0%）
- `$C` 倒计时、`$K` 上电时长、侧键二 3 秒只换一档
- READY 的 1/2、2/2 子页：`KEY_DOWN` 切子页，`KEY_MENU` 才进 RUN —— 与仿真脚本假设不同，待改脚本

## 帧文件

`shared/devloop/evidence/after_web_flash.png`、`run_page_real2.png`、`run_progress_now.png`，原始 dump 在 `after_web_flash.dump.bin`（903 B）。
