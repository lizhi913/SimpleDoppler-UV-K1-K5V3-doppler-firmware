# AMSAT 业余性审计 — freqs.json 1071 颗删除清单

## 导读（2026-11-28 13:28 补，原文一字未删）

**这是什么**：2026-11-11 对 AMSAT 官方 9 个页面做的一次「这颗星到底是不是业余卫星」判定，产出 1071 颗的 keep（留）/ drop（删）清单。生成后没有动过项目代码和数据表。

**给谁看 / 怎么用**：要按 NORAD 判某颗星该不该留 —— 查 §3（keep 222 颗）与 §4（drop 849 颗）；要查频率对不对 —— 查 §6 双源交叉；要人工拍板的 3 条 —— 查 §5；判定口径与证据优先级 —— 查 §1。

**条数核算（2026-11-28 13:28 实测复核，不是照抄原文）**：

| 原文的说法 | 复核结果 | 依据 |
|---|---|---|
| 1071 = keep 222 + drop 849 + unknown 0 | **对** | §3 表行数 222、§4 表行数 849（逐行数表）；drop 七类 46+15+533+41+145+45+24 = 849 |
| 频率交叉 一致 33 / 可疑 5 / 冲突 184（数值 3 + 缺失 181） | **对**（33+5+3+181 = 222） | §6 汇总表在第 1161–1164 行 |
| §6 明细覆盖全部 222 颗 | **不对** | §6 只有 可疑 5 + 冲突 3 + 缺失 181 = 189 行明细，「一致 33」只有数字、没有逐条清单（第 1157–1369 行） |
| 「210 颗」与「110 颗」哪个对 | **210 对** | `data/sat_freq.json` 实测 210 颗（数 `sats` 键）；110 是旧交接文本的时点值，见 `shared/devloop/evidence/handoff-diff.md` 第 17 条 |

**三套数字别混**（口径完全不同）：1071 = 审计输入的 AMSAT 号码池；210 = `data/sat_freq.json` 现行星数；225 = App 资产 `app/app/src/main/assets/freqs.json` 星数；227 = `data/amateur_allow.json` 的 `keep` 白名单条数（另有 `unverified` 181 条、`pending_add` 0 条）。引用现状就引 210/225/227，引 1071 必须说明是审计输入。

**哪些是推测**：①§6.3 那 181 条只表示「AMSAT 当前在役页里没收录这颗星的频率」，不等于这颗星没有频率；②drop 分类有兜底成分（第 16 行的兜底规则：400–403 MHz 与 ≥1200 MHz 判商业通信，其余 unknown），drop 名单的类别标签要按证据列回看，别当最终定性；③「一致 33」没有明细，无法逐条复核 —— 要确认得重跑生成脚本（脚本与原始抓取 JSON 的当前路径 [待确认]，查法：在 `shared/tools/` 下找生成该清单的 .py 与同名 .json）。

---


生成时间：2026-11-11 01:15:13 +0800　只读侦察，未改动任何项目代码。

## 0. 结论

- **keep 222 / drop 849 / unknown 0**，合计 1071 颗。
- drop 分类：气象 46、导航 15、商业通信 533、军事 41、科学载荷 145、教育非业余 45、其他 24。
- 频率交叉（仅 keep）：**一致 33 / 可疑 5 / 冲突 184**（其中数值冲突 3、AMSAT 无该星频率 181）。
- keep 证据分布：local_norad 72、designator 13、amsat 41、amateur_band 95、keep_override 1。

## 1. 判定口径

按卫星身份判业余性，不按频段：①AMSAT 官方业余卫星页/OSCAR 编号表出现；②项目自定业余真源 数据/sat_freq.json 收录；③名字含 OSCAR/RS 系列编号；④下行落在 IARU 业余卫星分配段且无商业/气象/导航/军事/科学载荷身份。判非业余只落 7 类：气象/导航/商业通信/军事/科学载荷/教育非业余/其他。

证据优先级（命中即停）：AMSAT 页命中 → 项目真源 NORAD 命中 → 项目真源名字命中 → 家族分类(判 drop) → OSCAR/RS 编号 → 下行落业余段 → 兜底(400–403 MHz 与 ≥1200 MHz 判商业通信，其余 unknown)。

反向保护：凡在 `数据/sat_freq.json` 中且 source=manual 的星，一律不写进逐名覆盖表，避免删掉操作员自己维护的业余星（GOMX-1、CURIUM ONE 曾因此被误删，已回退）。

## 2. 来源与抓取时间

| URL | 抓取时间 (+08:00) | 用途 |
|---|---|---|
| https://www.amsat.org/live-fm-satellites/ | 2026-11-11 01:01:27 +08:00 | FM 转发器频率表（页面标注 Updated October 31, 2026） |
| https://www.amsat.org/live-linear-satellites/ | 2026-11-11 01:01:29 +08:00 | 线性转发器频率表 |
| https://www.amsat.org/live-digipeater-satellites/ | 2026-11-11 01:01:32 +08:00 | 数字中继频率表 |
| https://www.amsat.org/image-transmitting-satellites/ | 2026-11-11 01:01:35 +08:00 | SSTV/SSDV 图像下行频率表 |
| https://www.amsat.org/live-miscellaneous-mode-satellites/ | 2026-11-11 01:01:38 +08:00 | 其他模式（400–402 MHz 等）频率表 |
| https://www.amsat.org/upcoming-satellites/ | 2026-11-11 01:01:41 +08:00 | 在研/待发射卫星频率表 |
| https://www.amsat.org/orbiting-satellites-carrying-amateur-radio/ | 2026-11-11 01:01:44 +08:00 | OSCAR 1–128 编号全表（含发射日期/责任组织） |
| https://www.amsat.org/status/ | 2026-11-11 01:00:47 +08:00 | 卫星状态页（在通联/在轨状态） |
| https://www.amsat.org/amateur-satellite-index | 2026-11-11 01:01:46 +08:00 | 业余卫星索引页（备用交叉） |
| https://www.amsat.org/two-way-satellites/ | 2026-11-11 01:00:42 +08:00 | unavailable — 页面已于 2025-05-28 弃用，只剩一句弃用公告 |
| https://www.amsat.org/amsat-frequency-guide/ | 2026-11-11 01:00:50 +08:00 | unavailable — HTTP 404 |

## 3. keep 清单（222 颗）

