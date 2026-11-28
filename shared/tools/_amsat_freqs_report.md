# AMSAT 频率页体检（生成：2026-11-13 23:30:21）

> **时点提示（2026-11-28 13:28 补）**：这是 2026-11-13 23:30 的一次只读体检，数字是那天抓 6 个 AMSAT 页的结果，之后数据已变 —— 现行真源 `data/sat_freq.json` 实测 210 颗、`data/amateur_allow.json` 的 `keep` 227 颗、App 资产 `app/app/src/main/assets/freqs.json` 225 颗。本文里的 76 星 / 95 颗 / 222 颗只能当历史对照，别当现状引用。
> **给谁看**：要补频率表的人。**怎么用**：§抓取状态看哪页拿到了，分类表看 16 条可补 / 1 条不一致（AO-123，NORAD 61781）；下文每一行都写了来源页。

`tools/fetch_amsat_freqs.py` 的产物。**只报告，不改表**：
`数据/sat_freq.json` / `数据/amateur_allow.json` / `sat_freq.py` 一字节未动。

## 抓取状态

| 页面 | 模式 | 来源 | 解析出的频率行 |
|---|---|---|---|
| live-fm-satellites | FM 中继 | 联网 200 | 9 |
| live-linear-satellites | 线性 | 联网 200 | 8 |
| live-digipeater-satellites | 数字中继 | 联网 200 | 13 |
| image-transmitting-satellites | 图像/SSTV | 联网 200 | 26 |
| live-miscellaneous-mode-satellites | 其他模式 | 联网 200 | 10 |
| upcoming-satellites | 待入轨 | 联网 200 | 20 |

去重后星数：76；星历缓存别名数：17900；本地频点表：95 颗；白名单：222 颗

## 一、能补：有权威频率 + 本地有星历 + 落在业余段（16 颗）


|星|NORAD|星历里的名字|模式|业余频点 (MHz)|在白名单?|
|---|---|---|---|---|---|
|CANVAS|68635|CANVAS|待入轨|437.250|是|
|HC1PX(GALAPAGOS-UTE-SWSU)|67279|GALAPAGOS-UTE-SWSU|图像/SSTV|437.050|是|
|IO-86(LAPAN-A2)|40931|IO-86|FM 中继+数字中继+图像/SSTV+图像/SSTV|145.825 / 145.880 / 435.880|否（pending）|
|KNACKSAT-2|67683|KNACKSAT-2|数字中继|145.825|是|
|KOSTKA|69935|KOSTKA|数字中继|436.870|否（pending）|
|Lilium-4|71922|LILIUM-4|待入轨|145.825 / 145.980 / 435.250|否（pending）|
|QO-100 (Es’hail-2/P4A)S/x Non-Inverting Analog|43700|QO-100|线性|2400.000 / 2400.500 / 2409.500 / 10489.500 / 10490.000 / 10491.000 / 10499.000|是|
|RS27S(UTMN-2)|57203|UTMN 2 (RS27S)|图像/SSTV|436.125|是|
|RS57S(Monitor-4)|57182|MONITOR-4 (RS57S)|图像/SSTV|436.080|是|
|RS58S(Monitor-3)|57180|MONITOR-3 (RS58S)|图像/SSTV|435.290|是|
|RS61S(239Alferov)|64881|239ALFEROV (RS61S)|图像/SSTV|436.270|是|
|RS83S(Lobachevsky)|67284|LOBACHEVSKY (RS83S)|图像/SSTV+图像/SSTV|436.320|否（pending）|
|RS90S(Luca)|67287|LUCA (RS90S)|图像/SSTV|437.180|否（pending）|
|RS92S2(Geoscan-2)|64890|GEOSCAN 2 (RS92S2)|图像/SSTV|436.160|是|
|RS92S4(Geoscan-4)|64892|GEOSCAN 4 (RS92S4)|图像/SSTV|435.335|是|
|RS92S5(Geoscan-5)|64891|GEOSCAN 5 (RS92S5)|图像/SSTV|436.660|是|

## 二、已有频点且与 AMSAT 一致（25 颗）

不用动。

