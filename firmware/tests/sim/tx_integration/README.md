# 发射准入集成检查

从仓库根运行：

```bash
bash firmware/tests/sim/build.sh all
python firmware/tests/sim/tx_integration/verify_tx.py
```

需要已配置的 Fusion 构建目录（compile_commands.json）、Zig 以及上一步生成的 table_sim.bin。
可用 ZIG 环境变量指定 zig 可执行文件。生成的 C 文件与可执行文件落在 sim/out/tx-integration，不进入 Git。

此检查从当前源码提取 RADIO_SelectCurrentVfo、RADIO_PrepareTX、APP_EndTransmission 和 APP_HandleEndTransmission，
与多普勒代码、真实频率限制实现及宿主硬件桩一起编译。31 个断言覆盖电量、忙锁、频段限制、调制方式、
串口配置期间拒发，以及双守候通道选择和松键后的尾音延时。末行 TX PROBE fail=0，退出码 0 表示通过。

PA 及音频硬件由桩模拟，不能代替射频测量。原脚本来自本项目 2026-12-29 的临时集成检查；本次只迁移路径，保留断言。