| NORAD | 本地名字 | down/up (MHz) | 判定证据 | AMSAT 对应名 | 名字不一致 |
|---|---|---|---|---|---|
| 56749 | 2023-072G | 435.45/0.0 | amateur_band |  |  |
| 57200 | 2023-091AL | 435.72/0.0 | amateur_band |  |  |
| 57168 | 2023-091C | 436.0/0.0 | amateur_band |  |  |
| 57173 | 2023-091H | 437.402/0.0 | amateur_band |  |  |
| 57174 | 2023-091J | 435.79/0.0 | amateur_band |  |  |
| 57179 | 2023-091P | 436.5/0.0 | amateur_band |  |  |
| 57183 | 2023-091T | 435.05/0.0 | amateur_band |  |  |
| 61750 | 2024-199R | 435.6/0.0 | amateur_band |  |  |
| 63298 | 2025-055H | 437.125/0.0 | amateur_band |  |  |
| 64882 | 2025-155G | 435.575/0.0 | amateur_band |  |  |
| 64883 | 2025-155H | 437.162/0.0 | amateur_band |  |  |
| 64895 | 2025-155V | 436.725/0.0 | amateur_band |  |  |
| 66993 | 2025-292A | 437.719/0.0 | amateur_band |  |  |
| 67277 | 2025-313AF | 435.84/0.0 | amateur_band |  |  |
| 67255 | 2025-313H | 436.74/0.0 | amateur_band |  |  |
| 67271 | 2025-313Z | 437.2/0.0 | amateur_band |  |  |
| 64881 | 239ALFEROV (RS61S) | 436.27/0.0 | amsat:image | RS61S | name_mismatch |
| 68506 | AEPEX | 437.325/0.0 | amateur_band |  |  |
| 56964 | AFR-1 | 436.63/0.0 | amateur_band |  |  |
| 67253 | AIST-2T 1 | 436.09/0.0 | amateur_band |  |  |
| 67254 | AIST-2T 2 | 435.852/0.0 | amateur_band |  |  |
| 43768 | AISTECHSAT 2 | 436.73/0.0 | amateur_band |  |  |
| 61779 | ALTAIR (RS65S) | 435.615/0.0 | designator |  |  |
| 68796 | ARICA-2 | 436.83/0.0 | amsat:live-digi | ARICA-2 |  |
| 61781 | ASRTU-1 (AO-123) | 435.4/145.85 | amsat:image,live-fm | AO-123 | name_mismatch |
| 43681 | AUTCUBE 2 | 437.385/0.0 | amateur_band |  |  |
| 57195 | AVION KALUGA 650 | 435.615/0.0 | amateur_band |  |  |
| 62611 | BALKAN-1 | 401.36/0.0 | amsat:misc | BALKAN-1 |  |
| 35933 | BEESAT-1 | 435.95/435.95 | amateur_band |  |  |
| 40974 | BISONSAT | 437.3755/0.0 | amateur_band |  |  |
| 40014 | BUGSAT-1 (TITA) | 437.445/0.0 | amateur_band |  |  |
| 68635 | CANVAS | 437.25/437.25 | amsat:upcoming | CANVAS |  |
| 40055 | CANX-4 | 145.89/0.0 | amateur_band |  |  |
| 40056 | CANX-5 | 145.89/0.0 | amateur_band |  |  |
| 41847 | CAS-2T & KS-1Q | 435.71/0.0 | local_norad:数据/sat_freq.json |  |  |
| 60246 | CATSAT | 437.185/0.0 | amsat:live-linear | CatSat |  |
| 61072 | CHAMRAN-1 | 436.74/0.0 | amateur_band |  |  |
| 61746 | COLIBRI-S (RS67S) | 436.835/0.0 | designator |  |  |
| 62394 | CROCUBE | 436.775/0.0 | amsat:live-digi | CroCube |  |
| 48274 | CSS (TIANHE) | 145.985/145.85 | local_norad:数据/sat_freq.json |  |  |
| 57202 | CSTP 1.1 (STC 1.1) | 436.075/0.0 | amateur_band |  |  |
| 57186 | CSTP 1.2 (STC 1.2) | 436.27/0.0 | amateur_band |  |  |
| 57175 | CUBEBEL 2 (EU11S) | 436.99/0.0 | local_norad:数据/sat_freq.json |  |  |
| 39440 | CUBEBUG-2 (LO-74) | 437.445/0.0 | local_norad:数据/sat_freq.json |  |  |
| 27848 | CUBESAT XI-IV (CO-57) | 437.47/0.0 | local_norad:数据/sat_freq.json |  |  |
| 28895 | CUBESAT XI-V | 437.345/0.0 | local_norad:数据/sat_freq.json |  |  |
| 57178 | CUBESX-HSE 3 (RS42S) | 436.57/0.0 | designator |  |  |
| 60242 | CURIUM ONE | 436.24/0.0 | local_norad:数据/sat_freq.json |  |  |
| 27844 | CUTE-1 (CO-55) | 437.47/0.0 | local_norad:数据/sat_freq.json |  |  |
| 32785 | CUTE-1.7+APD II (CO-65) | 437.275/0.0 | local_norad:数据/sat_freq.json |  |  |
| 46493 | DEKART | 437.0/0.0 | amateur_band |  |  |
| 68431 | DISCO-2 | 437.075/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43678 | DIWATA-2B | 145.9/437.5 | local_norad:数据/sat_freq.json |  |  |
| 40030 | DTUSAT-2 | 2401.835/0.0 | keep_override:丹麦技术大学 3U 业余卫星（IARU 协调），2401.835 MHz 落 13cm 业余卫星段；教育族规则误伤，人工复核改判 |  |  |
| 43790 | EAGLET-I | 435.2/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43700 | ES'HAIL 2 | 10489.505/2400.005 | amsat:live-linear | QO-100 (Es’hail-2/P4A) | name_mismatch |
| 43792 | ESEO | 145.895/0.0 | local_norad:数据/sat_freq.json |  |  |
| 22825 | EYESAT A (AO-27) | 436.795/145.85 | local_norad:数据/sat_freq.json |  |  |
| 67391 | FLAMINGO-1 | 401.05/0.0 | amsat:misc | Flamingo-1 |  |
| 44885 | FLORIPASAT-1 | 436.1/436.1 | amateur_band |  |  |
| 66778 | FORESAIL-1 PRIME | 437.125/437.125 | amateur_band |  |  |
| 40967 | FOX-1A (AO-85) | 145.98/435.18 | local_norad:数据/sat_freq.json |  |  |
| 43770 | FOX-1CLIFF (AO-95) | 145.92/435.3 | local_norad:数据/sat_freq.json |  |  |
| 69015 | FRONTIERSAT | 436.15/0.0 | amateur_band |  |  |
| 68792 | FSI-SAT2 | 437.175/0.0 | local_norad:数据/sat_freq.json |  |  |
| 39444 | FUNCUBE-1 (AO-73) | 145.935/435.15 | amsat:live-linear | AO-73 (FUNcube-1) | name_mismatch |
| 67279 | GALAPAGOS-UTE-SWSU | 437.05/0.0 | amsat:image | HC1PX | name_mismatch |
| 64880 | GEOSCAN 1 (RS92S1) | 435.97/0.0 | amateur_band |  |  |
| 64890 | GEOSCAN 2 (RS92S2) | 436.16/0.0 | amsat:image | RS92S2 | name_mismatch |
| 64893 | GEOSCAN 3 (RS92S3) | 435.74/0.0 | amateur_band |  |  |
| 64892 | GEOSCAN 4 (RS92S4) | 435.335/0.0 | amsat:image | RS92S4 | name_mismatch |
| 64891 | GEOSCAN 5 (RS92S5) | 436.66/0.0 | amsat:image | RS92S5 | name_mismatch |
| 64879 | GEOSCAN 6 (RS92S6) | 436.94/0.0 | amateur_band |  |  |
| 39430 | GOMX-1 | 437.25/0.0 | local_norad:数据/sat_freq.json |  |  |
| 60237 | GRBBETA | 436.785/0.0 | amsat:live-digi | GRBBeta |  |
| 53109 | GREENCUBE (IO-117) | 435.31/0.0 | local_norad:数据/sat_freq.json |  |  |
| 68446 | HADES-SA (SPINNYONE) | 436.875/145.875 | amsat:image | SO-127 | name_mismatch |
| 57188 | HORS 1 | 435.3/0.0 | amateur_band |  |  |
| 57196 | HORS 2 | 435.5/0.0 | amateur_band |  |  |
| 61753 | HORS 3 (RS81S) | 435.65/0.0 | designator |  |  |
| 61754 | HORS 4 (RS82S) | 435.7/0.0 | designator |  |  |
| 67283 | HORS 5 | 435.45/0.0 | amateur_band |  |  |
| 66670 | HUNITY | 437.39/0.0 | amateur_band |  |  |
| 66653 | INHA-ROSAT | 437.665/0.0 | amateur_band |  |  |
| 62616 | INNOCUBE (TUBSAT-31) | 437.02/0.0 | amateur_band |  |  |
| 64878 | INNOSAT 16 (RS92S7) | 435.83/0.0 | amateur_band |  |  |
| 64894 | INNOSAT 3 (RS92S0) | 436.436/0.0 | amateur_band |  |  |
| 49044 | ISS (NAUKA) | 631.0/0.0 | amsat:image,live-digi,live-fm | ISS |  |
| 25544 | ISS (ZARYA) | 437.8/145.99 | amsat:image,live-digi,live-fm | ISS |  |
| 60238 | ISTSAT-1 | 145.895/0.0 | amateur_band |  |  |
| 22826 | ITAMSAT (IO-26) | 435.772/0.0 | designator |  |  |
| 43786 | ITASAT | 145.86/0.0 | local_norad:数据/sat_freq.json |  |  |
| 35935 | ITUPSAT1 | 437.325/0.0 | amateur_band |  |  |
| 68417 | JACK-002 | 436.3/0.0 | local_norad:数据/sat_freq.json |  |  |
| 24278 | JAS-2 (FO-29) | 435.8/145.9 | amsat:live-linear | FO-29 (JAS-2) | name_mismatch |
| 63210 | JINJUSAT-1B | 435.185/0.0 | local_norad:数据/sat_freq.json |  |  |
| 37839 | JUGNU | 437.275/0.0 | amateur_band |  |  |
| 43803 | JY1SAT (JO-97) | 145.855/435.1 | amsat:live-linear | JO-97 (JY1Sat) | name_mismatch |
| 66660 | K-HERO | 437.18/0.0 | local_norad:数据/sat_freq.json |  |  |
| 33499 | KKS-1 (KISEKI) | 437.385/0.0 | amateur_band |  |  |
| 67683 | KNACKSAT-2 | 145.825/145.825 | amsat:live-digi | KNACKSAT-2 |  |
| 61769 | KOSAR | 436.74/0.0 | amateur_band |  |  |
| 49402 | KOSEN-1 | 435.525/0.0 | local_norad:数据/sat_freq.json |  |  |
| 67264 | KOWSAR 1.5 | 436.1/0.0 | amateur_band |  |  |
| 57217 | KUZGTU 1 (RS47S) | 437.1/0.0 | designator |  |  |
| 41603 | LAPAN-A3 | 437.325/0.0 | local_norad:数据/sat_freq.json |  |  |
| 29709 | LAPAN-TUBSAT | 436.075/0.0 | amateur_band |  |  |
| 62391 | LASARSAT | 436.925/0.0 | amsat:live-digi | LASARsat |  |
| 40908 | LILACSAT-2 | 437.2/0.0 | amsat:live-fm | CAS-3H | name_mismatch |
| 20442 | LUSAT (LO-19) | 437.125/0.0 | local_norad:数据/sat_freq.json |  |  |
| 68798 | MAGNARO-II | 436.325/0.0 | local_norad:数据/sat_freq.json |  |  |
| 69920 | MARINA | 436.68/0.0 | amsat:image,live-digi | Marina |  |
| 69912 | MARMOTSAT | 145.875/0.0 | amsat:upcoming | CO-128 | name_mismatch |
| 60209 | MESAT1 | 435.8/0.0 | amateur_band |  |  |
| 52900 | MIMAN | 436.5/0.0 | amateur_band |  |  |
| 43758 | MINXSS-2 | 437.25/0.0 | local_norad:数据/sat_freq.json |  |  |
| 57184 | MONITOR-2 (RS39S) | 435.815/0.0 | designator |  |  |
| 57180 | MONITOR-3 (RS58S) | 435.29/0.0 | amsat:image | RS58S | name_mismatch |
| 57182 | MONITOR-4 (RS57S) | 436.08/0.0 | amsat:image | RS57S | name_mismatch |
| 27939 | MOZHAETS 4 (RS22) | 435.79/145.825 | local_norad:数据/sat_freq.json |  |  |
| 58810 | NANOFF A | 435.95/0.0 | amateur_band |  |  |
| 58755 | NANOFF B | 435.95/0.0 | amateur_band |  |  |
| 40024 | NANOSATC-BR1 | 145.865/0.0 | amateur_band |  |  |
| 46506 | NETSAT-1 | 435.6/0.0 | amateur_band |  |  |
| 46507 | NETSAT-2 | 435.6/0.0 | amateur_band |  |  |
| 46505 | NETSAT-3 | 435.6/0.0 | amateur_band |  |  |
| 46504 | NETSAT-4 | 435.6/0.0 | amateur_band |  |  |
| 58921 | NEXSAT-1 | 437.25/0.0 | amateur_band |  |  |
| 60535 | NIGHTJAR | 435.35/0.0 | amateur_band |  |  |
| 46494 | NORBI | 436.7/0.0 | amateur_band |  |  |
| 63211 | NUSHSAT1 | 436.2/0.0 | local_norad:数据/sat_freq.json |  |  |
| 37224 | O/OREOS (USA 219) | 437.305/0.0 | amateur_band |  |  |
| 60240 | OOV-CUBE (TUBSAT-30) | 435.95/0.0 | amateur_band |  |  |
| 68418 | OPTISAT | 400.356/0.0 | amsat:misc | OPTISAT |  |
| 60525 | ORESAT0.5 | 436.5/0.0 | amateur_band |  |  |
| 68795 | ORIGAMISAT-2 | 437.505/0.0 | local_norad:数据/sat_freq.json |  |  |
| 7530 | OSCAR 7 (AO-7) | 145.975/432.15 | local_norad:数据/sat_freq.json |  |  |
| 63235 | OTP-2 | 400.5/0.0 | amsat:misc | OTP-2 |  |
| 68428 | OUT OF THE BOX (OOTB) | 402.36/0.0 | amsat:misc | Out of the Box |  |
| 68456 | PARUS-6U1 | 437.195/0.0 | amsat:upcoming | PARUS-6U1 |  |
| 26931 | PCSAT (NO-44) | 145.825/0.0 | amsat:live-digi | NO-44 | name_mismatch |
| 14129 | PHASE 3B (AO-10) | 145.825/0.0 | local_norad:数据/sat_freq.json |  |  |
| 40042 | POLYITAN-1 | 437.675/0.0 | amateur_band |  |  |
| 57191 | POLYTECH-UNIVERSE 3 (R*) | 436.55/0.0 | amateur_band |  |  |
| 40025 | QB50P1 | 145.935/435.047 | amateur_band |  |  |
| 40032 | QB50P2 | 145.88/0.0 | amateur_band |  |  |
| 67291 | QMR-KWT-2 (RS95S) | 436.95/145.92 | amsat:image,live-fm | RS95S | name_mismatch |
| 60476 | QUBE | 435.6/0.0 | amateur_band |  |  |
| 43017 | RADFXSAT (FOX-1B) | 145.96/435.25 | local_norad:数据/sat_freq.json |  |  |
| 23439 | RADIO ROSTO (RS15) | 29.3525/0.0 | designator |  |  |
| 52898 | RANDEV | 436.0285/0.0 | amateur_band |  |  |
| 43773 | RANGE-A | 437.475/0.0 | amateur_band |  |  |
| 64535 | ROADS 1 | 145.9/0.0 | amateur_band |  |  |
| 64549 | ROADS 2 | 145.9/0.0 | amateur_band |  |  |
| 60243 | ROBUSTA-3A (MEDITERRAN*) | 436.75/0.0 | local_norad:数据/sat_freq.json |  |  |
| 44909 | RS-44 & BREEZE-KM R/B | 435.61/145.965 | local_norad:数据/sat_freq.json |  |  |
| 61785 | RTU MIREA 1 (RS51S) | 436.2/0.0 | designator |  |  |
| 43188 | S-NET A | 435.95/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43187 | S-NET B | 435.95/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43189 | S-NET C | 435.95/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43186 | S-NET D | 435.95/0.0 | local_norad:数据/sat_freq.json |  |  |
| 67290 | SAKHACUBE-CHOLBON (RS1*) | 437.35/0.0 | amsat:image | RS18S | name_mismatch |
| 68458 | SAL-E | 436.965/0.0 | local_norad:数据/sat_freq.json |  |  |
| 46495 | SALSAT | 435.95/0.0 | local_norad:数据/sat_freq.json |  |  |
| 61784 | SAMSAT-IONOSPHERE (RS7*) | 437.4/0.0 | designator |  |  |
| 27607 | SAUDISAT 1C (SO-50) | 436.795/145.85 | amsat:live-fm | SO-50 | name_mismatch |
| 32791 | SEEDS II (CO-66) | 437.485/0.0 | local_norad:数据/sat_freq.json |  |  |
| 55104 | SHARJAHSAT-1 | 437.325/0.0 | amateur_band |  |  |
| 54153 | SKIF-D | 435.466/0.0 | amateur_band |  |  |
| 56745 | SNIPE 2 | 436.0/0.0 | amateur_band |  |  |
| 56744 | SNIPE 4 | 437.8/0.0 | amateur_band |  |  |
| 43784 | SNUGLITE | 437.275/0.0 | local_norad:数据/sat_freq.json |  |  |
| 52899 | SNUGLITE-II | 436.49/0.0 | local_norad:数据/sat_freq.json |  |  |
| 66661 | SNUGLITE-III | 436.788/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43782 | SNUSAT-2 | 437.625/0.0 | local_norad:数据/sat_freq.json |  |  |
| 59112 | SONATE-2 | 145.84/0.0 | amsat:image,live-digi | SONATE-2 |  |
| 66657 | SPIRONE | 436.65/0.0 | local_norad:数据/sat_freq.json |  |  |
| 37841 | SRMSAT | 437.425/0.0 | local_norad:数据/sat_freq.json |  |  |
| 55009 | STAR VIBE | 437.025/0.0 | amateur_band |  |  |
| 33498 | STARS (KUKAI) | 437.275/0.0 | amateur_band |  |  |
| 43679 | STARS-AO | 437.35/0.0 | amateur_band |  |  |
| 52897 | STEP CUBE LAB-II | 437.485/0.0 | amateur_band |  |  |
| 43804 | SUOMI-100 | 437.775/0.0 | local_norad:数据/sat_freq.json |  |  |
| 57187 | SVYATOBOR 1 (RS60S) | 437.875/0.0 | designator |  |  |
| 35932 | SWISSCUBE | 437.505/0.0 | amateur_band |  |  |
| 68433 | T.MICROSAT-2 | 401.025/0.0 | amsat:misc | T.MicroSat-2 |  |
| 44530 | TAURUS-1 (JINNIUZUO 1) | 436.76/145.82 | local_norad:数据/sat_freq.json |  |  |
| 42829 | TECHNOSAT | 435.95/0.0 | local_norad:数据/sat_freq.json |  |  |
| 25397 | TECHSAT 1B (GO-32) | 435.225/145.85 | local_norad:数据/sat_freq.json |  |  |
| 49396 | TEIKYOSAT-4 (OORURI) | 437.45/0.0 | local_norad:数据/sat_freq.json |  |  |
| 43677 | TEN-KOH | 437.39/435.28 | local_norad:数据/sat_freq.json |  |  |
| 68261 | TEN-KOH 2 | 435.86/0.0 | amsat:upcoming | Ten-Koh 2 |  |
| 63217 | TEVEL2-1 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63219 | TEVEL2-2 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63218 | TEVEL2-3 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63213 | TEVEL2-4 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63214 | TEVEL2-5 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63215 | TEVEL2-6 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63238 | TEVEL2-7 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63239 | TEVEL2-8 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 63237 | TEVEL2-9 | 436.4/145.97 | local_norad:数据/sat_freq.json |  |  |
| 44881 | TIANYAN 01 | 145.915/435.27 | local_norad:数据/sat_freq.json |  |  |
| 40043 | TIGRISAT | 435.0/0.0 | amateur_band |  |  |
| 36799 | TISAT 1 | 145.98/145.98 | amateur_band |  |  |
| 60530 | TORO | 435.41/0.0 | amateur_band |  |  |
| 39427 | TRITON-1 | 145.818/0.0 | amateur_band |  |  |
| 40074 | UKUBE-1 | 145.93/435.0743 | amateur_band |  |  |
| 57172 | UMKA 1 (RS40S) | 437.625/0.0 | amsat:image,misc | RS40S | name_mismatch |
| 40012 | UNISAT-6 | 437.4215/0.0 | amateur_band |  |  |
| 47945 | UNISAT-7 | 437.425/0.0 | amateur_band |  |  |
| 14781 | UOSAT 2 (UO-11) | 145.825/0.0 | local_norad:数据/sat_freq.json |  |  |
| 57203 | UTMN 2 (RS27S) | 436.125/0.0 | amsat:image | RS27S | name_mismatch |
| 39446 | UWE-3 | 437.384/0.0 | amateur_band |  |  |
| 43880 | UWE-4 | 435.6/0.0 | local_norad:数据/sat_freq.json |  |  |
| 61749 | VIZARD-ION (RS68S) | 436.87/0.0 | designator |  |  |
| 57189 | VIZARD-METEO (RS38S) | 437.825/0.0 | amsat:image | RS38S | name_mismatch |
| 68797 | WASEDA-SAT-ZERO-II | 437.2/0.0 | local_norad:数据/sat_freq.json |  |  |
| 36122 | XIWANG-1 (HOPE-1) | 435.675/145.825 | amateur_band |  |  |
| 50466 | XW-3 (CAS-9) | 435.725/145.85 | local_norad:数据/sat_freq.json |  |  |
| 32953 | YUBILEINY (RS30) | 435.215/0.0 | local_norad:数据/sat_freq.json |  |  |
| 49399 | Z-SAT | 145.875/0.0 | local_norad:数据/sat_freq.json |  |  |
| 39417 | ZACUBE-1 (TSHEPISOSAT) | 437.356/0.0 | local_norad:数据/sat_freq.json |  |  |

