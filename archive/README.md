# archive/ —— 历史保真区

这里放的是**不可重建**或**只读参考**的历史资产。进库、不删、不在此处改代码。

| 目录 | 是什么 | 来源 | 为什么进库 |
|---|---|---|---|
| `firmware-7.0.0-base/` | 上游官方 7.0.0 基座源码（F4HWN Fusion 定制版） | `_park/固件源码/uv-k1-k5v3-firmware-custom-7.0.0` | 无独立 git；`firmware/` 是在它上面加多普勒页的结果，出问题要能对比原始实现 |
| `firmware-6.3.0/` | 上一代基线（6.3.0，多普勒页已加） | `_park/固件源码/uvk1-v6.3.0` | 无独立 git；与 `firmware/App/app/doppler.c` 差约 2,527 行，是行为合并的唯一参考 |
| `coast/` | 海岸线数据 `coast*.bin` | `_park/ne` | 地图功能的资源文件，不是构建产物 |
| `snapshot-2026-11-12/` | 2026-11-12 整理时的整仓快照（tar.gz，226 MB）+ 当时的未提交清单与 diff-stat | `_park/归档-2026-11-12` | 那次整理前的唯一现场，用来回溯“当时哪些改动没提交” |

## 未进库的部分（可重建，不算丢失）

- 两棵固件树里的 `**/.gobj/`（编译中间产物）与任何 `build/` —— 被根 `.gitignore` 排除，`cmake --fresh --preset Fusion` 可重建；
- `App排版器-node_modules/`（74 MB npm 依赖）—— `npm i` 可重建，未导入。

## 恢复方式

```bash
# 取回 6.3 的某个文件
git show HEAD:archive/firmware-6.3.0/App/app/doppler.c > /tmp/doppler-6.3.c
# 展开 2026-11-12 快照
tar -xzf archive/snapshot-2026-11-12/多普勒-快照.tar.gz -C /some/where
```

## 纪律

- 这里**只追加不改写**：新归档另建目录，并在上表加一行。
- 禁止在此目录内执行 `git rm`、重命名或格式化。
- 合并 6.3 的工作结束后，`firmware-6.3.0/` 仍保留（成本 97 MB，换掉一次性丢失风险）。
