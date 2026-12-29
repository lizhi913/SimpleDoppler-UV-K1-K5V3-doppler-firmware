# SimpleDoppler 4.0.0 发布清单

整理日期：2026-12-29（Asia/Shanghai）
基座：F4HWN Fusion v7.0.0；项目标识 SimpleDoppler V4；PC 工具 4.0.0。
表格式 v6，读取兼容下限 v5；表区 0x1BA000..0x1CA000；串口协议 7。

## 文件

| 文件 | 字节 | 构建时间（UTC+08:00） |
|---|---:|---|
| SimpleDoppler-4.0.0-firmware-full.bin | 128,886 | 2026-12-29T22:03:57.312528+08:00 |
| SimpleDoppler-4.0.0-firmware-image.bin | 119,680 | 2026-12-29T22:03:57.248717+08:00 |
| SimpleDoppler-4.0.0-firmware-assets.bin | 9,190 | 2026-12-29T22:03:57.311004+08:00 |
| SimpleDoppler.exe | 63,120,947 | 2026-12-29T22:19:31.497267+08:00 |

## SHA-256

```text
cba4381a22c7cf16a31bbf10ece6a10fad47c1d955521483e5e5d04808a1651e  SimpleDoppler-4.0.0-firmware-full.bin
01bb7abe47c17689e347ee02a207aab50ce08282ae66011cc20e6e5d1ff805ad  SimpleDoppler-4.0.0-firmware-image.bin
4ea42376ef04f4fb8f480da3fca0556e0f0cc7ece64f189cbd34d8f9fe3cdd70  SimpleDoppler-4.0.0-firmware-assets.bin
09407c16304cc24cf961991e2d01465204240b053567ba0e74ba8d29544a25ee  SimpleDoppler.exe
```

## 本轮检查

| 检查 | 结果 |
|---|---|
| Fusion 构建 | 退出码 0；image 119,680 B，资源包 9,190 B |
| 资源与合并包 | FWA1 头、资源 CRC、ELF build-id、FWAT 尾部及整包 CRC 一致 |
| 固件仿真 | 271 项通过，0 失败，1 跳过 |
| 发射准入集成检查 | 31 项通过，TX PROBE fail=0 |
| 反向验证 | 红 20 + 静态红 2，弃用 5，失败 0 |
| PC 快速回归 | 退出码 0；14 层中 11 层通过、2 层告警、1 层按 --fast 跳过 |
| PC 选星交互 | 13 项通过，已接入快速回归第 12 层 |
| Windows 单文件程序 | 打包成功；隔离配置目录后台启动 12 秒，日志显示 v4.0.0，无 Traceback |

固件 image 上限 120,832 B，剩余 1,152 B；RAM 链接占用 13,632 B / 16,384 B。
PC 告警保留原样：v5 旧表兼容跨度需人工复核；目录里有 3 条频点超出手台接收范围。
本轮没有执行安卓构建、串口写表或射频测量。用户对先前测试构建反馈“差不多了”，没有提供逐项仪表测量记录。
长按发射时的屏显与实际发射频率一致性、仿真亚音表差异和部分亚音组合仍待专项验证。

## 烧录

- full.bin 是带 FWA1/FWAT 资源的合并包，用支持该格式的工具（例如 UV Studio）。
- 多系统槽位使用 image.bin + 同批 assets.bin，成对写入同一目标槽。
- 保留槽 0 主系统，选择非当前运行槽；image 单刷缺少资源可能黑屏。
- 旧版文件继续保留；本目录文件是 4.0 的对应产物，SHA256SUMS.txt 可复核。

名称统一复核：产品名在中英文界面均为 SimpleDoppler；Qt 交互 13 项与双语检查通过，重打包后的 SimpleDoppler.exe 启动检查通过。