## 4. drop 清单

### 气象（46 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 60543 | ARCTIC WEATHER SATELLITE | 2230.0/0.0 | 北极气象观测卫星 |
| 47719 | ARKTIKA-M 1 | 1544.5/0.0 | 地球静止业务气象卫星 |
| 43662 | CFOSAT | 2262.485/0.0 | 海洋/海面高度业务遥感（气象与海洋业务） |
| 28054 | DMSP 5D-3 F16 (USA 172) | 2207.51/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |
| 29522 | DMSP 5D-3 F17 (USA 191) | 400.328/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |
| 35951 | DMSP 5D-3 F18 (USA 210) | 400.328/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |
| 41105 | ELEKTRO-L 2 | 7502.0/0.0 | 地球静止业务气象卫星 |
| 44903 | ELEKTRO-L 3 | 465.0/0.0 | 地球静止业务气象卫星 |
| 67756 | ELEKTRO-L 5 | 465.0/0.0 | 地球静止业务气象卫星 |
| 35491 | EWS-G3 (GOES 14) | 1694.0/0.0 | 美国地球静止业务气象卫星 |
| 43491 | FENGYUN 2H | 1687.5/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 32958 | FENGYUN 3A | 2264.63/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 37214 | FENGYUN 3B | 8145.95/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 39260 | FENGYUN 3C | 2252.892/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 43010 | FENGYUN 3D | 2246.403/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 49008 | FENGYUN 3E | 2218.539/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 57490 | FENGYUN 3F | 2246.403/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 65815 | FENGYUN 3H | 2218.559/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 67246 | FENGYUN 4C | 1697.0/0.0 | 中国风云气象卫星系列，业务气象遥感 |
| 44349 | FORMOSAT 7-1 | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 44351 | FORMOSAT 7-2 | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 44343 | FORMOSAT 7-3 | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 44350 | FORMOSAT 7-4 | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 44358 | FORMOSAT 7-5 | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 44353 | FORMOSAT 7-6 | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 58017 | FORMOSAT-7R (TRITON) | 400.9/0.0 | COSMIC-2 掩星气象星座 |
| 41866 | GOES 16 | 1694.1/0.0 | 美国地球静止业务气象卫星 |
| 43226 | GOES 17 | 148.545/0.0 | 美国地球静止业务气象卫星 |
| 51850 | GOES 18 | 468.775/0.0 | 美国地球静止业务气象卫星 |
| 60133 | GOES 19 | 16941.0/0.0 | 美国地球静止业务气象卫星 |
| 41240 | JASON-3 | 2215.92/0.0 | 海洋/海面高度业务遥感（气象与海洋业务） |
| 40069 | METEOR-M 2 | 137.1/0.0 | 俄罗斯 Meteor-M 业务气象卫星 |
| 44387 | METEOR-M2 2 | 8320.0/0.0 | 俄罗斯 Meteor-M 业务气象卫星 |
| 57166 | METEOR-M2 3 | 137.9/0.0 | 俄罗斯 Meteor-M 业务气象卫星 |
| 59051 | METEOR-M2 4 | 137.9/0.0 | 俄罗斯 Meteor-M 业务气象卫星 |
| 38771 | METOP-B | 465.9875/0.0 | EUMETSAT 极轨业务气象卫星 |
| 43689 | METOP-C | 465.9875/0.0 | EUMETSAT 极轨业务气象卫星 |
| 43013 | NOAA 20 (JPSS-1) | 1227.6/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |
| 54234 | NOAA 21 (JPSS-2) | 2067.27/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |
| 35931 | OCEANSAT-2 | 2245.0/0.0 | 海洋/海面高度业务遥感（气象与海洋业务） |
| 39086 | SARAL | 465.9875/0.0 | 海洋/海面高度业务遥感（气象与海洋业务） |
| 46984 | SENTINEL-6A | 8090.0/0.0 | 海洋/海面高度业务遥感（气象与海洋业务） |
| 37849 | SUOMI NPP | 7812.0/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |
| 60479 | TOMORROW-S1 | 8030.0/0.0 | Tomorrow.io 商业气象星座 |
| 60485 | TOMORROW-S2 | 8030.0/0.0 | Tomorrow.io 商业气象星座 |
| 59481 | WSF-M | 2252.5/0.0 | 美国 NOAA/JPSS/DMSP 业务气象卫星 |

### 导航（15 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 38251 | BEIDOU-2 M4 | 1207.14/0.0 | 卫星导航星座 |
| 69583 | CENTISPACE-1 GROUP 05 O* | 2249.248/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 69588 | CENTISPACE-1 GROUP 05 O* | 2241.607/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62579 | CENTISPACE-1 S10 | 2226.963/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62580 | CENTISPACE-1 S11 | 2234.875/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62581 | CENTISPACE-1 S12 | 2261.6/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62582 | CENTISPACE-1 S13 | 2217.12/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62585 | CENTISPACE-1 S16 | 2222.161/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 53757 | CENTISPACE-1 S3 | 1176.45/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 53758 | CENTISPACE-1 S4 | 1575.41/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 54020 | CENTISPACE-1 S5 | 2207.52/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 54021 | CENTISPACE-1 S6 | 1176.45/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62576 | CENTISPACE-1 S7 | 2259.68/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 62578 | CENTISPACE-1 S9 | 2224.56/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |
| 68357 | CENTISPACE-2 S8 | 2214.229/0.0 | 商业低轨导航增强星座（1176.45 MHz 等 L 频点） |

