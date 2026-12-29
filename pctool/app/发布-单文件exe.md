# PC 工具单文件打包

当前版本是 **4.0.0**，Windows 产物与校验和见 [发布清单](../../artifacts/发布-V4.0.0/MANIFEST.md)。
交付文件 `SimpleDoppler.exe` 为 63,120,947 B。本轮打包、Qt 交互回归与隔离配置启动检查见 [验证记录](../../docs/验证记录-V4.0.0.md)。
常规打包仍使用本目录的 SimpleDoppler.spec；下文旧版的大小与截图判据是历史记录，不是当前产物。

# 发布 · 打一个单文件 exe

> **给谁看**：要把「简单多普勒」发给别人的维护者。
> **解决什么**：用哪条命令打、打完的产物在哪、多大、怎么核对出来的是新包，以及为什么打出来的程序在别人机器上能跑。
> **怎么用**：照第 0 节敲一条命令；第 1 节核对字节数和哈希；发给别人前走一遍第 5 节的验收。
> **证据口径**：`pctool/app/SimpleDoppler.spec:行号`、`pctool/app/doppler_tool.py:行号`、以及本机 2026-11-28 的产物字节数。

术语：**spec**＝PyInstaller 的打包配方文件（写死入口脚本、要带的资源、隐藏导入）；**单文件模式**＝最终只产出一个 exe，运行时把自己解到临时目录再跑；
**隐藏导入（hiddenimports）**＝代码里动态 import、静态分析扫不到、必须手工点名的模块。

## 0 一条命令

```
cd pctool/app
python -m PyInstaller --clean --noconfirm --distpath OUT/dist --workpath OUT/build SimpleDoppler.spec
```

产物：`pctool/app/OUT/dist/F4HWN-Doppler-Tool.exe`。
要发出去的正式名字是 `SimpleDoppler.exe`，把它拷到 `artifacts/SimpleDoppler.exe`（拷贝后改不改名都不影响运行，见第 5 节判据）。

打包配置文件只有这一个 spec，本仓库没有别的打包脚本（`pctool/app/*.bat`、`*.cmd` 里没有 pyinstaller 调用，已 grep 确认）。

## 1 产物与核对（2026-11-28 11:09 这一版）

| 项 | 值 | 证据 |
|---|---|---|
| 构建时间 | 2026-11-28 11:09:55 | 文件 mtime |
| 大小 | **28,764,458 B**（27.43 MiB） | `OUT/dist/F4HWN-Doppler-Tool.exe` 与 `artifacts/SimpleDoppler.exe` 同为该字节数 |
| SHA-256 | `9daa1d82bd36c85f61310473197d71f2d3f203281cc164cdbe96bd3331e65968` | `Get-FileHash artifacts/SimpleDoppler.exe -Algorithm SHA256` |
| 中间产物 | `OUT/build/F4HWN-Doppler-Tool/` | `Analysis-00.toc` 426,472 B（11:09:43）、`F4HWN-Doppler-Tool.pkg` 28,438,826 B、`PYZ-00.pyz` 6,668,219 B、`base_library.zip` 1,409,329 B |

自己核对打得对不对：

```
powershell -c "(Get-FileHash .\OUT\dist\F4HWN-Doppler-Tool.exe -Algorithm SHA256).Hash.ToLower(); (Get-Item .\OUT\dist\F4HWN-Doppler-Tool.exe).Length"
```
哈希和字节数与上表一致，就是同一份包；不一致说明源码或依赖变了，别拿旧哈希当验收。

大小构成：打进包的图片资源只有 `sat_pics/` 6 个文件 **20,465 B** + `ico/` 5 个文件 **30,074 B**，加起来 50 KB 量级；27.4 MiB 主要是 CPython 运行时 + numpy + sgp4。旧文档写的「约 34 MB（含 Pillow 与 numpy）」两处都不对：体积是旧包（34,883,445 B）的数，且 `doppler_tool.py:11-25` 的 import 段里没有 PIL。

## 2 spec 里到底写了什么

`pctool/app/SimpleDoppler.spec` 全文 50 行，关键就这几处：

| 行 | 内容 | 作用 |
|---|---|---|
| `:5` | `APP = os.path.abspath(SPECPATH)` | spec 所在目录（= `pctool/app`）为基准，路径都不写死绝对路径 |
| `:6` | `ROOT` 往上两级 | 用来取仓库里的 `data/amateur_allow.json` |
| `Analysis([doppler_tool.py], pathex=[APP], ...)` | 入口脚本只有一个 | 就是 GUI 主程序 |
| `datas` | `sat_pics` → `sat_pics`、`app.ico` → `.`、`ico` → `ico`、`lang_en.json` → `.`、`builtin_tle.json` → `.`、`ROOT/data/amateur_allow.json` → `.` | 六项资源，源和目标都按 `SPECPATH` 解析 |
| `:20` | `hiddenimports=['sgp4.api','serial','serial.tools.list_ports']` | 三个动态导入，不点名就会在别人机器上 `ModuleNotFoundError` |
| `:49` | `EXE(name='F4HWN-Doppler-Tool', debug=False, strip=False, upx=True, runtime_tmpdir=None, console=False, icon=APP/app.ico)` | 名字、无控制台窗口、图标 |