## 三、已有频点但与 AMSAT 不一致（1 颗，阈值 15 kHz）


|星|NORAD|本地下行|AMSAT|差 (kHz)|
|---|---|---|---|---|
|AO-123(ASRTU-1 or RS64S)|61781|435.400|436.210|810|

## 四、有频率但本地没星历（24 颗）—— 补了也算不出过境


|星|模式|频点 (MHz)|
|---|---|---|
|AO-129(Erminaz-2U)|数字中继|435.900|
|AO-7 Mode AV/a Non-Inverting Analog|线性|29.400 / 29.500 / 29.502 / 145.850 / 145.950|
|AO-7 Mode BU/v Inverting Analog|线性|29.502 / 145.925 / 145.975 / 432.125 / 432.175|
|BY70-4|图像/SSTV|437.443|
|BY70-8FM Transponder|待入轨|145.950 / 145.965 / 435.950|
|CAS-7A|待入轨|21.245 / 21.275 / 21.312 / 21.328 / 29.435 / 29.465 / 145.865 / 145.895 / 145.950 / 435.358 / 435.373 / 435.385 / 435.415 / 435.430 / 435.455 / 435.480 / 10460.000|
|CAS-7CFM transponder|待入轨|145.900 / 435.690 / 435.715|
|CAS-8A|待入轨|145.805 / 145.835 / 435.510 / 435.540 / 435.575 / 435.735 / 2405.100 / 2405.300|
|CAS-8B|待入轨|145.840 / 145.870 / 435.580 / 435.595 / 435.625 / 435.750 / 2405.100 / 2405.300|
|CAS-8C|待入轨|145.840 / 145.870 / 435.585 / 435.595 / 435.625 / 435.775 / 2405.300|
|CAS-8D|待入轨|145.910 / 145.940 / 435.590 / 435.665 / 435.695 / 435.800 / 2405.300|
|CRAC-01FM Transponder|待入轨|145.980 / 145.995 / 435.900|
|CSSARCU/v FM|待入轨|145.985 / 435.075|
|CSSARCV/u FM|待入轨|145.875 / 436.510|
|Foresail-1p|数字中继|437.125|
|INCA-2|待入轨|145.900 / 437.125|
|JAMX01|图像/SSTV|435.175|
|PARUS-T2|待入轨|145.825 / 145.980 / 435.250|
|REALOP|待入轨|145.860 / 145.890 / 435.750 / 435.760 / 435.790|
|RIDU-Sat 1|待入轨|145.825 / 145.925|
|RS-44V/u Inverting Analog|线性|145.935 / 145.995 / 435.605 / 435.610 / 435.670|
|RS59S(Horizon)|图像/SSTV|435.431|
|RS66S(HyperView-1G)|图像/SSTV|436.540|
|UNNE-1B(HADES-E2)|待入轨|145.925 / 436.888|

## 五、频率不在业余段（9 颗）—— 要进表得先决定要不要开例外


|星|NORAD|频点 (MHz)|
|---|---|---|
|BALKAN-1|62611|401.360|
|EMISAR|68427|401.334|
|Flamingo-1|67391|401.050|
|OPTISAT|68418|400.358|
|OTP-2|63235|400.500|
|Out of the Box|68428|402.360|
|Replicator-2|69927|400.500|
|T.MicroSat-1|66766|401.025|
|T.MicroSat-2|68433|401.025|

## 六、别名撞多个 NORAD，没敢绑（1 颗）


|星|原因|
|---|---|
|ISS|别名对上了 9 个 NORAD|

## 怎么用这份报告

1. 第一节逐颗核对 AMSAT 页面原文，确认没抓错行；
2. 认可的把 `数据/amateur_allow.json` 的 `pending_add` 挪进 `keep`（或直接加进 `keep`）；
3. 频点写进 `数据/sat_freq.json`（真源），再 `python PC工具/多普勒工具/embed_transponders.py --write`
   重生成 `sat_freq.py` 里的内嵌块，然后 `bash PC工具/多普勒工具/verify_all.sh --fast`；
4. 第三节的漂移是**现有表可能要改**的信号，优先级高于补新星。