### 商业通信（533 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 48843 | 2021-050D | 2284.077/0.0 | S/X/Ku 波段（2284.077 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 49316 | 2021-091B | 2283.129/0.0 | S/X/Ku 波段（2283.129 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 56731 | 2023-069A | 2206.8/0.0 | S/X/Ku 波段（2206.8 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 56866 | 2023-081W | 401.9/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 57582 | 2023-117C | 400.45/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 58849 | 2024-018A | 2221.0/0.0 | S/X/Ku 波段（2221.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 59774 | 2024-092B | 401.005/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59775 | 2024-092C | 401.035/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59776 | 2024-092D | 401.05/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59777 | 2024-092E | 401.08/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59778 | 2024-092F | 401.215/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59809 | 2024-092K | 401.108/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59917 | 2024-105A | 400.6/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59918 | 2024-105B | 401.25/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 60013 | 2024-110B | 401.95/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 60745 | 2024-153A | 400.055/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 61231 | 2024-173E | 401.75/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62726 | 2025-012B | 2238.0/0.0 | S/X/Ku 波段（2238.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 65259 | 2025-180A | 400.75/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 65262 | 2025-180D | 2288.2/0.0 | S/X/Ku 波段（2288.2 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 65489 | 2025-197B | 401.1/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 66054 | 2025-234B | 2230.8/0.0 | S/X/Ku 波段（2230.8 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 66651 | 2025-274B | 2249.044/0.0 | S/X/Ku 波段（2249.044 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 67748 | 2026-027C | 2242.0/0.0 | S/X/Ku 波段（2242.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 68202 | 2026-052E | 401.05/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 68203 | 2026-052F | 401.25/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 69100 | 2026-106D | 401.15/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 69101 | 2026-106E | 401.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 66683 | 6GSTARLAB | 864.97/0.0 | 商业 6G 技术试验载荷，865 MHz 商业下行 |
| 55107 | AAC-AIS-SAT1 | 161.863/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 56996 | AAC-AIS-SAT2 | 2241.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58997 | AAC-AIS-SAT3 | 2241.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59588 | ACS3 | 401.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 48270 | AII-BRAVO | 401.05021/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 63240 | AL MUNTHER | 401.175/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 39215 | ALPHASAT | 1552.65/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41785 | ALSAT-1B | 2233.332/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 36798 | ALSAT-2A | 2266.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 41786 | ALSAT-2B | 2266.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 67474 | ALSAT-3A | 2250.72/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 67646 | ALSAT-3B | 2253.592/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59129 | APEX ARIES 1 | 400.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 40019 | APRIZESAT 10 | 400.573/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 37793 | APRIZESAT 6 | 400.591/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39416 | APRIZESAT 7 | 400.585/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39425 | APRIZESAT 8 | 400.553/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40018 | APRIZESAT 9 | 400.552/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63252 | ARVAKER-1 | 2245.0/0.0 | S/X/Ku 波段（2245.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 64567 | ARVAKER-2 | 2228.5/0.0 | S/X/Ku 波段（2228.5 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 40298 | ASNARO | 2271.6/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43152 | ASNARO-2 | 2271.604/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43798 | ASTROCAST 0.1 | 437.15/0.0 | Astrocast 商业 IoT 星座，437.15 MHz 虽在业余段内但为商业 M2M 下行 |
| 69024 | BALKAN-2 | 401.36/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 66741 | BLACK KITE-1 | 2288.0/0.0 | S/X/Ku 波段（2288.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 67369 | BLACKCAT | 401.05/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62688 | BLUEBON | 400.65/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 53807 | BLUEWALKER-3 | 400.575/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58264 | BRO-11 | 401.735/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59108 | BRO-12 | 401.735/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59107 | BRO-13 | 401.76/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60551 | BRO-14 | 401.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60553 | BRO-15 | 401.82/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62654 | BRO-16 | 401.85/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64550 | BRO-18 | 401.52/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 66674 | BRO-20 | 401.91/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 51061 | BRO-5 | 401.49/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 52422 | BRO-6 | 401.246/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55011 | BRO-8 | 401.735/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63245 | BUCCANEER MM | 400.8/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62609 | BUZZER-1 | 401.882/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 40718 | CARBONITE 1 (CBNT-1) | 2240.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43809 | CENTAURI-1 | 400.625/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59451 | CENTAURI-6 | 400.18/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62708 | CENTAURI-7 | 400.22/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62714 | CENTAURI-8 | 400.22/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 33434 | CHUANGXIN 1-02 (CX-1-02) | 2249.99/0.0 | 中国商业技术试验通信卫星 |
| 60472 | CONNECTA IOT-1 | 401.51/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64555 | CONNECTA IOT-10 | 401.52/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64557 | CONNECTA IOT-11 | 401.53/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64553 | CONNECTA IOT-12 | 401.54/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60522 | CONNECTA IOT-2 | 401.52/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60475 | CONNECTA IOT-3 | 401.53/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60524 | CONNECTA IOT-4 | 401.54/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62703 | CONNECTA IOT-5 | 401.51/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62709 | CONNECTA IOT-6 | 401.52/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62715 | CONNECTA IOT-7 | 401.53/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62695 | CONNECTA IOT-8 | 401.54/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64534 | CONNECTA IOT-9 | 401.51/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55012 | CONNECTA T1.2 | 401.525/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 42847 | CORVUS BC1 | 2240.0/0.0 | S/X/Ku 波段（2240.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 42846 | CORVUS BC2 | 401.2/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 43767 | CORVUS BC4 | 400.175/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 68460 | COSMO | 401.2/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 31598 | COSMO-SKYMED 1 | 2230.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 32376 | COSMO-SKYMED 2 | 2242.279/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 37216 | COSMO-SKYMED 4 | 2244.272/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 39059 | COSMOS 2484 (RODNIK-S 6) | 387.1748/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39483 | COSMOS 2488 (RODNIK-S 7) | 387.17481/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39484 | COSMOS 2489 (RODNIK-S 8) | 387.17477/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39485 | COSMOS 2490 (RODNIK-S 9) | 387.17482/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39761 | COSMOS 2496 (RODNIK-S *) | 387.17476/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39762 | COSMOS 2497 (RODNIK-S *) | 388.18727/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39763 | COSMOS 2498 (RODNIK-S *) | 388.68734/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40920 | COSMOS 2507 (RODNIK-S *) | 388.68728/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40921 | COSMOS 2508 (RODNIK-S *) | 388.68731/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40922 | COSMOS 2509 (RODNIK-S *) | 388.68728/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43751 | COSMOS 2530 (RODNIK-S *) | 387.17477/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43752 | COSMOS 2531 (RODNIK-S *) | 387.17483/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43753 | COSMOS 2532 (RODNIK-S *) | 387.17483/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58022 | CSC-1 | 401.175/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 58021 | CSC-2 | 401.25/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62401 | CTC-0 | 401.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 60526 | DEIMOS | 400.2/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 35681 | DEIMOS-1 | 2240.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 40013 | DEIMOS-2 | 2224.002/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 48951 | DEMO8 (TENZING) | 400.50205/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 40715 | DMC3-FM1 | 8212.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 40716 | DMC3-FM2 | 8212.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 40717 | DMC3-FM3 | 8212.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 54686 | DONGPO 08 | 1615.699/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 54685 | DONGPO 09 | 1615.699/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 54689 | DONGPO 10 | 1615.698/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 63223 | DROID.002 | 2240.0/0.0 | S/X/Ku 波段（2240.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 62610 | EDISON-1 | 2256.0/0.0 | S/X/Ku 波段（2256.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 60528 | ERNST | 401.1/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 51060 | ETV-A1 | 401.05/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59175 | EXO-0 | 401.36/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 68419 | FEMTO-1 | 401.355/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 65320 | FFLY01 | 2243.0/0.0 | S/X/Ku 波段（2243.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 65322 | FFLY02 | 2243.0/0.0 | S/X/Ku 波段（2243.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 62701 | FIREFLY-1 | 2243.0/0.0 | S/X/Ku 波段（2243.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 62704 | FIREFLY-2 | 2243.0/0.0 | S/X/Ku 波段（2243.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 68988 | FOREST-17 (TELPERION) | 2216.657/0.0 | S/X/Ku 波段（2216.657 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 64546 | FORGESTAR-1 | 2260.99/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62686 | FOSSASAT-2E18 (TAT-A) | 401.7/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62676 | FOSSASAT-2E19 (TAT-E) | 401.7/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 63003 | FOSSASAT-2E20 (TAT-O) | 401.7/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64536 | FOSSASAT-2E21 | 401.7/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62635 | GARAI-A | 2241.0/0.0 | S/X/Ku 波段（2241.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 56934 | GEISAT PRECURSOR | 401.4/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 58276 | GENMAT-1 | 2245.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62612 | GESAT GEN1 | 2287.525/0.0 | S/X/Ku 波段（2287.525 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 56958 | GHOST-3 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59133 | GHOST-4 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59130 | GHOST-5 | 400.503/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62388 | GITAI-SC1 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 49772 | GLOBAL-12 | 401.435/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 49773 | GLOBAL-13 | 401.375/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 49469 | GLOBAL-14 | 400.875/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 49950 | GLOBAL-16 | 401.15/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 49949 | GLOBAL-17 | 400.875/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 52196 | GLOBAL-18 | 400.875/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55982 | GLOBAL-19 | 401.015/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43812 | GLOBAL-2 | 400.749/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63027 | GLOBAL-31 | 400.945/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64231 | GLOBAL-32 | 401.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 66554 | GLOBAL-33 | 401.015/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44499 | GLOBAL-4 | 401.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55983 | GLOBAL-5 | 401.015/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 47971 | GLOBAL-9 | 400.876/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 52158 | GNOMES-3 | 2282.45/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40063 | GONETS-M 10 | 388.68732/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40552 | GONETS-M 11 | 387.06238/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40553 | GONETS-M 12 | 387.06184/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40554 | GONETS-M 13 | 387.06221/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44905 | GONETS-M 14 | 387.46229/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44906 | GONETS-M 15 | 387.46228/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44907 | GONETS-M 16 | 387.64972/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 46486 | GONETS-M 17 | 387.17481/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 46487 | GONETS-M 18 | 387.17476/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 46488 | GONETS-M 19 | 388.78735/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 47227 | GONETS-M 20 | 388.68733/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 47228 | GONETS-M 21 | 388.78738/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 47229 | GONETS-M 22 | 388.68727/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 54150 | GONETS-M 23 | 387.17469/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 54151 | GONETS-M 24 | 388.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 54152 | GONETS-M 25 | 387.17476/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39249 | GONETS-M 5 | 387.17481/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 39251 | GONETS-M 7 | 387.4497/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 56946 | GREGOIRE | 2223.0/0.0 | S/X/Ku 波段（2223.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 43890 | GRUS-1A | 2275.9/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 47934 | GRUS-1B | 401.416/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 47933 | GRUS-1C | 2275.9/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 47936 | GRUS-1D | 2275.9/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 47935 | GRUS-1E | 2275.9/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64579 | GRUS-3ALPHA | 2275.9/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 67685 | GXIBA-1 | 401.14/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59148 | HAMMER | 2263.466/0.0 | S/X/Ku 波段（2263.466 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 40015 | HODOYOSHI-3 | 2263.606/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 40011 | HODOYOSHI-4 | 2263.592/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 69648 | HOKUSHIN-1 | 2287.5/0.0 | S/X/Ku 波段（2287.5 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 58555 | HONGHU 2 | 401.612/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 43914 | HONGYAN 1 (CHONGQING) | 2257.227/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59098 | HORACIO | 401.202/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 55690 | HORUS 1 | 2207.28/0.0 | S/X/Ku 波段（2207.28 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 55844 | HORUS 2 | 2262.482/0.0 | S/X/Ku 波段（2262.482 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 64562 | HUBBLE 6 | 402.79/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64592 | HUBBLE 7 | 402.79/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 63429 | HULIANWANG JISHU SHIYAN* | 2244.1/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 55093 | HUYGENS | 401.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64552 | HYPERFIELD-1B | 2248.3/0.0 | S/X/Ku 波段（2248.3 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 43800 | ICEYE-X2 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 56963 | ICEYE-X25 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 58288 | ICEYE-X31 | 2246.02/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 60548 | ICEYE-X33 | 2276.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 58302 | ICEYE-X35 | 2263.6/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59102 | ICEYE-X37 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59100 | ICEYE-X38 | 2269.7/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 60546 | ICEYE-X39 | 2263.6/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44390 | ICEYE-X4 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 60549 | ICEYE-X40 | 2269.775/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62700 | ICEYE-X41 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62698 | ICEYE-X42 | 2276.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 60539 | ICEYE-X43 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62707 | ICEYE-X44 | 2269.725/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62705 | ICEYE-X45 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 63258 | ICEYE-X46 | 2276.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62389 | ICEYE-X47 | 8240.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 63255 | ICEYE-X50 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 63257 | ICEYE-X51 | 2269.75/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64572 | ICEYE-X52 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64584 | ICEYE-X53 | 2265.125/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64570 | ICEYE-X54 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64581 | ICEYE-X55 | 2269.725/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64574 | ICEYE-X56 | 2269.725/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64578 | ICEYE-X57 | 2275.88/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 66751 | ICEYE-X58 | 2263.6/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 46497 | ICEYE-X6 | 2263.62/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 66754 | ICEYE-X61 | 2240.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 66755 | ICEYE-X62 | 2270.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 67372 | ICEYE-X63 | 2263.6/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 67373 | ICEYE-X64 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 46496 | ICEYE-X7 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68494 | ICEYE-X71 | 2263.6/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68504 | ICEYE-X72 | 2269.1/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68497 | ICEYE-X75 | 2263.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 69892 | ICEYE-X77 | 8212.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68995 | ICEYE-X78 | 2269.7/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 66772 | IHI-SAT2 | 401.05/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 28628 | INMARSAT 4-F1 | 1545.9525/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64538 | IOD-2 | 2271.0/0.0 | S/X/Ku 波段（2271.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 50993 | ION SCV-004 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 52761 | ION SCV-006 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55060 | ION SCV-007 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55051 | ION SCV-008 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 56192 | ION SCV-010 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 56957 | ION SCV-011 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60573 | ION SCV-012 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58300 | ION SCV-013 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62630 | ION SCV-014 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58469 | ION SCV-015 | 401.4145/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62628 | ION SCV-016 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63230 | ION SCV-017 | 401.4145/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64575 | ION SCV-018 | 401.4145/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 68435 | ION SCV-019 (ASTOUNDIN*) | 401.4145/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64545 | ION SCV-020 | 401.415/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 66682 | ION SCV-022 | 2251.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 66698 | IRIDE-MS1-EAGLET 2-4 | 2260.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62697 | IRIDE-MS2-HEO-1 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64569 | IRIDE-MS2-HEO-2 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64568 | IRIDE-MS2-HEO-3 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64582 | IRIDE-MS2-HEO-4 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64571 | IRIDE-MS2-HEO-5 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64576 | IRIDE-MS2-HEO-6 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64587 | IRIDE-MS2-HEO-8 | 2264.812/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64585 | IRIDE-MS2-HEO-9 | 2264.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 42803 | IRIDIUM 113 | 1623.192/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43072 | IRIDIUM 116 | 1623.859/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43073 | IRIDIUM 130 | 1623.192/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62684 | IRIS-F2 | 400.91/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62619 | IRIS-F3 | 400.92/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 69006 | JEN-1 | 2259.985/0.0 | S/X/Ku 波段（2259.985 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 40961 | JILIN-1 | 2231.275/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 41914 | JILIN-1 03 | 2266.7/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43022 | JILIN-1 04 | 2219.275/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43023 | JILIN-1 05 | 2228.175/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43159 | JILIN-1 07 | 2214.95/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43160 | JILIN-1 08 | 2244.975/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43943 | JILIN-1 09 | 2283.975/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43946 | JILIN-1 10 | 2244.977/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 54695 | JILIN-1 GAOFEN 03D48 | 1615.696/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44777 | JILIN-1 GAOFEN 2A | 2214.96/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44836 | JILIN-1 GAOFEN 2B | 2219.278/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 49256 | JILIN-1 GAOFEN 2D | 2219.278/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 49338 | JILIN-1 GAOFEN 2F | 2228.187/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44312 | JILIN-1 GAOFEN 3A | 401.126/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 46457 | JILIN-1 GAOFEN 3E | 1615.66164/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 46458 | JILIN-1 GAOFEN 3F | 1615.66408/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 45016 | JILIN-1 KUANFU 01 | 2279.95/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 39731 | KAZEOSAT 1 | 400.8/0.0 | 哈萨克斯坦商业对地观测卫星 |
| 60084 | KINEIS-1A | 400.657/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60079 | KINEIS-1B | 400.657/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60081 | KINEIS-1C | 2260.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60082 | KINEIS-1D | 2264.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60083 | KINEIS-1E | 400.657/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62932 | KINEIS-2A | 400.645/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62934 | KINEIS-2B | 400.6455/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62929 | KINEIS-2C | 400.645/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62931 | KINEIS-2E | 401.638/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61223 | KINEIS-3A | 400.662/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61224 | KINEIS-3B | 400.662/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61220 | KINEIS-3C | 400.662/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61221 | KINEIS-3D | 400.662/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61222 | KINEIS-3E | 400.662/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63303 | KINEIS-4A | 400.651/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63304 | KINEIS-4B | 400.651/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63301 | KINEIS-4C | 400.651/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63302 | KINEIS-4D | 400.651/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63300 | KINEIS-4E | 400.651/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62084 | KINEIS-5A | 400.638/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62085 | KINEIS-5B | 2264.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62081 | KINEIS-5C | 400.638/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62082 | KINEIS-5D | 2264.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62083 | KINEIS-5E | 400.639/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44785 | KL-ALPHA A | 2220.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 46912 | KSM1-A | 401.03/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 46914 | KSM1-B | 401.06008/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 46906 | KSM1-C | 401.12/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 46907 | KSM1-D | 401.09/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 60532 | LEMU NGE | 2208.2/0.0 | S/X/Ku 波段（2208.2 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 66295 | LEMUR-2-AFFIE-WAUWIE | 401.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 48269 | LEMUR-2-AMANDA-SVANTE | 401.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58903 | LEMUR-2-CAEL | 402.792/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 42840 | LEMUR-2-FURIAUS | 402.7/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 67370 | LEMUR-2-GRAM-E-SUE | 401.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64565 | LEMUR-2-HUBBLE-4 | 402.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64840 | LEMUR-2-HUBBLE-5 | 402.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58336 | LEMUR-2-JK0903EM1407 | 402.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63358 | LEMUR-2-LANGER2SPACE | 401.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60577 | LEMUR-2-LLOYD | 400.551/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60536 | LEMUR-2-MARHISYAM | 402.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58340 | LEMUR-2-MJR092620 | 401.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 42841 | LEMUR-2-PETERG | 402.7/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60579 | LEMUR-2-SIERRINI | 400.581/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62696 | LEMUR-2-STAR-FOX | 400.58/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60533 | LEMUR-2-STELLA | 402.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60471 | LEMUR-2-TOMATOKECHUP | 402.79/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58301 | LEO EXPRESS 1 | 402.68/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62673 | LEO EXPRESS 2 | 2221.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 67687 | LEOPARD | 400.96/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64869 | LIDE | 2235.0/0.0 | S/X/Ku 波段（2235.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 62648 | LIME | 2240.0/0.0 | S/X/Ku 波段（2240.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 40960 | LINGQIAO VIDEO B | 2274.35/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68409 | LPNTSAT-002 (IOD-2) | 2221.95/0.0 | S/X/Ku 波段（2221.95 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 68470 | LUNA-2 | 401.725/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 55046 | LYNK TOWER 3 | 2260.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 55034 | LYNK TOWER 4 | 2260.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59121 | LYNK TOWER 5 | 2260.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59123 | LYNK TOWER 6 | 2260.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62664 | LYRA-1 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64577 | LYRA-3 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64691 | LYRA-4 | 400.503/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63231 | M-SEL/CORTEZ | 400.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 48907 | MANDRAKE 2 ABLE | 400.4979/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 48908 | MANDRAKE 2 BAKER | 400.4975/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62626 | MBZ-SAT | 2228.25/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44408 | MOMENTUS-X1 | 400.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 67557 | MR-1 | 2245.0/0.0 | S/X/Ku 波段（2245.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 67556 | MR-2 | 2249.0/0.0 | S/X/Ku 波段（2249.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 46277 | NEMO-HD | 8212.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44779 | NINGXIA-1 1 | 2270.662/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44780 | NINGXIA-1 2 | 2289.12/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44781 | NINGXIA-1 3 | 2232.72/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44783 | NINGXIA-1 5 | 2270.662/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 42828 | NORSAT 2 | 161.7875/157.1875 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 48272 | NORSAT 3 | 2212.993/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43619 | NOVASAR 1 | 2226.665/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 69002 | NULINK-1 | 2217.995/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 58323 | OBSERVER-1A | 2246.0/0.0 | S/X/Ku 波段（2246.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 52157 | OMNI-L1 | 401.05/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 52771 | OMNI-L2 | 401.05/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 26857 | OMNI-M1 | 2212.7/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55803 | ONEWEB-0639 | 2257.228/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 58258 | ORBASTRO-PC-1 | 2260.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63236 | ORBASTRO-TR5 | 2259.985/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41187 | ORBCOMM FM108 | 137.713/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 40086 | ORBCOMM FM109 | 137.25/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41182 | ORBCOMM FM110 | 137.288/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41184 | ORBCOMM FM112 | 137.663/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41185 | ORBCOMM FM113 | 137.663/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41189 | ORBCOMM FM116 | 137.663/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41188 | ORBCOMM FM117 | 137.46/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 41183 | ORBCOMM FM118 | 137.288/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64537 | OTTER PUP 2 | 400.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 66678 | OTTER SDM | 401.025/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 58334 | OUTPOST MISSION 2 | 401.25/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64559 | PADRE | 401.36/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62653 | PAUSAT-1 | 2262.5/0.0 | S/X/Ku 波段（2262.5 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 43215 | PAZ | 8150.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59105 | PE2_FLT1 (TYVAK-0261) | 400.84/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59104 | PE2_FLT2  (TYVAK-0262) | 401.34/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 68416 | PEAKSAT | 400.5/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 40039 | PERSEUS-M1 | 400.17/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64874 | PEXT (BARD) | 2235.0/0.0 | S/X/Ku 波段（2235.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 39019 | PLEIADES 1B | 2269.2/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 48268 | PLEIADES NEO 3 | 2265.863/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 49070 | PLEIADES NEO 4 | 2265.862/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 60565 | PTD-4 (LISA-T) | 401.205/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 57422 | QIANKUN-1 | 401.549/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 46913 | R2 | 401.04981/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 32382 | RADARSAT-2 | 2230.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 56953 | RUNNER-1 (TYVAK-1005) | 2067.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 43641 | SAOCOM 1A | 2255.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 46265 | SAOCOM 1B | 2255.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 62713 | SATGUS | 400.2/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64551 | SATMAR | 161.8625/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64589 | SATORO-T3 | 401.97/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 28371 | SAUDISAT 2 | 137.513/0.0 | 沙特 KACST 技术试验星，137 MHz 商业遥测 |
| 40016 | SAUDISAT 4 | 148.035/0.0 | 沙特 KACST 技术试验星，148 MHz 商业遥测 |
| 43820 | SEAHAWK-1 | 400.751/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 60580 | SEDNA-1 | 400.625/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 52763 | SHERPA-AC1 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 53754 | SHERPA-LTC2 | 400.52/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44886 | SHUNTIAN | 401.95176/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 61764 | SIT-2086 | 401.03/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 61763 | SIT-HSE | 401.015/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 57199 | SITRO-AIS 10 (BURDAEV) | 401.29/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57208 | SITRO-AIS 11 (SHEFFER) | 401.32/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57204 | SITRO-AIS 12 (SMIRENNIY) | 401.35/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61743 | SITRO-AIS 13 | 401.015/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61752 | SITRO-AIS 14 | 401.035/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61738 | SITRO-AIS 15 | 401.055/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61737 | SITRO-AIS 16 | 401.075/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61789 | SITRO-AIS 17 | 401.095/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61790 | SITRO-AIS 18 | 401.115/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61759 | SITRO-AIS 19 | 401.135/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61758 | SITRO-AIS 20 | 401.155/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61739 | SITRO-AIS 21 | 401.175/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61740 | SITRO-AIS 22 | 401.195/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61742 | SITRO-AIS 23 | 401.215/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61741 | SITRO-AIS 24 | 401.235/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59066 | SITRO-AIS 25 | 401.215/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59067 | SITRO-AIS 26 | 401.0625/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59068 | SITRO-AIS 27 | 401.0775/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59071 | SITRO-AIS 28 | 401.0925/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61780 | SITRO-AIS 37 | 401.0025/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61786 | SITRO-AIS 38 | 401.045/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61778 | SITRO-AIS 39 | 401.065/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61776 | SITRO-AIS 40 | 401.085/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61788 | SITRO-AIS 45 | 401.185/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61774 | SITRO-AIS 46 | 401.205/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61773 | SITRO-AIS 47 | 401.225/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61771 | SITRO-AIS 48 | 401.245/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57176 | SITRO-AIS 5 (KATYS) | 401.14/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57192 | SITRO-AIS 6 (CHIRKIN) | 401.17/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57194 | SITRO-AIS 7 (FARTUSHNIY) | 401.2/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57193 | SITRO-AIS 8 (ANOKHIN) | 401.23/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57201 | SITRO-AIS 9 (SHCHUKIN) | 401.26/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62671 | SKYBEE-A01 | 401.05/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 64544 | SKYBEE-A02 | 401.05/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55041 | SKYKRAFT-1 | 400.45002/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 61047 | SPACEMOBILE-001 | 439.5/0.0 | AST SpaceMobile 商业手机直连卫星，430–439.5 MHz 为商业地面链路，非业余 |
| 61048 | SPACEMOBILE-002 | 435.9/0.0 | AST SpaceMobile 商业手机直连卫星，435.9 MHz 落业余段内但用途为商业移动通信 |
| 61045 | SPACEMOBILE-003 | 434.1/0.0 | AST SpaceMobile 商业手机直连卫星，434.1 MHz 商业链路 |
| 61049 | SPACEMOBILE-004 | 432.3/0.0 | AST SpaceMobile 商业手机直连卫星，432.3 MHz 商业链路 |
| 61046 | SPACEMOBILE-005 | 430.5/0.0 | AST SpaceMobile 商业手机直连卫星，430.5 MHz 商业链路 |
| 67232 | SPACEMOBILE-006 | 430.5/0.0 | AST SpaceMobile 商业手机直连卫星，430.5 MHz 商业链路 |
| 69589 | SPACEMOBILE-008 | 430.5/0.0 | AST SpaceMobile 商业手机直连卫星，430.5 MHz 商业链路 |
| 69590 | SPACEMOBILE-009 | 434.1/0.0 | AST SpaceMobile 商业手机直连卫星，434.1 MHz 商业链路 |
| 69591 | SPACEMOBILE-010 | 435.9/0.0 | AST SpaceMobile 商业手机直连卫星，435.9 MHz 商业链路 |
| 58295 | SPACEVAN-001 | 401.05/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63232 | SPHINX/FRAZIER | 401.1/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 43618 | SSTL S1-4 | 2240.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 49144 | STARLINK-3100 | 11325.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 53043 | STARLINK-4362 | 11325.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 53468 | STARLINK-4400 | 11325.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 53204 | STARLINK-4410 | 11325.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 53676 | STARLINK-4621 | 11325.0/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 62406 | STRIX-2 | 2277.307/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59224 | STRIX-3 | 2277.3/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 52322 | SUPERVIEW NEO-1 02 | 2264.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43099 | SUPERVIEW-1 03 | 2262.936/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64542 | T1DES 1 (DRAGOON 1) | 2225.7/0.0 | S/X/Ku 波段（2225.7 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 58820 | TAIJING-2 04 | 401.95/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 36605 | TANDEM-X | 2280.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 53346 | TECMS | 400.13/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 56310 | TELEOS-2 | 2210.77/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 31698 | TERRASAR-X | 2280.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 66994 | THE ARAB SATELLITE 813 | 2222.5/0.0 | S/X/Ku 波段（2222.5 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 43796 | THEA | 400.595/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 33396 | THEOS | 2211.0/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 58016 | THEOS-2 (T2V) | 2244.23/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 57792 | TIANQI-21 | 400.264/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57793 | TIANQI-22 | 400.45/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57794 | TIANQI-23 | 400.45/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 57795 | TIANQI-24 | 400.45/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 46810 | TIANQI-6 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44882 | TIANYAN 02 | 401.55/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 63209 | TIANYAN 23 | 401.155/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64049 | TIANYI B | 401.251/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64050 | TIANYI C | 401.1/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64051 | TIANYI D | 401.402/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64052 | TIANYI E | 401.25/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 59141 | TIGER-7 | 2240.548/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 59120 | TIGER-8 | 2240.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68481 | TORO-3 | 401.58/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 64533 | TPA-1 | 401.9/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62615 | TRANSPORTER-12 OBJECT G | 401.9/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 62658 | TROLL | 2281.25/0.0 | S/X/Ku 波段（2281.25 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 48606 | TYVAK-0130 | 400.765/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 48892 | TYVAK-0173 | 401.2/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 48271 | TYVAK-182A | 401.76/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 35683 | UK-DMC 2 | 2233.3374/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 68430 | VEGAFLY-1 | 2219.0/0.0 | S/X/Ku 波段（2219.0 MHz）商业或科学对地观测下行，非业余业务；不在 AMSAT 任何业余名单 |
| 55056 | VIGORIDE-5 | 400.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44884 | WEILAI 1R | 401.546/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 57764 | WILDFIRE 1 | 2277.8/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 57766 | WILDFIRE 10 | 2277.8/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 57758 | WILDFIRE 3 | 2277.803/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 57769 | WILDFIRE 5 | 2277.804/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 57765 | WILDFIRE 9 | 2277.8/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 42835 | WNISAT 1R | 401.8/0.0 | 日本 Weathernews 商业极轨气象/海冰观测 |
| 60478 | WREN-1 | 401.75/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 44316 | WT 1B | 401.305/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |
| 45602 | XINGYUN-2 01 | 272.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 45603 | XINGYUN-2 02 | 1521.5/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 64580 | YAM-10 | 2253.4/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 69003 | YAM-12 | 2255.388/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 69008 | YAM-14 | 2255.388/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 68992 | YAM-16 | 2255.388/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 48915 | YAM-3 | 400.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 55076 | YAM-5 | 400.1/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 59126 | YAM-6 | 400.875/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 60504 | YAM-7 | 401.5/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 63254 | YAM-8 | 2248.3/0.0 | 商业通信/IoT/AIS 星座或商业技术验证星 |
| 37166 | ZHEDA PIXING 1B | 2289.591/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 37167 | ZHEDA PIXING 1C | 2285.497/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44536 | ZHUHAI-1 03B | 2248.798/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44538 | ZHUHAI-1 03D | 2212.8/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 44539 | ZHUHAI-1 03E | 2207.28/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43441 | ZHUHAI-1 OHS-02 | 401.56/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 43440 | ZHUHAI-1 OVS-02 | 401.44/0.0 | 商业遥感/对地观测星座，S 波段商业下行 |
| 57177 | ZORKIY-2M 1 | 401.95/0.0 | 400.15–402 MHz 卫星操作频段（非业余段）下行，商业/技术试验小星；不在 AMSAT 任何业余名单 |

