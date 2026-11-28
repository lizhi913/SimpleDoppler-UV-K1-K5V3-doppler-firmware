# TLE 数据源说明（PC 工具 `refresh_tle.py`）

> **给谁看**：要更新「简单多普勒」PC 端星历缓存的人；以及想搞清「哪个源还能用」的人。
> **解决什么**：每个源的**真实地址**、优先级、默认跑不跑、本机能不能直连，以及跑完之后到底写了哪个文件。
> **怎么用**：先看第 0 节的一行命令；要调参数查第 2 节；源挂了查第 7 节实测表。
> **证据口径**：每条都跟 `pctool/app/refresh_tle.py:行号` / `pctool/app/tle_sources.py:行号` 或 2026-11-28 的本机 curl 实测。

术语：**TLE**＝两行轨道根数（卫星位置的计算输入）；**历元（epoch）**＝这组根数测定的时刻，越老越不准；
**批量源**＝一次返回几十到上万颗星的接口；**单星源**＝一次只查一颗 NORAD 号。

## 0 一行版

```
cd pctool/app
python refresh_tle.py                 # 跑默认源，写 tle_cache.json
python refresh_tle.py --list          # 只打印源表，不联网
python refresh_tle.py --stale 7       # 只补历元超过 7 天的星
```

产物只有**一个**：`pctool/app/tle_cache.json`（`refresh_tle.py:74` `CACHE`）；GUI 从它读星历（`doppler_tool.py:452-457` 取它的 mtime 当「星历时间」）。

## 1 源表（8 个，全部来自代码）

`tle_sources.py:254-292` 的 `SOURCES`，字段顺序：名字 / 地址 / 解析器 / 优先级 / 参与默认刷新 / 说明。

| 优先级 | 名字 | 真实地址 | 默认跑 | 本机 2026-11-28 实测 |
|---|---|---|---|---|
| 10 | `amsat_nasabare` | `https://www.amsat.org/tle/current/nasabare.txt` | 是 | **能直连**：200 / 14,289 B / 1.06 s，约 97 颗 |
| 20 | `celestrak_gp` | `https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=json` | 是 | **能直连**：200 / 41,700 B / 5.11 s |
| 30 | `celestrak_tle` | 同上，`FORMAT=tle` | 是 | **能直连**：200 / 16,128 B / 3.41 s |
| 40 | `celestrak_satnogs` | 同上，`GROUP=satnogs&FORMAT=tle` | 是 | **能直连**：200 / 104,664 B / 8.98 s |
| 50 | `celestrak_active` | 同上，`GROUP=active&FORMAT=tle` | 是 | 200 但**太大**：30 s 只下 851,748 / 2,657,256 B，默认 25 s 超时必然失败 |
| 60 | `celestrak_stations` | 同上，`GROUP=stations&FORMAT=tle` | 是 | [待确认]：本轮没单独测。确认方法：`curl -m 25 -o /dev/null -w "%{http_code} %{size_download} %{time_total}\n" "https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=tle"` |
| 70 | `satnogs` | `https://db.satnogs.org/api/tle/?format=json` | 否（`--extra` 才跑） | 200 但**很慢**：30 s 只下 507,049 / 523,702 B；代码给它单独放 180 s（`tle_sources.py:287`） |
| 90 | `tleapi` | `https://tle.ivanstanojevic.me/api/tle/{norad}` | 否（只给缺失的单星补） | [待确认]：本轮没测单星。批量会撞 508（代码注释 `tle_sources.py:291`） |

地址模板在 `tle_sources.py:41-45`：`CELESTRAK_GP = "https://celestrak.org/NORAD/elements/gp.php?GROUP={group}&FORMAT={fmt}"`、`TLEAPI`、`SATNOGS_TLE`。

> **上一版文档写的「CelesTrak 五源全灭、TCP 连不上」是错的**：那是 2026-10-27 那天的网络状况，不是接口死了。今天的实测四个 CelesTrak 分组全部 200。

## 2 参数（照这个写法，别照文件头注释）

`refresh_tle.py:406-432` 的真实解析逻辑：

| 参数 | 实际接受的写法 | 行为 |
|---|---|---|
| `--list` | `--list` | 打印源表并退出，不联网（`:410-411`） |
| `--check` | `--check` | 只读缓存算历元年龄（`:438-439`，`:240`）。2026-11-28 修掉崩溃，现在 rc=0；守卫 `pctool/verify/verify_tle_check.py` |
| `--stale` | `--stale` 或 `--stale 7` 或 `--stale=7` | 只补历元超龄的星，门槛默认 `PC_TTL_DAYS=14`（`:427-432`，`:88`） |
| `--timeout` | `--timeout 15` 或 `--timeout=15` | 单请求超时秒数，默认 25（`:419-422`） |
| `--only` | `--only=名字,名字` 或 `--only 名字,名字`（2026-11-28 起两种都认） | 只跑指定源（`:423-430`） |
| `--skip` | `--skip=名字,名字` 或 `--skip 名字,名字`（同上） | 跳过指定源（`:431-434`） |
| `--extra` | `--extra` | 额外跑 SatNOGS 大库，只补已知星（`:415`） |
| `--extra-all` | `--extra-all` | 跑 SatNOGS 并全量并入，列表会从近百条涨到上千条（`:416`） |
| `--resync` | `--resync` | 兼容参数，只提示 App assets 现在由别的脚本生成（`:409`） |

