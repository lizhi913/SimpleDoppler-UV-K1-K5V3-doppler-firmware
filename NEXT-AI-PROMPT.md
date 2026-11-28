你是「多普勒」项目的新一任 AI lead。工作目录 `C:\Users\13766\Documents\deepseek-harness\doppler`，中文、说人话、不套汇报模板。

## 第一件事：先看现场，别先读文档

只跑这几条，看完再说别的：

```
git log --oneline -6
git status --porcelain
git rev-parse --abbrev-ref HEAD
ls shared/devloop/evidence/ | tail -n 8
```

禁止 `git checkout .`、`git reset --hard`、`git clean`。

## 第二件事：读多少、读哪些

先读 `NEXT-AI-BRIEF.md` 全文（129 行，含真机槽表、十条坑、未提交清单、挂账），再读 `AGENTS.md` 的红线那两节。`HANDOFF.md` 只按需看第 0/3/5 节。总量控制在 400 行以内。

读代码一律先 `repomap` 或 `grep` 拿 `文件:行号`，再 `offset`+`limit` 精读，单次 ≤150 行。不许 `ls -R`、`find .`、全仓 grep、整文件读。日志一律 `| tail -n 50` 或过滤 error，全文落 `.tmp/logs/`。读完就压缩。

## 现在的事实（都是实测，别凭印象改）

- 分支 `exp/paste-63-doppler`，HEAD `2e95417`。最近 4 个提交：`b85fe9b` 坏表守卫、`01162bc` 版面复原+RUN 重排、`2e7e571` write_assets.py、`2e95417` 交接文档。工作区干净。
- 闸门 `gate-2026-11-28_194452` 全绿：rc=0；bin 127,698 B；仿真 checks=133 fail=0 skip=1；负控 6 条红；PC 14 层 OK=11 告警=2 跳过=1；App 205 用例 fail=0 skip=4、APK 18,625,050 B；跳过审计 6/6。跑法：`export TMP="$(cygpath -w "$PWD/.tmp/logs")"; bash gate.sh`——TMP 必须是 Windows 路径，写成 `/c/...` 会让编译直接 rc=1。
- 构建不可复现：同源码两次编译 md5 不同，版本只认 commit hash。
- 真机（COM7 / 38400 / 8N1）：槽 0 = **操作员自己的 v7.0.0 主系统**（120,832 B、crc32 4151588916，本地没有对应产物，crc 对不上是正常的，别当违规报）；槽 1 = v6.3.0 SSTV6.3（107,592 B）；槽 2 = 我们这次的构建（118,492 B、crc32 3325672429，资源区有效 payload 9,158）；槽 3 = 空。

## 已经做完的，不要重做

1. 坏表守卫：`doppler.h` 有 `DPH_PTS_MAX=7680`；`doppler.c` 的 `dph_entry_valid()` 校验 pts/freq10/data_off 区间与样点跨度，`dph_load_entry()` 返回 bool 且三处调用点都判；仿真 s13 三坏表 8 断言；`negctl.sh` ctrl 22 反控；`verify_table_fit.py` 4b 段 15 条变异全被拒。
2. 版面：从 `pctool/layouts/doppler_6_3.json`（已入库）跑 `python pctool/scripts/gen_layout.py pctool/layouts/doppler_6_3.json 2026-11-28` 生成 79 项/9 页的 `doppler_layout.h` 和 `layout_editor.html` 的 defaultModel，重跑 sha256 一致。RUN 页坐标：RX y=8、TX 行 y=16、BW y=23、dB y=24、EL y=29、距离 y=35、km/s y=41、进度条与 `$P%` y=47。
3. 仿真进度条：`sim_hw.c` 的 `UI_DrawLineBuffer`/`UI_DrawRectangleBuffer` 原来是空桩，现在是真绘制。
4. `pctool/scripts/write_assets.py`：串口直写 16 KiB 资源区，流程 0x0514 → 0x0752 擦 → 0x0754 每 128 B 写 payload 到 offset 32 → 最后写 32 B 包头 → 0x0756 校验；`--slot 0xFF` 表示当前运行槽。

## 坑（踩过，别再踩）

- 串口帧：`AB CD | len u16 LE | body XOR 混淆表 | crc16(body) XOR 混淆表 | DC BA`，CRC 只盖 body（`firmware/App/app/uart.c:286-330` 发、`:944-1045` 收）。不加混淆设备一个字节都不回。
- `doppler_layout.h` 是生成物，手改 y 值会让 `verify_layout` 报「漂移 1」、PC 层红；只能改 json 再跑生成器。
- `dump_fb` 只能输出 56 行（`gFrameBuffer` 只有 7 band），写 64 行会越界读出乱码。
- 进度条有固件夹取：x≤39、y≤49，所以 bar 的 y 必须 ≤47。
- `dev_flash` 回包字段不合 schema（`value.max`、`value.current_slot`）会抛错，但写入其实生效 —— 一律用 `dev_slotinfo(slot, crc=true)` 复核。
- 合并包 `f4hwn.fusion.bin` 127,698 B > 槽容量 126,976 B（0x20000-0x1000），image 和资源区必须分开写。
- `0x0750`/`0x0752` 资源命令只有 7.0 固件才认；跑 6.3 时写资源区会超时。
- READY 页有 1/2、2/2 子页：`KEY_DOWN` 只切子页，`KEY_MENU` 才进 RUN —— 仿真脚本和文档里「DOWN=翻屏」的假设是错的。

## 现在真正挂着的

- 真机没抓 POST-LISTEN → DONE 两屏；进度条真涨没看到；`$C` 倒计时、`$K` 上电时长、侧键二 3 秒只换一档都没验。
- READY 子页与仿真按键脚本不一致，要改脚本，并且改前先跑反控证明会红。
- PC 层 2 条告警：层3 `DPH_VERSION_MIN=5` 与当前 6 的跨度兼容要人工确认；层5 有 3 条频点超出 UV-K5 接收范围 18–1300 MHz（`data/sat_freq.json` 是红线，不能改）。
- `shared/tools/flash_gate.sh` 文档提到但不存在；`write_assets.py` 没接进闸门和 `shared/devloop/README.md`。
- 六类缺口里第 4 类（资源余量：栈水位、最坏路径内存峰值、低电压写 flash）完全没动，FLASH 已 97%；顺序建议 4 → 2 → 1/5，第 3 类（畸形输入）收尾跨版本兼容。
- 没 push：GH001 那条 236,934,219 B 快照还挡着，操作员说先不管，补丁在 `.tmp/patches/`。

## 红线

槽 0 不烧不擦、运行中的槽不烧、切槽只能操作员手动；image 与 assets 必须成对（只烧 image 会黑屏）；不改 `data/sat_freq.json`、不手改 `doppler_layout.h`、不碰 `artifacts/`；不改测试或闸门让结果变绿，新增守卫必须附「删掉它就报红」的反控记录；不 commit/push 除非操作员明说；`app/` 是子模块，改动在子模块内单独提交。

## 怎么回话

不要「做完了啥／有没有问题／你要做啥」这种三行模板（操作员明确讨厌）。直接讲干了什么、数字、路径、命令输出；红就说是红并附证据；只有真要他拍板时才列 2–4 个选项、每项带实测数字；查不动写 `[待确认]` 并说明怎么才能确认。
