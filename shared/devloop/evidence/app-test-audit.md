# app 测试审计 —— "永远为绿"判定扫描

> **给谁看**：以为「App 测试全绿就等于能用」的人。**解决什么**：查「这套测试能不能变红」，并列出 4 条曾经吃掉失败信号的路径。**怎么用**：结论摘要拿现状，§2/§4 查每条修法，§5 是仍开的风险。

## 结论摘要（2026-11-28 13:28 复核）

- **现在能红**：反向对照探针 `TmpRedProbeTest` 实测 206 用例 / 1 failed、`verify_exit=1`（探针已删，见 §4.5）——套件对失败敏感，不是永远绿。
- **4 条假绿路径已堵**：旧 `app/verify.sh:60` 用管道加 `|| true` 吃掉 gradle 退出码等四条，现在各有独立退出码 `NO_XML=10` / `STALE_XML=11` / `ZERO_TESTS=12` / `BROKEN_XML=13`（§2）。
- **现状数字**（与 `gate-2026-11-28_130853/summary.tsv` 一致）：32 套件 / 205 用例 / fail=0 / errors=0 / skip=4；APK `app/app/build/outputs/apk/debug/app-debug.apk` 18,625,050 B；本轮 `bash app/verify.sh --build` rc=0。
- **4 个 skip 全落在白名单**：`gate.sh:26-30` 的 sstv-assume 一条（4 次），证据在 `app/app/build/test-results/testDebugUnitTest/TEST-*Sstv*.xml` 的 `<skipped`。
- **仍开的风险 3 条**见 §5（要真机或真数据才能证伪）。

---

## 过程记录（审计当天原文）

分支 exp/paste-63-doppler（app/ 是子模块）。审的是"这些测试能不能变红"，不是"它们跑不跑得过"。
最后一次完整跑法：`cd app && ./build.bat cleanTestDebugUnitTest testDebugUnitTest --no-build-cache`
→ **exit=0，32 套件 / 205 用例 / 0 failures / 0 errors / 4 skipped**（之前 178，本轮 +27）。
APK：`./build.bat assembleDebug` → exit=0，`app/build/outputs/apk/debug/app-debug.apk` = **18,625,050 B**。

## 1. 结论表

| # | 检查项 | 结论 | 证据 |
|---|---|---|---|
| 1 | 金样本比对是否同源 | 不是。期望值来自 `tools/gen_golden.py` 产物，Android 侧重新构表再比 | GoldenTableTest.kt:96-120 |
| 2 | 金样本比对能不能被证伪 | **之前不能**。已新增反向对照：改一个字节必须红 | GoldenTableTest.kt:210-262（:220 起）；基线断言 :226 |
| 3 | TSV 期望值是不是从实现拄的 | 不是，但 **az 列之前根本不读**（隐式 0）→ 正式支持第 7 列前向兼容 | GoldenTableTest.kt:62-78（:77） |
| 4 | v6 金样本能不能盯 az 布线 | **不能**：159 个样点的 az 两字节全是 00，TSV 与 v5 的 md5 相同 → 新增独立读点与变异用例兜底 | TableParserToleranceTest.kt:84-104（按偏移 6..7 读 u16）；GoldenTableTest.kt:230-241 |
| 5 | V6TableRoundTripTest 写侧是否有真判据 | 有（直接读原始字节偏移）；但 :64-80 的 pass.points==e.points 是对称式比较，构表/解析可对称错 | V6TableRoundTripTest.kt:40-61、:64-80 |
| 6 | DemoLinkTest 有无吞断言 | 未发现。`catch(e: Exception)` 不吞 `fail()` 抛的 AssertionError | DemoLinkTest.kt:91-102、:33-44 |
| 7 | assumeTrue 假绿风险 | 存在 5 处（素材缺失即 skip，CI 不会红），仅记录 | SstvEngineTest.kt:30,38；SstvEndToEndTest.kt:68,102,121 |
| 8 | cart.txt 容忍矩阵是否有漏 | 有：`coerceIn(0,359)` 把圆拉成线，且解析逻辑混在 Cart.kt 里无法单测 → 抽成 CartText + normAz 取模 | CartText.kt；TableFormat.kt normAz；TableParser.kt:122 |
| 9 | verify.sh 有无"工具不在就静默过" | **四条假绿路径**（见 §2），已重写 | verify.sh:1-186 |

## 2. verify.sh 的假绿路径（旧版，已修）

| 旧行为 | 为何会假绿 | 新行为 |
|---|---|---|
| `:60` `g testDebugUnitTest --rerun 2>&1 | grep ... || true` | 用 `| grep` 吃掉 gradle 退出码，再靠 `:62` 第二次跑 | 单次跑 + 保存退出码，非 0 直接 `note_fail`（:108-115） |
| `:64-68` assembleDebug 失败不进 fail | 没 APK 也会打"全绿" | 记录 `BUILD_RC`，非 0 或 APK 不存在都报（:171-178） |
| `:70-73` 失败时打报告路径 | 目录可能不存在，人以为测试跑了 | 先 `-d` 判存在，不在就直说"测试没跑起来" |
| 从不看 XML | UP-TO-DATE 复用上一轮绿结果也算过 | 新增 XML 校验：套件/用例计数、时间戳新鲜度、XML 可解析（:118-160） |