**历史坑（2026-11-28 已修）**：早先 `--only amsat_nasabare` 带空格的写法会被静默忽略——解析只看 `startswith("--only=")`，于是八个源照跑。现在两种写法都认（`:427-434`），守卫 `pctool/verify/verify_tle_check.py` 有断言；文件头注释（`:17-18`）的示例可以照抄了。

## 3 合并与取舍

- 少于 `MIN_SATS=50` 颗就认为这批结果不可用（`refresh_tle.py:87`）。
- 缓存里已有的星，本次没被任何源覆盖到的，会从旧缓存补回来（`merge_cached`，`doppler_tool.py:801-812` 的注释写的就是这件事）：CelesTrak amateur 分组只回 96 颗、不含 67287 RS90S，AMSAT 回 97 颗，靠合并才凑出可用的库。
- 元数据 `_sources` 记每个源**最后一次**结果，`--skip` 掉不会把它写成「挂了」（`refresh_tle.py:172-174`）。
- 本机缓存现状（`python -c` 直接读 json）：**15,965 条 / 3,385,255 B / mtime 2026-11-28 01:42:05**。注意 `doppler_tool.py:806` 注释里写的是「15,985 条」，与实际差 20 条，以实测为准。

## 4 只写 tle_cache.json

`refresh_tle.py:322-331` 的 `write_outputs` 只落 `pctool/app/tle_cache.json`；写 App assets（`tles.json`）那段已经删掉，`:470-477` 里 `--resync` 也只是提示。上一版文档说「写两份」是旧行为。

App 侧的星表另有生成脚本，不在本文件范围。

## 5 `--check` 崩溃（2026-11-28 已修，留档）

```
cd pctool/app
python refresh_tle.py --check
# ValueError，traceback 最后一行为 refresh_tle.py:130
```

真因（复现确认，不是标志位问题）：缓存的 TLE 第二行里有截断/混行的坏记录，`:215-216` 的深空筛选把坏行喂给 `period_min()`，`float(line2[52:63])` 抛 `ValueError`。traceback 末行落在 `refresh_tle.py:130`。
**绕过**（不改代码，自己算年龄）：

```
python -c "import json,datetime,re,sys;d=json.load(open('tle_cache.json',encoding='utf-8'));s=d.get('sats',d);now=datetime.datetime.utcnow();rows=[];rows=[(k,v.get('epoch',''),v.get('name','')) for k,v in (s.items() if isinstance(s,dict) else [])];print(len(rows))"
```

（具体字段名以 `tle_cache.json` 顶层为准；这条命令只做条数统计，年龄分档请照 `:240-300` 的 `check()` 逻辑自己补。）**已修（2026-11-28）**：`period_min()` 取不到周期时返回 `0.0` 而不是抛异常（坏行自然被 `>= 225` 过滤掉）；`--only`/`--skip` 同时接受空格形式。守卫 `pctool/verify/verify_tle_check.py` 六项断言全过（`--check` 真跑、退出码 0）。反控：把 `period_min` 换回旧实现，对同一段坏行 `'x'*69` 立刻 `ValueError`。

## 6 联网行为（重试/兜底/超时）

| 项 | 值 | 证据 |
|---|---|---|
| 请求头 | 伪装 Mozilla UA | `tle_sources.py` 头部 UA 常量 |
| 先探 TCP | `probe_host` 解析 IP 后再连，探测 5 s | `tle_sources.py:310-314` |
| 默认超时 | 25 s | `refresh_tle.py:413` `DEFAULT_TIMEOUT` |
| SatNOGS 超时 | 180 s | `tle_sources.py:287` `timeout=180` |
| 失败重试 | 1 次 | `tle_sources.py` 抓取循环 |
| urllib 不行就换 curl | `curl --ssl-no-revoke`（Windows 证书吊销检查会掐 TLS） | `tle_sources.py:11` |
| 小于 200 B 视为失败 | `MIN_BODY=200` | `tle_sources.py:39` |

## 7 结论：现在该怎么用

1. 默认跑（不带参数）就够：AMSAT + CelesTrak amateur/satnogs 三个能直连的源足够凑出可用的业余星表。
2. `celestrak_active` 建议 `--skip=celestrak_active`：2.6 MB，25 s 下不完，白等一轮超时。
3. 需要卫星更多才加 `--extra`（SatNOGS 1700 条，40~180 s）。
4. 只想补几颗老历元的星，用 `--stale 7`，比全量快一个数量级。
5. **不需要手动下载任何文件**：所有源都是 HTTP 直连。唯一需要手动的是「网络本身不通」——那种情况下把已有的 `tle_cache.json` 从别处拷过来即可，格式就是本文件的产物格式。

## 8 没验的 [待确认]

| 项 | 怎么才能确认 |
|---|---|
| `celestrak_stations` 本机能否直连 | 第 1 节给的 curl 命令，看返回码/字节数/耗时 |
| `tleapi` 单星查询是否仍可用 | `curl -m 25 "https://tle.ivanstanojevic.me/api/tle/25544"`，看是否 200 且含 `line1` |
| `--check` 崩溃是否已在别处修 | `git log --oneline -- pctool/app/refresh_tle.py`，或修完再跑一次 `--check` 看退出码是否 0 |
