# SimpleDoppler 4.0 · 离线追频固件与 PC 工具

> **给谁看**：想装来用、或想改代码的人。**解决什么**：装哪个文件、三端各自怎么跑、出问题先查什么。
> **怎么用**：只想用 → 看「装哪个」+「三端入口」；要改代码 → 先读 [HANDOFF.md](HANDOFF.md)。

## 这是什么

业余卫星过境只有几分钟，多普勒频移会把 FM 话音从清楚拖成噪声。常见做法是用电脑/蓝牙实时喂频率给电台，
本机实测会压灵敏度。本项目把计算**提前**：过境前在 PC 或手机里算好整趟频偏，写成表写进电台外部 flash，
电台按系统时钟推进过境并定期追频——通联时不用接电脑、不用蓝牙，也不碰静噪和音频通路。

- 固件基座：F4HWN v7.0.0 **Fusion**（多系统槽位），DOPPLER 页加在其上；另有一条 6.3 线固件供老用户。
- 表区：`0x1BA000..0x1CA000`（64 KiB），格式 v6（8 B/样点，含方位角），串口 proto 7。
- 三端同一份表格式，PC 与 App 都能写表；表写进去以后电台独立跑。
- 本项目代码主要由 AI 按作者（BG0FPJ）的规格编写，欢迎提 issue / PR。

<img width="1917" height="1008" alt="image" src="https://github.com/user-attachments/assets/9be64fc7-2620-4bbd-9be2-b5245aaa5054" />

## 装哪个

当前版本下载见 [GitHub Release 4.0.0](https://github.com/lizhi913/SimpleDoppler-UV-K1-K5V3-doppler-firmware/releases/tag/V4.0.0)；本地发布清单在 [artifacts/发布-V4.0.0](artifacts/发布-V4.0.0/)，完整变更见 [4.0 更新公告](docs/更新公告-V4.0.0.md)。

| 文件 | 大小 | 用途 |
|---|---:|---|
| SimpleDoppler.exe | 63,120,947 B | Windows PC 工具，双击运行 |
| SimpleDoppler-4.0.0-firmware-full.bin | 128,886 B | 支持 FWA1/FWAT 格式工具使用的固件与资源合并包 |
| SimpleDoppler-4.0.0-firmware-image.bin | 119,680 B | 多系统槽位镜像，必须与同批 assets 成对 |
| SimpleDoppler-4.0.0-firmware-assets.bin | 9,190 B | 同批资源包 |

保留槽 0 主系统，选择非当前运行槽。写表前建议读回原表备份。校验和、测试结果及限制见 [MANIFEST](artifacts/发布-V4.0.0/MANIFEST.md)。
旧版固件、PC 和安卓包保留在 [发布索引](artifacts/README.md)，文件不代表当前 4.0。

## 三端入口

### 固件（`firmware/`）

```bash
cmd.exe /c build_fw.bat          # 仓库根双击也行；产物 firmware/build/Fusion/f4hwn.fusion.{image,assets}.bin
cd firmware && cmake --fresh --preset Fusion && cmake --build --preset Fusion -j   # 等价手编
```

工具链：Arm GNU 14.2.1（在 PlatformIO 包里，`build_fw.bat` 自己找）。沙箱里也能编，见 HANDOFF 第 3 节。

### PC 工具（`pctool/`）

- 用户：下载 [SimpleDoppler.exe](https://github.com/lizhi913/SimpleDoppler-UV-K1-K5V3-doppler-firmware/releases/download/V4.0.0/SimpleDoppler.exe)，或下载 [PC 工具与公告压缩包](https://github.com/lizhi913/SimpleDoppler-UV-K1-K5V3-doppler-firmware/releases/download/V4.0.0/SimpleDoppler-4.0.0-PC.zip)。
- 开发：`python pctool/app/doppler_tool.py`；打包命令在 HANDOFF 第 3 节。
- 回归：`bash pctool/verify/verify_all.sh --fast`（14 层，11 层通过 / 2 层告警 / 1 层跳过；第 12 层含 13 项选星交互检查）。
- 版面：`pctool/scripts/打开排版器.bat` → 导出 JSON → `gen_layout.py` 同时写固件与 App。

### 安卓 App（`app/`，子仓库）

```bash
cd app && ./build.bat            # gradle --offline assembleDebug
python app/tools/deploy.py       # 装真机：别用 adb install（vivo 会弹确认页导致失败）
```

App 功能：卫星列表/过境表、天图（极坐标）、地图（星下点轨迹）、写表、SSTV 接收、设置。
界面由 JSON 版面驱动（设计空间 360×672，见 `LayoutDoc.kt:26/37`），作者用网页排版器排。

## 常见故障先查这几条

| 现象 | 先查 |
|---|---|
| 烧完黑屏 / 只有背光 | image 与 assets 是不是同批、成对烧进同一个槽 |
| 进 DOPPLER 页看不到表 | 表写在哪个地址：7.0 是 `0x1BA000`，6.3 是 `0x162000`，两代不通用；读 `0x0772` 版本串对不上就是写错线 |
| 电脑提示 `arm-none-eabi-gcc` 拒绝访问 | TMP 指到了系统 `%TEMP%`，改到仓库内 `.tmp/logs` |
| 仿真编不过 | 在仓库根跑 `bash firmware/tests/sim/build.sh all`，别在子目录里跑 |
| 排版跟固件对不上 | 跑 `python pctool/verify/verify_layout.py`；`doppler_layout.h` 是生成物，手改会被覆盖 |
| 手机装不上（vivo） | 用 `app/tools/deploy.py`，别用 `adb install` |
| 安卓构建报 `ClassNotFoundException` | 路径里有中文，换纯 ASCII 路径 |
| 同一个 bin 每次编 md5 都不一样 | 正常：镜像里编进了 `__DATE__`/`__TIME__`。认版本读 `0x0772`，别看 md5 |

## 数据怎么更新

卫星频点唯一真源 `data/sat_freq.json`（当前 210 颗，NORAD 编号为键）；业余卫星白名单 `data/amateur_allow.json`（keep 227）。
改完跑三条校验，`rc=0` 才算一致：

```bash
python shared/tools/build_amateur_allow.py --check
python pctool/scripts/gen_sat_freq.py --check
python pctool/scripts/embed_transponders.py --check
```

生成链会同时更新 App 的 `freqs.json`/`transponders.json` 与 PC 工具的内嵌副本。

## 想改代码

先读 [HANDOFF.md](HANDOFF.md)：地图、命令、角色分工、变更集流程、烧录闸门、禁止事项都在里面；
AI 接手的红线见 [AGENTS.md](AGENTS.md)。改动流程一句话：**先编译 → PC/仿真回归 → 绿了才谈烧录**。

## 许可与致谢

固件基于 F4HWN 的 GPL 授权发布，本仓库同样以 **GPL-3.0** 发布（见 [LICENSE](LICENSE)）。
上游、基线与本项目改了什么见 [CREDITS.md](CREDITS.md)。