### 军事（41 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 59291 | AEROCUBE 16B | 2225.0/0.0 | 军用电子侦察/技术试验载荷 |
| 63220 | AEROCUBE 18A | 2225.0/0.0 | 军用电子侦察/技术试验载荷 |
| 63222 | AEROCUBE 18B | 2225.0/0.0 | 军用电子侦察/技术试验载荷 |
| 52161 | ARCSAT-1 | 314.7/0.0 | 军用电子侦察/技术试验载荷 |
| 56956 | BLACKJACK ACES-1 | 2264.8/0.0 | 美国 DARPA/SDA 军用星座 |
| 56955 | BLACKJACK ACES-2 | 2264.8/0.0 | 美国 DARPA/SDA 军用星座 |
| 56950 | BLACKJACK ACES-3 | 2264.8/0.0 | 美国 DARPA/SDA 军用星座 |
| 27640 | CORIOLIS | 2212.504/0.0 | 军用电子侦察/技术试验载荷 |
| 28380 | COSMOS 2407 | 399.92/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 28521 | COSMOS 2414 | 399.92/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 36519 | COSMOS 2463 | 399.84/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 41579 | COSMOS 2517 (GEO-IK 2) | 2232.0/0.0 | 俄罗斯军用测地卫星 |
| 54109 | COSMOS 2561 | 2280.0/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 59773 | COSMOS 2576 | 2283.998/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 62902 | COSMOS 2581 | 2284.0/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 62903 | COSMOS 2582 | 2280.0/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 62904 | COSMOS 2583 | 2280.0/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 64095 | COSMOS 2588 | 2283.997/0.0 | 俄罗斯军用通信/侦察卫星（Cosmos 系列） |
| 44078 | EMISAT | 2255.141/0.0 | 军用电子侦察/技术试验载荷 |
| 69021 | HELIOS | 2255.0/0.0 | 军用电子侦察/技术试验载荷 |
| 43034 | LKW-1 | 2207.036/0.0 | 中国军用对地观测 |
| 43080 | LKW-2 | 2213.278/0.0 | 中国军用对地观测 |
| 43146 | LKW-3 | 2219.035/0.0 | 中国军用对地观测 |
| 43236 | LKW-4 | 401.75/0.0 | 中国军用对地观测 |
| 45727 | M2 PATHFINDER | 449.538/0.0 | 澳大利亚国防/UNSW 军用技术试验星 |
| 52145 | MERIDIAN 10 | 992.45/0.0 | 俄罗斯军用通信卫星（Meridian 系列） |
| 49052 | MONOLITH | 2275.67/0.0 | 美国 DARPA/SDA 军用星座 |
| 46320 | NAPA-1 | 401.125/0.0 | 泰国空军（RTAF）技术试验卫星 |
| 65573 | PRAETORIAN SDA_610 | 2225.671/0.0 | 美国 DARPA/SDA 军用星座 |
| 65576 | PRAETORIAN SDA_613 | 2225.677/0.0 | 美国 DARPA/SDA 军用星座 |
| 65974 | SDA_1664 | 2225.683/0.0 | 美国 DARPA/SDA 军用星座 |
| 65977 | SDA_1667 | 2225.682/0.0 | 美国 DARPA/SDA 军用星座 |
| 65994 | SDA_1684 | 2225.695/0.0 | 美国 DARPA/SDA 军用星座 |
| 60496 | TYCHE | 8200.0/0.0 | 军用电子侦察/技术试验载荷 |
| 28117 | UFO 11 (USA 174) | 262.325/0.0 | 军用电子侦察/技术试验载荷 |
| 36834 | YAOGAN-10 | 2253.834/0.0 | 中国遥感侦察系列，军用对地观测 |
| 37875 | YAOGAN-12 | 2207.524/0.0 | 中国遥感侦察系列，军用对地观测 |
| 40143 | YAOGAN-21 | 2248.547/0.0 | 中国遥感侦察系列，军用对地观测 |
| 32289 | YAOGAN-3 | 2295.604/0.0 | 中国遥感侦察系列，军用对地观测 |
| 33446 | YAOGAN-4 | 2216.5/0.0 | 中国遥感侦察系列，军用对地观测 |
| 36110 | YAOGAN-7 | 2216.525/0.0 | 中国遥感侦察系列，军用对地观测 |

