# 删除记录（2026-11-27 目录整理 + 磁盘清理）

工作区改名 `多普勒/` → `doppler/`、PC 工具拆成 `pctool/app|scripts|verify` 三层、固件基线 6.3 → 7.0 的同一批清理。
下表只记**删掉的东西**；搬运（如 `tests/sim` → `firmware/tests/sim`）不在此表。
大小是清理时 `du` 的近似值，合计约 **108 MB**。

## 一、删除清单

| 路径（删除前，相对旧工作区 `多普勒/`） | 大小 | 为什么删 | 怎么找回 |
|---|---|---|---|
| `PC工具/多普勒工具/OUT/` | 67 MB | PyInstaller 的 `build/`+`dist/` 中间产物，纯再生产物，每次打包重写 | 未入 git（被忽略）；重打：`cd pctool/app && python -m PyInstaller --noconfirm --clean --distpath OUT/dist --workpath OUT/build F4HWN-Doppler-Tool.spec` |
| `_shots/` | 25 MB | 历次调试截图，一次性取证，已有结论并进文档 | 未跟踪，git 取不回；要新证据就跑 `shared/devloop/` 的抓屏（`dev_check` → `evidence/<时间戳>/`） |
| `_audit/` | 17 MB | 一次性审计输出（脚本跑完即弃） | 未跟踪；重跑对应审计脚本即可，无保留价值 |
| `PC工具/多普勒工具/_amsat_raw/` | 2.2 MB | AMSAT/PaleWire 原始抓取页缓存，可由脚本重抓 | `python shared/tools/fetch_amsat_freqs.py` 重新抓；注意 `shared/tools/_amsat_raw/palewire_amsat.json`（644 KB）**没删**，是现役缓存 |
| `PC工具/多普勒工具/verify/*.csv` | < 1 MB（未单独统计） | 回归中间产物（`state-*.csv`/`phase-*.csv`），每跑一次重写 | `bash pctool/verify/verify_all.sh --fast` 重新生成；`shared/devloop/` 下的 `state-20261108-*.csv` 是另一批，已保留 |
| `临时/` | 未单独统计 | 临时文件目录，内容无引用 | 不用找回 |
| `交付/SimpleDoppler.bin` | 127,054 B | 过期镜像（6.3 衍生版），被 7.0 一对 bin 取代 | **git 有**：`git show 31042f8^:"交付/SimpleDoppler.bin" > SimpleDoppler.bin` |
| `交付/SimpleDoppler-1.0.1.bin` | 未记录（小于 127,054 B） | 更早的过期镜像 | **git 有**：`git show 31042f8^:"交付/SimpleDoppler-1.0.1.bin" > SimpleDoppler-1.0.1.bin` |
| `交付/f4hwn.sstv.doppler.bin` | 107,592 B（6.3） | 6.3 最后交付镜像。**2026-11-28 已恢复**：按 V2.1.2 发版口径原样取回，落 `artifacts/f4hwn.sstv.doppler.bin`（md5 `277e274787d47174c3dddeb9ee437f4d`）与 `artifacts/发布-V2.1.2/SimpleDoppler-2.1.2-firmware.bin`；7.0 线 `f4hwn.fusion.*` 同时保留，两条线并存 | **git 有**：`git show 31042f8^:"交付/f4hwn.sstv.doppler.bin" > f4hwn.sstv.doppler.bin`。按 6.3 源码重编**不可行**：`archive/firmware-6.3.0/` 是历史快照，其 `doppler.h:38/41` 已是 7.0 线内容（`DPH_FW_NAME "SimpleDoppler V3"`、`DPH_VERSION 6`），`DISPLAY_DOPPLER` 分派项又在 `ENABLE_FEAT_F4HWN_DOPPLER` 下才编译（`App/app/app.c:136-137`），且 `SSTV` 只有 configure preset（`CMakePresets.json:162`）、`buildPresets` 里没有它（`:330-362`）——编出来的不是这份字节。旧理由「`doppler.c:556` 引用缺失的 `gRxTimerCountdown_500ms`」是误报：符号定义在 `App/misc.c:205`、声明在 `App/misc.h:341` |

只有最后三个 bin 是 git 跟踪的（`git show --diff-filter=D --name-only 31042f8` 可复核这三条）；
其余目录/文件当时未跟踪，只能靠重跑脚本或重新构建生成。

## 二、更正：没有「24 个零引用脚本」这回事

- 先前用一条**有 bug 的循环**统计出「24 个零引用脚本」，据此差点批量删脚本。
- 复核后，真正的零引用只有 **`pctool/scripts/_build_fonts.py`** 一个。
- 因此**没有批量删任何脚本**；`_build_fonts.py` 只是从平铺目录移进 `pctool/scripts/` 保留。
- 以本节为准，旧结论作废。判断"零引用"必须用 `rg` 按符号逐个查（含动态 `import`/`subprocess` 调用），
  不能用目录级循环统计。

## 三、容易被误以为删了、其实保留的

| 东西 | 在哪 | 说明 |
|---|---|---|
| `palewire_amsat.json`（644 KB） | `shared/tools/_amsat_raw/` | 现役抓取缓存，删的是同名旧目录里的另一份 |
| `state-20261108-*.csv`、`phase-20261108-*.csv` | `shared/devloop/` | 真机取证数据，留着做对照 |
| `evidence/20261126-*` | `shared/devloop/evidence/` | 7.0 抓屏验收现场（png + 903 B dump + report.html） |
| `_shots/`（7.4 MB） | `app/_shots/` | 安卓侧截图，跟删掉的旧工作区 `_shots/` 不是同一批 |
| 6.3 固件源码 | `archive/firmware-6.3.0/`（旧路径 `_park/固件源码/uvk1-v6.3.0` 本机已不存在，2026-11-28 `ls` 报 No such file） | 只读参考；与 7.0 `doppler.c` 忽略空白只差 **52 行**（40 增 12 删，`git diff --no-index -w`），旧说的「2,527 行待合并」是缩进假象 |