每种失败码都有独立语义：`NO_XML`(10) / `STALE_XML`(11) / `ZERO_TESTS`(12) / `BROKEN_XML`(13)，块末 `case $?` 逐个译成人话。

## 3. 容错矩阵（cart.txt 写读 + 表格式分派）

| 输入 / 情形 | 期望行为 | 用例 |
|---|---|---|
| 4 字段样点（老文件） | az=0，保留点 | CartTextTest.kt:73 |
| 5 字段样点 | 第 5 个字段当 az | CartTextTest.kt:63-71 |
| ≥6 字段 | 多余字段忽略，不整条丢 | CartTextTest.kt:89 |
| 3 字段 / 截断 | 丢该点，不补 0 值 | CartTextTest.kt:80 |
| az 越界 360 / -10 / 725 | 取模：0 / 350 / 5 | CartTextTest.kt:95 |
| az 非数字 | 该点 az=0，点保留 | CartTextTest.kt:105 |
| 前 4 字段坏 | 丢该点 | CartTextTest.kt:111 |
| 整行只剩 1 个点 | 整趟丢（固件 pts<2 也读不出） | CartTextTest.kt:124 |
| 行不存在点 | 丢该行 | CartTextTest.kt:118 |
| norad 不在名单 | 丢 | CartTextTest.kt:131 |
| azAosDeg 坏 | 保贿，azAos=0.0 | CartTextTest.kt:137 |
| 空行 / CRLF / 尾分号 | 无害 | CartTextTest.kt:144 |
| ver=5 表（6 B 样点、BASE_V5） | 6 B 解析、az 全 0、dataOff=0x162000+0x1000、不报错 | TableParserToleranceTest.kt:106-130 |
| ver=4 / ver=7 | validate 报版本错 | TableParserToleranceTest.kt:132-145 |
| az u16 = 360 / 65535 | 取模 0 / 15 | TableParserToleranceTest.kt:96 |
| 截断样点区 | points 空 + validate 报 partial | TableParserToleranceTest.kt:151 |
| count=0 / magic 坏 / data_off 指表头 | parse null 或 validate 报 | TableParserToleranceTest.kt:158-186 |

## 4. 已修清单

| 文件 | 位置 | 改了什么 |
|---|---|---|
| app/app/src/main/java/com/f4hwn/doppler2/protocol/TableFormat.kt | `fun normAz` | az 统一取模（原 `coerceIn(0,359)` 把 360 变 359、-10 变 0） |
| app/app/src/main/java/com/f4hwn/doppler2/data/CartText.kt | 全文件 | cart.txt 编/解码抽出来（原在 Cart.kt 内部，不可单测），字段矩阵写成常量 |
| app/app/src/main/java/com/f4hwn/doppler2/data/Cart.kt | save/restore | 改成调 CartText.encode/decode |
| app/app/src/main/java/com/f4hwn/doppler2/protocol/TableParser.kt | :122 | 读 az 改用 `TableFormat.normAz` |
| app/verify.sh | 全文件 | 四条假绿路径堵上，加 XML 数量/新鲜度/报告目录校验 |
| app/app/src/test/.../protocol/GoldenTableTest.kt | :77、:220-262 | TSV 支持第 7 列 az；新增 `corruptedGoldenMustBeRejected`（az 字节 / data_off / 卫星名 三处变异，含基线断言） |
| app/app/src/test/.../protocol/TableParserToleranceTest.kt | 新文件 12 例 | 样点宽度分派、az 偏移与取模、ver 4/7、截断、count=0、magic/data_off |
| app/app/src/test/.../data/CartTextTest.kt | 新文件 14 例 | 上表容错矩阵逐格 |

注意：本轮直到编译时才发现两处用例自身写错（dur=3600 越固件上限、只剩 1 个好点的整趟会被 pts<2 丢）—— 这两处正好说明断言在真检查行为，不是写完就绿。

## 4.5 反向对照（证明 verify.sh 会红）

为了证明"非 0 退出"不是口号，临时加了一个故意失败的探针 `TmpRedProbeTest.deliberatelyRed`（`assertEquals(1, 2)`），跑
`bash app/verify.sh`，实测输出：

```
com.f4hwn.doppler2.protocol.TmpRedProbeTest > deliberatelyRed FAILED
206 tests completed, 1 failed, 4 skipped
   套件 33 / 用例 206 / 失败 1 / 错误 0 / 跳过 4
  ✗ XML 里有用例失败/报错（见下面报告）
== 失败
verify_exit=1
```

探针已删除，随后重跑回绿（上面 §1 的 32/205/0 就是删后的数字）。旧版这个场景输出的是"全绿"——差别就在这里。

## 5. 知道但没改的风险

1. `assumeTrue` 五处：素材（SSTV wav）缺失时整例 skip，诚实但 CI 是假绿。要么把素材进库，要么把 skip 计入门槛。
2. v6 金样本 az 全 0：现在靠变异用例与偏移读点兜底，但"PC 一个真非零 az 的金样本"仍是最强判据。建议 gen_golden.py 选一飙 az 非零的样例。
3. V6TableRoundTripTest.kt:64-80 的 pass.points==e.points 是对称比较，建议同步改成「直接读原始字节偏移」（如 :40-61 那样）。