### 科学载荷（145 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 39766 | ALOS-2 | 2220.0/0.0 | 国家级民用对地观测/科研卫星 |
| 60182 | ALOS-4 (DAICHI-4) | 2220.0/0.0 | 国家级民用对地观测/科研卫星 |
| 27424 | AQUA | 2287.5/0.0 | NASA EOS 地球科学卫星 |
| 64540 | ARCSTONE | 2203.0/0.0 | 科学/对地观测研究卫星 |
| 38338 | ARIRANG-3 (KOMPSAT-3) | 2232.0/0.0 | 国家级民用对地观测/科研卫星 |
| 39227 | ARIRANG-5 (KOMPSAT-5) | 2256.0/0.0 | 国家级民用对地观测/科研卫星 |
| 54029 | ASO-S | 2221.201/0.0 | 科学/对地观测研究卫星 |
| 28376 | AURA | 2287.5/0.0 | NASA EOS 地球科学卫星 |
| 44529 | BNU-1 (JINGSHI 1) | 2262.242/0.0 | 科学/对地观测研究卫星 |
| 40020 | BRITE-CA1 (TORONTO) | 2234.4/0.0 | 科学/对地观测研究卫星 |
| 40119 | BRITE-PL2 (HEWELIUSZ) | 2234.3991/0.0 | 科学/对地观测研究卫星 |
| 32783 | CARTOSAT-2A | 2245.678/0.0 | 国家级民用对地观测/科研卫星 |
| 36795 | CARTOSAT-2B | 2245.687/0.0 | 国家级民用对地观测/科研卫星 |
| 41599 | CARTOSAT-2C | 2245.687/0.0 | 国家级民用对地观测/科研卫星 |
| 41948 | CARTOSAT-2D | 402.761/0.0 | 国家级民用对地观测/科研卫星 |
| 42767 | CARTOSAT-2E | 2245.687/0.0 | 国家级民用对地观测/科研卫星 |
| 43111 | CARTOSAT-2F | 2245.687/0.0 | 国家级民用对地观测/科研卫星 |
| 44804 | CARTOSAT-3 | 2224.8/0.0 | 国家级民用对地观测/科研卫星 |
| 47932 | CAS500-1 | 2265.5/0.0 | 国家级民用对地观测/科研卫星 |
| 39265 | CASSIOPE | 150.012/0.0 | 科学/对地观测研究卫星 |
| 40336 | CBERS 4 | 2217.121/0.0 | 国家级民用对地观测/科研卫星 |
| 44883 | CBERS 4A | 2204.401/0.0 | 国家级民用对地观测/科研卫星 |
| 44874 | CHEOPS | 2208.5/0.0 | 科学/对地观测研究卫星 |
| 64903 | CO3D 1 | 2273.0/0.0 | 科学/对地观测研究卫星 |
| 36508 | CRYOSAT 2 | 2201.0/0.0 | ESA 极地冰盖测高科学卫星 |
| 41173 | DAMPE | 2227.448/0.0 | 科学/对地观测研究卫星 |
| 52257 | DAQI-1 | 2236.079/0.0 | 国家级民用对地观测/科研卫星 |
| 68760 | DAQI-2 | 2228.18/0.0 | 国家级民用对地观测/科研卫星 |
| 44047 | EGYPTSAT-A (MISRSAT-A) | 2270.506/0.0 | 国家级民用对地观测/科研卫星 |
| 52159 | ENMAP | 2268.0/0.0 | 科学/对地观测研究卫星 |
| 54361 | EOS-6 (OCEANSAT-3) | 465.988/0.0 | 印度海洋水色业务卫星 |
| 44880 | ETRSS-1 | 2264.398/0.0 | 科学/对地观测研究卫星 |
| 43807 | EUCROPIS | 2263.007/0.0 | 科学/对地观测研究卫星 |
| 63247 | EZIE-A | 2210.9/0.0 | 科学/对地观测研究卫星 |
| 63250 | EZIE-B | 2210.9/0.0 | 科学/对地观测研究卫星 |
| 63249 | EZIE-C | 2210.9/0.0 | 科学/对地观测研究卫星 |
| 42920 | FORMOSAT-5 | 401.051/0.0 | 台湾 NSPO 科学遥感卫星 |
| 45856 | GAOFEN DUOMO (GFDM) | 2283.116/0.0 | 国家级民用对地观测/科研卫星 |
| 39150 | GAOFEN-1 | 2235.128/0.0 | 国家级民用对地观测/科研卫星 |
| 40118 | GAOFEN-2 | 2212.563/0.0 | 国家级民用对地观测/科研卫星 |
| 41727 | GAOFEN-3 | 2215.916/0.0 | 国家级民用对地观测/科研卫星 |
| 49495 | GAOFEN-3 02 | 2212.085/0.0 | 国家级民用对地观测/科研卫星 |
| 52200 | GAOFEN-3 03 | 2208.24/0.0 | 国家级民用对地观测/科研卫星 |
| 49122 | GAOFEN-5 02 | 2230.317/0.0 | 国家级民用对地观测/科研卫星 |
| 43484 | GAOFEN-6 | 2205.474/0.0 | 国家级民用对地观测/科研卫星 |
| 44703 | GAOFEN-7 | 400.45/0.0 | 国家级民用对地观测/科研卫星 |
| 40701 | GAOFEN-8 | 2280.0/0.0 | 国家级民用对地观测/科研卫星 |
| 43065 | GCOM-C (SHIKISAI) | 2220.0/0.0 | 科学/对地观测研究卫星 |
| 38337 | GCOM-W1 (SHIZUKU) | 2220.0/0.0 | 科学/对地观测研究卫星 |
| 33492 | GOSAT (IBUKI) | 2220.0/0.0 | 科学/对地观测研究卫星 |
| 39574 | GPM-CORE | 2287.501/0.0 | 科学/对地观测研究卫星 |
| 57213 | H2SAT (HEINRICH HERTZ) | 2285.972/0.0 | 德国 DLR 研究通信卫星 |
| 31113 | HAIYANG-1B | 2273.5/0.0 | 国家级民用对地观测/科研卫星 |
| 43609 | HAIYANG-1C | 2210.167/0.0 | 国家级民用对地观测/科研卫星 |
| 45721 | HAIYANG-1D | 2216.16/0.0 | 国家级民用对地观测/科研卫星 |
| 37781 | HAIYANG-2A | 2228.392/0.0 | 国家级民用对地观测/科研卫星 |
| 43655 | HAIYANG-2B | 2247.127/0.0 | 国家级民用对地观测/科研卫星 |
| 46469 | HAIYANG-2C | 2202.72/0.0 | 国家级民用对地观测/科研卫星 |
| 48621 | HAIYANG-2D | 2237.041/0.0 | 国家级民用对地观测/科研卫星 |
| 69737 | HAIYANG-2E | 2213.525/0.0 | 国家级民用对地观测/科研卫星 |
| 58349 | HAIYANG-3A | 2226.962/0.0 | 国家级民用对地观测/科研卫星 |
| 61936 | HAIYANG-4 01 | 2220.0/0.0 | 国家级民用对地观测/科研卫星 |
| 29479 | HINODE (SOLAR-B) | 2256.219/0.0 | 科学/对地观测研究卫星 |
| 46478 | HJ-2A | 2237.522/0.0 | 国家级民用对地观测/科研卫星 |
| 46479 | HJ-2B | 2243.278/0.0 | 国家级民用对地观测/科研卫星 |
| 54035 | HJ-2E | 2203.202/0.0 | 国家级民用对地观测/科研卫星 |
| 57519 | HJ-2F | 2208.002/0.0 | 国家级民用对地观测/科研卫星 |
| 33320 | HUANJING 1A (HJ-1A) | 2241.59733/0.0 | 国家级民用对地观测/科研卫星 |
| 33321 | HUANJING 1B (HJ-1B) | 8260.0/0.0 | 国家级民用对地观测/科研卫星 |
| 42758 | HXMT (HUIYAN) | 2216.39143/0.0 | 科学/对地观测研究卫星 |
| 43719 | HYSIS | 2245.0/0.0 | 科学/对地观测研究卫星 |
| 43613 | ICESAT-2 | 2279.1/0.0 | 科学/对地观测研究卫星 |
| 26113 | IMAGE | 2275.905/0.0 | 科学/对地观测研究卫星 |
| 61735 | IONOSFERA-M 1 | 399.92/0.0 | 俄罗斯电离层科学探测卫星 |
| 61736 | IONOSFERA-M 2 | 399.919/0.0 | 俄罗斯电离层科学探测卫星 |
| 64876 | IONOSFERA-M 3 | 399.919/0.0 | 俄罗斯电离层科学探测卫星 |
| 64877 | IONOSFERA-M 4 | 399.919/0.0 | 俄罗斯电离层科学探测卫星 |
| 39197 | IRIS | 2220.8/0.0 | 科学/对地观测研究卫星 |
| 43783 | KAZSTSAT | 2226.67/0.0 | 国家级民用对地观测/科研卫星 |
| 39084 | LANDSAT 8 | 2282.3/0.0 | 国家级民用对地观测/科研卫星 |
| 49260 | LANDSAT 9 | 2282.3/0.0 | 国家级民用对地观测/科研卫星 |
| 53105 | LARES-2 | 40000.0/40000.0 | 激光测距靶标卫星（无转发器），40000 MHz 记录为异常值 |
| 51284 | LUDI TANCE 1-01A (L-SA*) | 2201.305/0.0 | 国家级民用对地观测/科研卫星 |
| 51822 | LUDI TANCE 1-01B (L-SA*) | 2219.277/0.0 | 国家级民用对地观测/科研卫星 |
| 43485 | LUOJIA-1 01 | 148.375/0.0 | 武汉大学科学试验遥感卫星 |
| 54227 | MATS | 2214.0/0.0 | 科学/对地观测研究卫星 |
| 58497 | MISRSAT-2 | 2281.081/0.0 | 国家级民用对地观测/科研卫星 |
| 43005 | MOHAMMED VI-A | 2241.775/0.0 | 国家级民用对地观测/科研卫星 |
| 43717 | MOHAMMED VI-B | 2241.775/0.0 | 国家级民用对地观测/科研卫星 |
| 59587 | NEONSAT-1 | 2242.75/0.0 | 科学/对地观测研究卫星 |
| 65053 | NISAR | 2245.68/0.0 | 科学/对地观测研究卫星 |
| 58928 | PACE | 2273.13/0.0 | 科学/对地观测研究卫星 |
| 23802 | POLAR | 2264.985/0.0 | 科学/对地观测研究卫星 |
| 59965 | PREFIRE-1 | 2212.5/0.0 | 科学/对地观测研究卫星 |
| 59881 | PREFIRE-2 | 2212.5/0.0 | 科学/对地观测研究卫星 |
| 58023 | PRETTY | 137.74/0.0 | 科学/对地观测研究卫星 |
| 44072 | PRISMA | 2283.5/0.0 | 科学/对地观测研究卫星 |
| 26958 | PROBA-1 | 2235.0/0.0 | 科学/对地观测研究卫星 |
| 36037 | PROBA-2 | 2235.0/0.0 | 科学/对地观测研究卫星 |
| 39159 | PROBA-V | 2235.0/0.0 | 科学/对地观测研究卫星 |
| 65055 | PRSC-S1 | 2209.2/0.0 | 国家级民用对地观测/科研卫星 |
| 43530 | PRSS-1 | 2275.438/0.0 | 国家级民用对地观测/科研卫星 |
| 63178 | PUNCH-NFI (SMEX 15A) | 2216.1/0.0 | 科学/对地观测研究卫星 |
| 28810 | REIMEI (INDEX) | 2263.59583/0.0 | 科学/对地观测研究卫星 |
| 37387 | RESOURCESAT-2 | 2250.0/0.0 | 国家级民用对地观测/科研卫星 |
| 41877 | RESOURCESAT-2A | 2250.002/0.0 | 国家级民用对地观测/科研卫星 |
| 46905 | RISAT-2BR2 | 2250.372/0.0 | 国家级民用对地观测/科研卫星 |
| 27858 | SCISAT 1 | 2232.0/0.0 | 科学/对地观测研究卫星 |
| 49387 | SDGSAT 1 | 2210.399/0.0 | 科学/对地观测研究卫星 |
| 69020 | SELENE | 2255.0/0.0 | 科学/对地观测研究卫星 |
| 66545 | SHIJIAN-30A (SJ-30A) | 2273.5/0.0 | 国家级民用对地观测/科研卫星 |
| 28413 | SHIJIAN-6 01A (SJ-6 01A) | 2229.605/0.0 | 国家级民用对地观测/科研卫星 |
| 29505 | SHIJIAN-6 02A (SJ-6 02A) | 2265.1/0.0 | 国家级民用对地观测/科研卫星 |
| 29506 | SHIJIAN-6 02B (SJ-6 02B) | 2256.251/0.0 | 国家级民用对地观测/科研卫星 |
| 33408 | SHIJIAN-6 03A (SJ-6 03A) | 2224.56/0.0 | 国家级民用对地观测/科研卫星 |
| 33409 | SHIJIAN-6 03B (SJ-6 03B) | 2251.443/0.0 | 国家级民用对地观测/科研卫星 |
| 37179 | SHIJIAN-6 04A (SJ-6 04A) | 2229.6/0.0 | 国家级民用对地观测/科研卫星 |
| 37180 | SHIJIAN-6 04B (SJ-6 04B) | 2235.842/0.0 | 国家级民用对地观测/科研卫星 |
| 33433 | SHIYAN-3 (SY-3) | 2230.794/0.0 | 中国实践系列技术试验/科学卫星 |
| 28737 | SJ-7 | 2205.4875/0.0 | 国家级民用对地观测/科研卫星 |
| 38860 | SJ-9A | 2214.464/0.0 | 国家级民用对地观测/科研卫星 |
| 38861 | SJ-9B | 2255.04/0.0 | 国家级民用对地观测/科研卫星 |
| 40376 | SMAP | 8180.0/0.0 | 科学/对地观测研究卫星 |
| 63263 | SOAP | 2220.0/0.0 | 科学/对地观测研究卫星 |
| 60089 | SVOM | 137.71/0.0 | 科学/对地观测研究卫星 |
| 39452 | SWARM A | 2249.0/0.0 | 科学/对地观测研究卫星 |
| 39451 | SWARM B | 2270.0/0.0 | 科学/对地观测研究卫星 |
| 39453 | SWARM C | 2277.0/0.0 | 科学/对地观测研究卫星 |
| 41898 | TANSAT | 2218.326/0.0 | 科学/对地观测研究卫星 |
| 25994 | TERRA | 2287.5/0.0 | NASA EOS 地球科学卫星 |
| 44879 | TIANQIN 1 (CAS-6) | 2259.125/0.0 | 中国天琴一号引力波探测试验星，2259.125 MHz 为其科学下行；括号里的 CAS-6 是错误别名（CAS-6=TO-108 业余星，频率完全不同） |
| 38782 | VRSS-1 | 2243.756/0.0 | 国家级民用对地观测/科研卫星 |
| 42954 | VRSS-2 | 2250.241/0.0 | 国家级民用对地观测/科研卫星 |
| 57800 | XRISM | 2212.0/0.0 | 科学/对地观测研究卫星 |
| 41857 | YUNHAI-1 01 | 1704.0/0.0 | 中国海洋水色/大气环境科学卫星 |
| 44547 | YUNHAI-1 02 | 1704.0/0.0 | 中国海洋水色/大气环境科学卫星 |
| 53877 | YUNHAI-1 03 | 1704.0/0.0 | 中国海洋水色/大气环境科学卫星 |
| 43194 | ZHANGHENG 1-01 (CSES-1) | 2228.882/0.0 | 科学/对地观测研究卫星 |
| 64393 | ZHANGHENG 1-02 (CSES-2) | 2228.881/0.0 | 科学/对地观测研究卫星 |
| 38038 | ZIYUAN 1-02C (ZY 1-02C) | 2225.516/0.0 | 国家级民用对地观测/科研卫星 |
| 41556 | ZIYUAN 3-02 (ZY 3-02) | 2201.038/0.0 | 国家级民用对地观测/科研卫星 |
| 45939 | ZIYUAN 3-03 (ZY 3-03) | 2246.154/0.0 | 国家级民用对地观测/科研卫星 |
| 67131 | ZIYUAN 3-04 (ZY 3-04) | 2215.442/0.0 | 国家级民用对地观测/科研卫星 |
| 44528 | ZY-1 02D | 2239.44/0.0 | 国家级民用对地观测/科研卫星 |
| 50465 | ZY-1 02E | 2231.76/0.0 | 国家级民用对地观测/科研卫星 |