**单文件是这么来的**：spec 里没有 `COLLECT()` 那一段，`EXE()` 直接收 `Analysis` 的 binaries+datas —— 这就是 PyInstaller 单文件布局。所以命令行**不要**再叠 `--onefile`/`--windowed`/`--name`：那些值 spec 里已经写定了，重复给会和 spec 打架。同理资源走 `datas`，不要再用 `--add-data`。

`upx=True` 只在机器上装了 UPX 时生效，没装 PyInstaller 会跳过压缩、不报错——所以别拿「压缩率变了」当成打包失败的信号，看第 1 节的字节数。

## 3 程序自己怎么区分「源码跑」和「exe 跑」

`doppler_tool.py:34-42`：

- 资源目录 `RES_DIR`：冻结后取 `sys._MEIPASS`（PyInstaller 的解包临时目录）；源码跑取脚本目录。
- 数据目录 `DATA_DIR`：冻结后是 `%LOCALAPPDATA%\DopplerPass`；源码跑就用脚本目录（配置文件就落在 `pctool/app/` 下，跟 `doppler_tool.json` 同处）。
- `:29` 的注释解释了为什么这么分：单文件模式每次启动都解到**随机命名**的临时目录，把配置写那儿等于每次重来。
- 依赖这个分家的还有两处：`i18n.py:22` 读语言包、`sat_freq.py:703` 读频点数据（exe 里读不到 `数据/sat_freq.json`，用打包进来的副本）。

所以：**exe 版的数据目录是 `%LOCALAPPDATA%\DopplerPass`，不是 `F4HWN-Doppler-Tool`**。旧文档写的后者是错的。

## 4 两个坑（按你现在用的形式分）

**用 spec 打（第 0 节）**：资源路径全部由 `SPECPATH` 解析（`:5`），不会出现「找不到 sat_pics」；`--distpath`/`--workpath` 都放在 `pctool/app/OUT/` 下，别把中间产物丢进仓库根。

**不用 spec、自己拼命令行才有的坑**（历史记录，本仓库现在不用这种方式）：
- `--add-data` 的源路径必须是 Windows 绝对路径。写 `sat_pics;sat_pics` 会按 `--specpath` 去解析，报 `Unable to find ...\sat_pics`。
- 某些受限环境里单文件 exe 起不来，是解包时 `TMP`/`TEMP` 指到了写不进去的目录；把 `TMP`/`TEMP` 指到工作区外再跑就能起。这条没有本轮实测记录，标 **[待确认]**：确认方法＝把 `TMP` 指到一个不存在的路径，双击 exe，看 `%LOCALAPPDATA%\DopplerPass\logs\pc-*.log` 里有没有 `start` 行。

## 5 发给别人前的验收（三个判据，都可查）

1. **窗口标题**：`简单多普勒 · 写表`（`doppler_tool.py:974` / `:1134` `self.title(tr("{app} · 写表"))`），顶栏显示 `简单多普勒  v2.1.2`（`:1230`）。
   旧文档写的「多普勒过境表 · BG0FPJ」在代码里不存在，已删。
2. **启动日志**：`%LOCALAPPDATA%\DopplerPass\logs\pc-YYYYMMDD.log` 里有 `start` 行（`doppler_tool.py:2876-2878`）：
   ```
   start 简单多普勒 v2.1.2 BG0FPJ · F4HWN SSTV · 打包=True · py=<版本> · 数据目录=C:\Users\<你>\AppData\Local\DopplerPass
   ```
   **没有 start 行 = 进程根本没起来**（这个日志是故意在启动第一句写的，`doppler_tool.py:2869-2873` 的注释说明了原因）；紧接着的 traceback 就是崩溃原因。
3. **任务栏图标归属**：进程显式声明 AppUserModelID `BG0FPJ.SimpleDoppler.PC`（`doppler_tool.py:2881-2885`）。不给的话 Windows 把窗口归到解包器名下，图标退回默认。

## 6 历史记录（不是现状，别照抄数字）

2026-11-01 17:52 那一版的重打记录：

| 产物 | 字节 | md5 |
|---|---|---|
| exe | 34,883,445 | `fa1c14fd418e111e4b08373c253efedb` |
| bin（固件） | 106,480 | `8c31eb1e7495aafba156be5aab79349e` |
| zip | 34,617,748 | `31519dae1e68a3560ca296f7611735b6` |

对照现状的差异（都以现值为准）：
- exe 从 34,883,445 B 降到 **28,764,458 B**；
- 固件 bin 从 106,480 B 变为 **127,462 B**（gate 快照 `shared/devloop/evidence/gate-2026-11-28_130853/summary.tsv` 第 1 行，rc=0）；
- `artifacts/` 里现在只有 `SimpleDoppler.exe`，**没有 zip**；
- 桌面上曾经叫 `无线电\DopplerPass.exe` —— 这是发到哪的部署习惯，与打包配置无关。

## 7 [待确认]

| 项 | 怎么才能确认 |
|---|---|
| 本轮 11:09 那次构建用的确切命令行 | 没有留下命令记录。重新按第 0 节跑一遍，比对 `OUT/dist/F4HWN-Doppler-Tool.exe` 的字节数与第 1 节是否一致（一致即等价） |
| 目标机器上无 Python 也能跑 | 在一台没装 Python 的 Windows 上双击，按第 5 节三条判据验；`start` 行的 `py=` 会是解包器自带的版本 |
| UPX 是否真的压过 | `upx --version` 存在与否；对比装了/没装 UPX 两次的字节数差异 |