### 教育非业余（45 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 57197 | A-SEANSAT-PG1 | 401.523/0.0 | 东盟/菲律宾教育立方星，401.523 MHz 非业余段下行 |
| 64588 | BIFROST-DNK | 2256.0/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 55015 | BIRKELAND | 401.5/0.0 | 挪威科技大学教育卫星，401.5 MHz 非业余段下行 |
| 63216 | BOTSAT-1 | 401.36/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 68989 | BUSANSAT | 2261.944/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 59117 | CONTECSAT-1 | 401.05/0.0 | 智利大学教育立方星，401.05 MHz 非业余段下行 |
| 60527 | CUAVA-2 | 400.65/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 47448 | CUBEL | 400.575/0.0 | 中国高校教育立方星，400.575 MHz 非业余段下行 |
| 62402 | DJIBOUTI-1B | 401.8/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 62677 | ELEVATION-1 | 400.2/0.0 | 大学技术验证立方星，400.2 MHz 非业余段下行 |
| 68468 | ERMIS-1 | 401.55/0.0 | 希腊大学教育立方星，401.55 MHz 非业余段下行 |
| 68420 | ERMIS-2 | 401.25/0.0 | 希腊大学教育立方星，401.25 MHz 非业余段下行 |
| 58291 | FALCONSAT-10 | 2287.982/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 42831 | FLYING LAPTOP | 2263.5/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 69931 | GRITSS | 401.25/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 49400 | HIBARI | 2285.009/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 60556 | KANYINI | 400.5/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 59132 | LIZZIESAT-1 (LS-1) | 400.504/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 62383 | LIZZIESAT-2 (LS-2) | 8046.0/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 63233 | LIZZIESAT-3 (LS-3) | 2201.2/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 60506 | LUR-1 | 401.7/0.0 | 爱沙尼亚学生卫星，401.7 MHz 非业余段下行 |
| 66756 | MAUVE | 401.75/0.0 | 加州理工/大学教育立方星，401.75 MHz 非业余段下行 |
| 55010 | MENUT | 2245.3/2056.6 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 67285 | NASBSAT-2 | 401.7/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 39151 | NEE-01 PEGASO | 910.0/0.0 | 厄瓜多尔 EXA 教育立方星，910 MHz 下行 |
| 39441 | NEE-02 KRYSAOR | 980.0/0.0 | 厄瓜多尔 EXA 教育立方星，980 MHz 下行 |
| 44340 | NPSAT1 | 400.032/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 43529 | PAKTES 1A | 401.415/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 59065 | PARS 1 | 145.0/0.0 | 伊朗航天研究所试验星，145.0 MHz 不在业余卫星段，无 IARU 业余协调记录 |
| 66681 | PHASMA-DIRAC | 400.55/401.25 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 66673 | PHASMA-LAMARR | 400.6/401.25 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 58262 | PLATERO | 2217.9/2049.7 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 44339 | PROX-1 | 2306.5/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 64558 | QUICK3 | 401.05/0.0 | NASA 大学载荷技术验证星，401.05 MHz 非业余段下行 |
| 39769 | RISING 2 | 2285.0/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 43831 | SAUDISAT 5A | 401.35/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 43833 | SAUDISAT 5B | 401.35/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 58989 | TIRSAT | 2277.307/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 58466 | UHETSAT | 401.5/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 60555 | UM5-EOSAT | 401.275/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 60554 | UM5-RIBAT | 401.1/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 39767 | UNIFORM 1 | 2228.005/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 63251 | UVSQ-SAT NG | 401.85/0.0 | 法国凡尔赛大学教育立方星，401.85 MHz 非业余段下行 |
| 60469 | WARATAH SEED-1 | 400.65/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |
| 37388 | YOUTHSAT | 149.995/0.0 | 大学/研究机构教育试验星，400/2.2 GHz 下行非 IARU 业余协调 |

### 其他（24 颗）

| NORAD | 名字 | down/up (MHz) | 理由 |
|---|---|---|---|
| 51951 | 2022-023F | 402.792/0.0 | 仅国际编号，402.792 MHz 商业/技术试验下行，用途不明 |
| 40071 | DX1 | 438.226/0.0 | 438.226 MHz 在业余段外，无公开业余/商业用途证据 |
| 62710 | FIREFLY-3 | 8100.0/0.0 | X 波段（8100 MHz）技术试验下行，用途未核实 |
| 24920 | FORTE | 401.568/0.0 | 401.568 MHz 技术试验下行，用途未核实 |
| 63242 | HERMES-1 | 401.5/0.0 | 401.5 MHz 六星同频技术试验星座，运营方未核实 |
| 63243 | HERMES-2 | 401.5/0.0 | 401.5 MHz 六星同频技术试验星座，运营方未核实 |
| 63835 | HERMES-3 | 401.5/0.0 | 401.5 MHz 六星同频技术试验星座，运营方未核实 |
| 63833 | HERMES-4 | 401.5/0.0 | 401.5 MHz 六星同频技术试验星座，运营方未核实 |
| 63834 | HERMES-5 | 401.5/0.0 | 401.5 MHz 六星同频技术试验星座，运营方未核实 |
| 63489 | HERMES-6 | 401.5/0.0 | 401.5 MHz 六星同频技术试验星座，运营方未核实 |
| 59099 | MUSAT-2 | 8205.0/0.0 | X 波段（8205 MHz）技术试验下行，用途未核实 |
| 54023 | OTB-3-GAZELLE | 1703.0/0.0 | 1703 MHz 技术试验下行，运营方与用途未核实 |
| 58025 | PVCC | 8175.5/0.0 | X 波段（8175 MHz）技术试验下行，用途未核实 |
| 60207 | R5-S2 | 1621.25/0.0 | 1621 MHz 下行，技术试验载荷，用途未核实 |
| 60206 | R5-S4 | 1621.25/0.0 | 1621 MHz 下行，技术试验载荷，用途未核实 |
| 62627 | RAY 1.0 | 0.0022/0.0 | 下行记录为 0.0022 MHz（2.2 kHz），明显是 GHz→MHz 单位错误的数据缺陷，无法判定用途 |
| 64875 | REAL | 450.06/0.0 | 450.06 MHz 下行，运营方与用途未核实 |
| 59106 | RROCI-2 | 8125.0/0.0 | X 波段（8125 MHz）技术试验下行，用途未核实 |
| 62617 | SCOT-1 (SCOT) | 8325.0/0.0 | X 波段（8325 MHz）技术试验下行，用途未核实 |
| 62632 | SIGI | 8255.0/0.0 | X 波段（8255 MHz）技术试验下行，用途未核实 |
| 60507 | TANAGER-1 | 8375.0/0.0 | X 波段（8375 MHz）技术试验下行，用途未核实 |
| 62378 | TANSTAAFL-2 | 15500.0/0.0 | 15.5 GHz 下行，无业余/商业/科学用途的公开证据，用途不明 |
| 60468 | TRANSPORTER-11 OBJECT A | 2247.322/0.0 | 仅批次编号，2.2 GHz 商业搭载载荷，用途不明 |
| 62400 | XCUBE-1 | 8200.0/0.0 | X 波段（8200 MHz）技术试验下行，用途未核实 |

## 5. 落在业余段却被判 drop（需人工确认）

| NORAD | 名字 | 类别 | down/up (MHz) | 理由 |
|---|---|---|---|---|
| 61048 | SPACEMOBILE-002 | 商业通信 | 435.9/0.0 | AST SpaceMobile 商业手机直连卫星，435.9 MHz 落业余段内但用途为商业移动通信 |
| 69591 | SPACEMOBILE-010 | 商业通信 | 435.9/0.0 | AST SpaceMobile 商业手机直连卫星，435.9 MHz 商业链路 |
| 43798 | ASTROCAST 0.1 | 商业通信 | 437.15/0.0 | Astrocast 商业 IoT 星座，437.15 MHz 虽在业余段内但为商业 M2M 下行 |

## 6. 频率双源交叉（只对 keep）

| 结论 | 颗数 | 判定 |
|---|---|---|
| 一致 | 33 | 差 < 1 kHz（区间取端点最近距离） |
| 可疑 | 5 | 1 kHz ≤ 差 < 50 kHz |
| 冲突（数值） | 3 | 差 ≥ 50 kHz |
| 冲突（一方缺失） | 181 | AMSAT 现页无该星频率 |

### 6.1 可疑

| NORAD | 名字 | 本地 down/up | AMSAT down/up | 差 | 来源 |
|---|---|---|---|---|---|
| 43700 | ES'HAIL 2 | 10489.505/2400.005 | 10489.5 / 10490 / 2400 / 2400.5 | 5.0 kHz | https://www.amsat.org/live-linear-satellites/ |
| 39444 | FUNCUBE-1 (AO-73) | 145.935/435.15 | 145.95 / 145.97 / 435.13 / 435.15 | 15.0 kHz | https://www.amsat.org/live-linear-satellites/ |
| 68418 | OPTISAT | 400.356/0.0 | 400.3575 / — | 1.5 kHz | https://www.amsat.org/live-miscellaneous-mode-satellites/ |
| 59112 | SONATE-2 | 145.84/0.0 | 145.825 / 145.825 | 15.0 kHz | https://www.amsat.org/live-digipeater-satellites/ |
| 68261 | TEN-KOH 2 | 435.86/0.0 | 435.875 / 435.915 / 145.895 / 145.935 | 15.0 kHz | https://www.amsat.org/upcoming-satellites/ |

### 6.2 冲突（数值）

| NORAD | 名字 | 本地 down/up | AMSAT down/up | 差 | 来源 | 说明 |
|---|---|---|---|---|---|---|
| 60246 | CATSAT | 437.185/0.0 | 10470 / 5663 | 10032.815 MHz | https://www.amsat.org/live-linear-satellites/ | AMSAT 只列 CatSat 的 S/X 波段转发器（5.663/10.470 GHz），本地 437.185 是遥测下行，两者不是同一链路 |
| 49044 | ISS (NAUKA) | 631.0/0.0 | 437.8 / 145.99 | 193.200 MHz | https://www.amsat.org/live-fm-satellites/ | 名字撞车：本地是 ISS 的 Nauka 模块 631 MHz，对上的是 ISS 的 FM 转发器；AMSAT 无 Nauka 631 MHz 条目 |
| 68456 | PARUS-6U1 | 437.195/0.0 | 145.825 / 145.825 | 291.370 MHz | https://www.amsat.org/upcoming-satellites/ | AMSAT upcoming 页只列 APRS 145.825，本地 437.195 为另一链路；该星仍在测试阶段 |

### 6.3 冲突（一方缺失：AMSAT 当前在役频率页未收录）

| NORAD | 名字 | 本地 down/up | AMSAT 状态 |
|---|---|---|---|
| 56749 | 2023-072G | 435.45/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57200 | 2023-091AL | 435.72/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57168 | 2023-091C | 436.0/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57173 | 2023-091H | 437.402/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57174 | 2023-091J | 435.79/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57179 | 2023-091P | 436.5/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57183 | 2023-091T | 435.05/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61750 | 2024-199R | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63298 | 2025-055H | 437.125/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64882 | 2025-155G | 435.575/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64883 | 2025-155H | 437.162/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64895 | 2025-155V | 436.725/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66993 | 2025-292A | 437.719/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67277 | 2025-313AF | 435.84/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67255 | 2025-313H | 436.74/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67271 | 2025-313Z | 437.2/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68506 | AEPEX | 437.325/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 56964 | AFR-1 | 436.63/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67253 | AIST-2T 1 | 436.09/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67254 | AIST-2T 2 | 435.852/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43768 | AISTECHSAT 2 | 436.73/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61779 | ALTAIR (RS65S) | 435.615/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43681 | AUTCUBE 2 | 437.385/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57195 | AVION KALUGA 650 | 435.615/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 35933 | BEESAT-1 | 435.95/435.95 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40974 | BISONSAT | 437.3755/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40014 | BUGSAT-1 (TITA) | 437.445/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40055 | CANX-4 | 145.89/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40056 | CANX-5 | 145.89/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 41847 | CAS-2T & KS-1Q | 435.71/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61072 | CHAMRAN-1 | 436.74/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61746 | COLIBRI-S (RS67S) | 436.835/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 48274 | CSS (TIANHE) | 145.985/145.85 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57202 | CSTP 1.1 (STC 1.1) | 436.075/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57186 | CSTP 1.2 (STC 1.2) | 436.27/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57175 | CUBEBEL 2 (EU11S) | 436.99/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 39440 | CUBEBUG-2 (LO-74) | 437.445/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 27848 | CUBESAT XI-IV (CO-57) | 437.47/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 28895 | CUBESAT XI-V | 437.345/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57178 | CUBESX-HSE 3 (RS42S) | 436.57/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60242 | CURIUM ONE | 436.24/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 27844 | CUTE-1 (CO-55) | 437.47/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 32785 | CUTE-1.7+APD II (CO-65) | 437.275/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46493 | DEKART | 437.0/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68431 | DISCO-2 | 437.075/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43678 | DIWATA-2B | 145.9/437.5 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40030 | DTUSAT-2 | 2401.835/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43790 | EAGLET-I | 435.2/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43792 | ESEO | 145.895/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 22825 | EYESAT A (AO-27) | 436.795/145.85 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 44885 | FLORIPASAT-1 | 436.1/436.1 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66778 | FORESAIL-1 PRIME | 437.125/437.125 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40967 | FOX-1A (AO-85) | 145.98/435.18 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43770 | FOX-1CLIFF (AO-95) | 145.92/435.3 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 69015 | FRONTIERSAT | 436.15/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68792 | FSI-SAT2 | 437.175/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64880 | GEOSCAN 1 (RS92S1) | 435.97/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64893 | GEOSCAN 3 (RS92S3) | 435.74/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64879 | GEOSCAN 6 (RS92S6) | 436.94/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 39430 | GOMX-1 | 437.25/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 53109 | GREENCUBE (IO-117) | 435.31/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57188 | HORS 1 | 435.3/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57196 | HORS 2 | 435.5/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61753 | HORS 3 (RS81S) | 435.65/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61754 | HORS 4 (RS82S) | 435.7/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67283 | HORS 5 | 435.45/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66670 | HUNITY | 437.39/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66653 | INHA-ROSAT | 437.665/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 62616 | INNOCUBE (TUBSAT-31) | 437.02/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64878 | INNOSAT 16 (RS92S7) | 435.83/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64894 | INNOSAT 3 (RS92S0) | 436.436/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60238 | ISTSAT-1 | 145.895/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 22826 | ITAMSAT (IO-26) | 435.772/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43786 | ITASAT | 145.86/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 35935 | ITUPSAT1 | 437.325/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68417 | JACK-002 | 436.3/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63210 | JINJUSAT-1B | 435.185/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 37839 | JUGNU | 437.275/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66660 | K-HERO | 437.18/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 33499 | KKS-1 (KISEKI) | 437.385/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61769 | KOSAR | 436.74/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 49402 | KOSEN-1 | 435.525/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 67264 | KOWSAR 1.5 | 436.1/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57217 | KUZGTU 1 (RS47S) | 437.1/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 41603 | LAPAN-A3 | 437.325/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 29709 | LAPAN-TUBSAT | 436.075/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 20442 | LUSAT (LO-19) | 437.125/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68798 | MAGNARO-II | 436.325/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60209 | MESAT1 | 435.8/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 52900 | MIMAN | 436.5/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43758 | MINXSS-2 | 437.25/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57184 | MONITOR-2 (RS39S) | 435.815/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 27939 | MOZHAETS 4 (RS22) | 435.79/145.825 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 58810 | NANOFF A | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 58755 | NANOFF B | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40024 | NANOSATC-BR1 | 145.865/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46506 | NETSAT-1 | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46507 | NETSAT-2 | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46505 | NETSAT-3 | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46504 | NETSAT-4 | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 58921 | NEXSAT-1 | 437.25/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60535 | NIGHTJAR | 435.35/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46494 | NORBI | 436.7/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63211 | NUSHSAT1 | 436.2/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 37224 | O/OREOS (USA 219) | 437.305/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60240 | OOV-CUBE (TUBSAT-30) | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60525 | ORESAT0.5 | 436.5/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68795 | ORIGAMISAT-2 | 437.505/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 7530 | OSCAR 7 (AO-7) | 145.975/432.15 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 14129 | PHASE 3B (AO-10) | 145.825/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40042 | POLYITAN-1 | 437.675/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57191 | POLYTECH-UNIVERSE 3 (R*) | 436.55/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40025 | QB50P1 | 145.935/435.047 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40032 | QB50P2 | 145.88/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60476 | QUBE | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43017 | RADFXSAT (FOX-1B) | 145.96/435.25 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 23439 | RADIO ROSTO (RS15) | 29.3525/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 52898 | RANDEV | 436.0285/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43773 | RANGE-A | 437.475/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64535 | ROADS 1 | 145.9/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 64549 | ROADS 2 | 145.9/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60243 | ROBUSTA-3A (MEDITERRAN*) | 436.75/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 44909 | RS-44 & BREEZE-KM R/B | 435.61/145.965 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61785 | RTU MIREA 1 (RS51S) | 436.2/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43188 | S-NET A | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43187 | S-NET B | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43189 | S-NET C | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43186 | S-NET D | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68458 | SAL-E | 436.965/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 46495 | SALSAT | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61784 | SAMSAT-IONOSPHERE (RS7*) | 437.4/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 32791 | SEEDS II (CO-66) | 437.485/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 55104 | SHARJAHSAT-1 | 437.325/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 54153 | SKIF-D | 435.466/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 56745 | SNIPE 2 | 436.0/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 56744 | SNIPE 4 | 437.8/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43784 | SNUGLITE | 437.275/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 52899 | SNUGLITE-II | 436.49/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66661 | SNUGLITE-III | 436.788/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43782 | SNUSAT-2 | 437.625/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 66657 | SPIRONE | 436.65/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 37841 | SRMSAT | 437.425/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 55009 | STAR VIBE | 437.025/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 33498 | STARS (KUKAI) | 437.275/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43679 | STARS-AO | 437.35/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 52897 | STEP CUBE LAB-II | 437.485/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43804 | SUOMI-100 | 437.775/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 57187 | SVYATOBOR 1 (RS60S) | 437.875/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 35932 | SWISSCUBE | 437.505/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 44530 | TAURUS-1 (JINNIUZUO 1) | 436.76/145.82 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 42829 | TECHNOSAT | 435.95/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 25397 | TECHSAT 1B (GO-32) | 435.225/145.85 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 49396 | TEIKYOSAT-4 (OORURI) | 437.45/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43677 | TEN-KOH | 437.39/435.28 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63217 | TEVEL2-1 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63219 | TEVEL2-2 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63218 | TEVEL2-3 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63213 | TEVEL2-4 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63214 | TEVEL2-5 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63215 | TEVEL2-6 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63238 | TEVEL2-7 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63239 | TEVEL2-8 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 63237 | TEVEL2-9 | 436.4/145.97 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 44881 | TIANYAN 01 | 145.915/435.27 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40043 | TIGRISAT | 435.0/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 36799 | TISAT 1 | 145.98/145.98 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 60530 | TORO | 435.41/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 39427 | TRITON-1 | 145.818/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40074 | UKUBE-1 | 145.93/435.0743 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 40012 | UNISAT-6 | 437.4215/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 47945 | UNISAT-7 | 437.425/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 14781 | UOSAT 2 (UO-11) | 145.825/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 39446 | UWE-3 | 437.384/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 43880 | UWE-4 | 435.6/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 61749 | VIZARD-ION (RS68S) | 436.87/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 68797 | WASEDA-SAT-ZERO-II | 437.2/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 36122 | XIWANG-1 (HOPE-1) | 435.675/145.825 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 50466 | XW-3 (CAS-9) | 435.725/145.85 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 32953 | YUBILEINY (RS30) | 435.215/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 49399 | Z-SAT | 145.875/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |
| 39417 | ZACUBE-1 (TSHEPISOSAT) | 437.356/0.0 | 无频率条目（退役或仅见于 OSCAR 编号表） |

## 7. 数据质量问题（顺带发现）

- NORAD 53105 `LARES-2` down=40000.0 MHz —— 低于 20 MHz 或高于 30 GHz，不在任何卫星下行频段，疑单位/解析错误。
- NORAD 62627 `RAY 1.0` down=0.0022 MHz —— 低于 20 MHz 或高于 30 GHz，不在任何卫星下行频段，疑单位/解析错误。
- 项目真源 39428 `Delfi-N3xt`（145.87 MHz）在 App 目录中不存在。
- 项目真源 40931 `LAPAN-A2`（435.88 MHz）在 App 目录中不存在。
- 项目真源 71922 `LILIUM-4`（437.85 MHz）在 App 目录中不存在。
- 重名：`CENTISPACE-1 GROUP 05 O*` 在目录中出现两次（不同 NORAD）。
- 45 颗只有国际编号、无名字（其中 keep 16、drop 29）。

## 8. AMSAT 有、App 目录没有的业余星

| AMSAT 名字 | 频率 | 页面 |
|---|---|---|
| IO-86 | down [[435.88, 435.88]] / up [[145.88, 145.88]] | https://www.amsat.org/live-fm-satellites/ |
| AO-129 | down [[435.9, 435.9]] / up [[435.9, 435.9]] | https://www.amsat.org/live-digipeater-satellites/ |
| KOSTKA | down [[436.87, 436.87]] / up [[436.87, 436.87]] | https://www.amsat.org/live-digipeater-satellites/ |
| JAMX01 | down [[435.175, 435.175]] / up [] | https://www.amsat.org/image-transmitting-satellites/ |
| RS83S | down [[436.32, 436.32]] / up [] | https://www.amsat.org/image-transmitting-satellites/ |
| BY70-4 | down [[437.443, 437.443]] / up [] | https://www.amsat.org/image-transmitting-satellites/ |
| RS59S | down [[435.431, 435.431]] / up [] | https://www.amsat.org/image-transmitting-satellites/ |
| RS66S | down [[436.54, 436.54]] / up [] | https://www.amsat.org/image-transmitting-satellites/ |
| RS90S | down [[437.18, 437.18]] / up [] | https://www.amsat.org/image-transmitting-satellites/ |
| EMISAR | down [[401.334, 401.334]] / up [] | https://www.amsat.org/live-miscellaneous-mode-satellites/ |
| Replicator-2 | down [[400.5, 400.5]] / up [] | https://www.amsat.org/live-miscellaneous-mode-satellites/ |
| T.MicroSat-1 | down [[401.025, 401.025]] / up [] | https://www.amsat.org/live-miscellaneous-mode-satellites/ |
| Lilium-4 | down [[145.825, 145.825]] / up [[145.825, 145.825]] | https://www.amsat.org/upcoming-satellites/ |
| UNNE-1B | down [[436.888, 436.888]] / up [[145.925, 145.925]] | https://www.amsat.org/upcoming-satellites/ |
| BY70-8 | down [[145.95, 145.95]] / up [[435.95, 435.95]] | https://www.amsat.org/upcoming-satellites/ |
| CAS-7C | down [[435.69, 435.69]] / up [[145.9, 145.9]] | https://www.amsat.org/upcoming-satellites/ |
| CRAC-01 | down [[145.98, 145.98]] / up [[435.9, 435.9]] | https://www.amsat.org/upcoming-satellites/ |
| INCA-2 | down [[437.125, 437.125]] / up [[145.9, 145.9]] | https://www.amsat.org/upcoming-satellites/ |
| PARUS-T2 | down [[435.25, 435.25]] / up [[145.98, 145.98]] | https://www.amsat.org/upcoming-satellites/ |
| RIDU-Sat 1 | down [[145.825, 145.825]] / up [[145.825, 145.825]] | https://www.amsat.org/upcoming-satellites/ |

## 9. 方法与局限

- 名字归一后精确匹配（大写、去括号、只留字母数字），不做模糊匹配；`name_mismatch` 表示本地名与 AMSAT 主名不完全一致但归一后命中。
- AMSAT 频率为转发器通带区间，本地值为单点，比较用「点 vs 区间最近端点」，因此 145.935 对 145.950–145.970 这类「遥测点 vs 通带边」会落进可疑档，属口径而非数据错误。
- AMSAT 五个频率页只列**当前在役**卫星；已退役卫星（AO-10/AO-27/LO-19/UO-11 等）只能靠 OSCAR 编号表判身份，无法交叉频率，故计入「一方缺失」。
- 判定器与中间产物在 `%TEMP%\amsat_audit\`（classify.py / crosscheck.py / amsat_entries.json / crosscheck.json），不在项目仓内。
