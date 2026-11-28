#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把仿真跑出来的帧缓冲截图 + 检查日志，做成一个双击就能看的 HTML 报告。

给谁看：不懂代码的操作员（YG）。他要知道三件事：
  1) 这趟跑绿了没有（顶部三块统计）；
  2) 仿真电台的屏长什么样（六张截图，按场景顺序，每张下面写这一步在验什么）；
  3) 到底一条一条查了什么（下面折叠的完整清单）。

输入（都由 bash firmware/tests/sim/build.sh all 产出）：
  firmware/tests/sim/out/shots/*.pgm   128x56 的 P5 帧缓冲快照（sim_main.c 的 dump_fb 写的）
  firmware/tests/sim/out/all.log       仿真 stdout（含 [ PASS ] / [ FAIL ] / [ SKIP ] 行）

输出：
  shared/devloop/evidence/sim-report.html   自包含（PNG 以 base64 内嵌，单独拷走也能看）

用法：
  python firmware/tests/sim/report.py
可选参数：
  --log PATH   换一份 all.log
  --shots DIR  换一个截图目录
  --out PATH   换输出路径
"""

from __future__ import annotations

import base64
import io
import os
import re
import subprocess
import sys
from datetime import datetime
from pathlib import Path

# Windows 控制台默认 GBK，报告里的中文（场景①…）会把它噎死。先钉成 UTF-8。
for stream in (sys.stdout, sys.stderr):
    try:
        stream.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

SIM = Path(__file__).resolve().parent          # firmware/tests/sim
ROOT = SIM.parents[2]                          # 仓库根
OUT = SIM / "out"
DEFAULT_SHOTS = OUT / "shots"
DEFAULT_LOG = OUT / "all.log"
DEFAULT_DEST = ROOT / "shared" / "devloop" / "evidence" / "sim-report.html"

# 场景顺序 = 操作员看这张屏的顺序，不是文件名排序。
# 第三个字段是"这一步在验什么"，写给不看代码的人。
SCENES = [
    ("01-ready", "就绪页", "进页之后停在这里。屏上该有表项名、收/发频点、仰角、亚音、AOS 时刻、过境剩余时长 —— 验的是“一进页，表里的内容就已经在屏上”。"),
    ("02-prelisten", "预听页", "长按 M 进预听：上行频点、功率档、亚音、AOS、EXIT 提示都在。这张验的是“预听页的版面，尤其是上行频点那一格真的印出来了”。"),
    ("03-tracking", "追踪页（有信号）", "短按 M 开跑，收频跟着多普勒走。屏上大字频点、EL/AZ/速度/频偏、步进与带宽常驻 —— 验的是“真跑起来的时候每一格都有字，不是空白页”。"),
    ("04-ais", "AOS 到点自动开跑", "武装后一直停在预听页，AOS 归零的那一瞬屏上自己翻成追踪页：EL 还是 0、频偏还是 0，频点已经跳到 AOS 样点 —— 验的是“到点真会自己开跑，不用人再按一次 M”。"),
    ("05-done", "完成态", "过境跑完进尾音页（POST）：屏上留的是尾音会话的上行频点 —— 验的是“跑完之后不是满屏残留，也不是空白”。"),
    ("06-table", "表项内容页", "按 ▼ 切到第 2 条表项（纯接收，上行 = 0），屏上换成这一条的内容 —— 验的是“换条目，屏上的字真的跟着换”。"),
]

BADGE = {
    "PASS": ("#2fb344", "#05210f", "通过"),
    "FAIL": ("#e0384a", "#2a0709", "失败"),
    "SKIP": ("#d6a41f", "#2a2004", "跳过"),
}


def die(msg: str) -> "None":
    print("[报告] " + msg, file=sys.stderr)
    raise SystemExit(2)


def find_bash() -> str:
    return "bash"


def git(*args: str) -> str:
    try:
        return subprocess.check_output(
            ["git", *args], cwd=str(ROOT), stderr=subprocess.DEVNULL, text=True
        ).strip()
    except Exception:
        return ""


def load_pgm(path: Path):
    """读 P5 PGM，返回 (width, height, rows_of_bool)。按真实位序解：dump_fb 已按
    pixel(x,y) = gFrameBuffer[y>>3][x] bit (y&7) 展开过，这里只认文件里的字节。"""
    data = path.read_bytes()
    if not data.startswith(b"P5"):
        die(f"{path} 不是 P5 PGM（头不对）")
    fields = []
    i = 2
    while len(fields) < 3:
        while i < len(data) and data[i : i + 1].isspace():
            i += 1
        if data[i : i + 1] == b"#":
            while i < len(data) and data[i] != 0x0A:
                i += 1
            continue
        j = i
        while j < len(data) and not data[j : j + 1].isspace():
            j += 1
        fields.append(int(data[i:j]))
        i = j
    i += 1  # 单个空白
    w, h, maxv = fields
    body = data[i : i + w * h]
    if len(body) < w * h:
        die(f"{path} 像素数据不足：要 {w*h} 字节，只有 {len(body)}")
    rows = [[body[y * w + x] > (maxv // 2) for x in range(w)] for y in range(h)]
    return w, h, rows


def render_png(rows, w: int, h: int, scale: int = 4) -> bytes:
    """4 倍最近邻放大，点绿底黑的 LCD 观感（位序不变，只是上色）。"""
    try:
        from PIL import Image
    except Exception:
        die("缺 Pillow：需要 Pillow 才能把 PGM 转 PNG（bundled python 自带）")
    im = Image.new("L", (w, h), 0)
    px = im.load()
    for y in range(h):
        row = rows[y]
        for x in range(w):
            if row[x]:
                px[x, y] = 255
    im = im.resize((w * scale, h * scale), Image.NEAREST)
    lit = Image.new("RGB", im.size, (124, 255, 158))
    dark = Image.new("RGB", im.size, (8, 18, 12))
    out = Image.composite(lit, dark, im)
    buf = io.BytesIO()
    out.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


CHECK_RE = re.compile(r"\[ (PASS|FAIL|SKIP) \]\s*(.*)$")


def parse_log(path: Path):
    """把日志切成 [(组名, [(状态, 文本, 原始行号)])]，组名来自 '# 场景…' / '# 表项…'。"""
    counts = {"PASS": 0, "FAIL": 0, "SKIP": 0}
    groups = []
    cur_name = "开头（准备）"
    cur = []
    with path.open("r", encoding="utf-8", errors="replace") as f:
        for lineno, line in enumerate(f, 1):
            s = line.strip()
            m = CHECK_RE.search(s)
            if m:
                st, txt = m.group(1), m.group(2).strip()
                counts[st] += 1
                cur.append((st, txt, lineno))
                continue
            if s.startswith("# 场景") or s.startswith("# 表项") or s.startswith("# 本场"):
                if cur:
                    groups.append((cur_name, cur))
                    cur = []
                cur_name = s[2:].strip()
    if cur:
        groups.append((cur_name, cur))
    return counts, groups


def human_time(ts: float) -> str:
    return datetime.fromtimestamp(ts).strftime("%Y-%m-%d %H:%M:%S")


def build_html(counts, groups, shots, log_path, dest):
    total = counts["PASS"] + counts["FAIL"] + counts["SKIP"]
    ok = counts["FAIL"] == 0
    verdict = "全绿" if ok else "有红灯"
    verdict_col = "#3ddc84" if ok else "#ff5c5c"

    branch = git("rev-parse", "--abbrev-ref", "HEAD") or "(未知分支)"
    commit = git("rev-parse", "--short", "HEAD") or "(未知提交)"
    log_time = human_time(log_path.stat().st_mtime) if log_path.exists() else "(没有日志)"

    cards = []
    for name, title, note in SCENES:
        shot = shots.get(name)
        if shot is None:
            body = '<div class="missing">这次没跑到这张（场景没执行到，或者 dump_fb 没写出去）</div>'
            dim = " dim"
        else:
            b64, w, h = shot
            body = (
                f'<img alt="{name}" src="data:image/png;base64,{b64}">'
                f'<div class="meta">{name}.pgm · {w}×{h} 像素 · 放大 4 倍最近邻</div>'
            )
            dim = ""
        cards.append(
            f'<section class="shot{dim}">'
            f'<h3><span class="num">{name.split("-")[0]}</span> {title}</h3>'
            f'<p class="what">{note}</p>{body}</section>'
        )

    stat_cards = ""
    for st in ("FAIL", "SKIP", "PASS"):
        col, bg, label = BADGE[st]
        stat_cards += (
            f'<div class="stat" style="border-color:{col};background:{bg}">'
            f'<div class="n" style="color:{col}">{counts[st]}</div>'
            f'<div class="l">{label}</div></div>'
        )

    detail_html = []
    for gname, rows in groups:
        inner = "".join(
            f'<li class="{st.lower()}"><span class="tag">{st}</span>'
            f'<span class="txt">{txt}</span><span class="ln">L{lineno}</span></li>'
            for st, txt, lineno in rows
        )
        gp = sum(1 for st, _, _ in rows if st == "PASS")
        gf = sum(1 for st, _, _ in rows if st == "FAIL")
        gs = sum(1 for st, _, _ in rows if st == "SKIP")
        mark = "🔴" if gf else ("🟡" if gs else "🟢")
        detail_html.append(
            f'<details{" open" if gf else ""}><summary>{mark} {gname} '
            f'<span class="cnt">{gp} 通过 / {gf} 失败 / {gs} 跳过</span></summary>'
            f'<ul class="checks">{inner}</ul></details>'
        )

    return f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>多普勒仿真报告 · {log_time}</title>
<style>
  :root {{ color-scheme: dark; }}
  * {{ box-sizing: border-box; }}
  body {{ margin: 0; background: #0a0f12; color: #d7e2e8;
         font: 15px/1.6 "Segoe UI", "Microsoft YaHei", system-ui, sans-serif; }}
  header {{ padding: 28px 32px 18px; border-bottom: 1px solid #17242b; }}
  h1 {{ margin: 0 0 6px; font-size: 26px; letter-spacing: .5px; }}
  h1 .v {{ color: {verdict_col}; }}
  .sub {{ color: #7f949f; font-size: 13px; }}
  .sub code {{ color: #9fb6c2; background: #111b20; padding: 1px 6px; border-radius: 4px; }}
  .stats {{ display: flex; gap: 14px; margin: 18px 0 4px; flex-wrap: wrap; }}
  .stat {{ min-width: 118px; padding: 12px 18px; border: 1px solid; border-radius: 10px; }}
  .stat .n {{ font-size: 30px; font-weight: 700; line-height: 1.1; }}
  .stat .l {{ font-size: 12px; color: #8fa3ad; letter-spacing: 1px; }}
  main {{ padding: 10px 32px 60px; }}
  h2 {{ margin: 34px 0 12px; font-size: 18px; color: #b9cdd7; font-weight: 600;
        border-left: 3px solid #3ddc84; padding-left: 10px; }}
  .grid {{ display: grid; grid-template-columns: repeat(auto-fill, minmax(430px, 1fr)); gap: 18px; }}
  .shot {{ background: #0e171c; border: 1px solid #17242b; border-radius: 12px; padding: 14px 16px 16px; }}
  .shot.dim {{ opacity: .55; }}
  .shot h3 {{ margin: 0 0 8px; font-size: 16px; color: #e6f1f6; }}
  .shot .num {{ display: inline-block; background: #1c2c33; color: #7cff9e;
                border-radius: 6px; padding: 1px 8px; margin-right: 8px; font-size: 13px; }}
  .shot .what {{ margin: 0 0 12px; font-size: 13px; color: #92a6b0; min-height: 42px; }}
  .shot img {{ width: 100%; image-rendering: pixelated; border-radius: 8px;
               border: 1px solid #22343c; display: block; background: #08120c; }}
  .meta {{ margin-top: 8px; font-size: 11.5px; color: #63787f; font-family: ui-monospace, Consolas, monospace; }}
  .missing {{ padding: 40px 10px; text-align: center; color: #b9852f;
              border: 1px dashed #4a3a12; border-radius: 8px; font-size: 13px; }}
  details {{ background: #0e171c; border: 1px solid #17242b; border-radius: 10px;
             margin: 10px 0; padding: 6px 14px; }}
  details summary {{ cursor: pointer; padding: 8px 0; font-size: 14px; color: #cfe0e8; }}
  details summary .cnt {{ color: #6f8790; font-size: 12px; margin-left: 8px; }}
  ul.checks {{ list-style: none; margin: 4px 0 12px; padding: 0; }}
  ul.checks li {{ display: flex; gap: 10px; padding: 4px 0; border-top: 1px solid #142127;
                  font-size: 13px; align-items: baseline; }}
  .tag {{ flex: 0 0 52px; text-align: center; border-radius: 4px; font-size: 11px;
          letter-spacing: .5px; padding: 1px 0; }}
  li.pass .tag {{ color: #3ddc84; background: #0c2417; }}
  li.fail .tag {{ color: #ff6b6b; background: #2a0b0d; }}
  li.skip .tag {{ color: #e2b33c; background: #241c06; }}
  li.fail .txt {{ color: #ffb3b3; }}
  .txt {{ flex: 1 1 auto; }}
  .ln {{ flex: 0 0 auto; color: #4b5f66; font-size: 11px;
         font-family: ui-monospace, Consolas, monospace; }}
  footer {{ padding: 0 32px 40px; color: #52666d; font-size: 12px; }}
</style>
</head>
<body>
<header>
  <h1>多普勒仿真报告 · <span class="v">{verdict}</span></h1>
  <div class="sub">
    分支 <code>{branch}</code> · 提交 <code>{commit}</code> · 跑于 {log_time} ·
    共 {total} 条检查 · 日志 <code>{log_path.name}</code>
  </div>
  <div class="stats">{stat_cards}</div>
</header>
<main>
  <h2>仿真电台的屏（按场景顺序）</h2>
  <div class="grid">{''.join(cards)}</div>
  <h2>完整检查清单（点开看每一条）</h2>
  {''.join(detail_html)}
</main>
<footer>
  截图来自固件自己的帧缓冲 gFrameBuffer[7][128]，按 pixel(x,y) = 第 y&gt;&gt;3 行、第 x 列、bit (y&amp;7) 解出来的；
  灰的是这次没跑到的场景。重跑：双击仓库根的 run_sim.bat。
</footer>
</body>
</html>
"""


def main(argv):
    log_path = DEFAULT_LOG
    shots_dir = DEFAULT_SHOTS
    dest = DEFAULT_DEST
    i = 1
    while i < len(argv):
        a = argv[i]
        if a == "--log" and i + 1 < len(argv):
            log_path = Path(argv[i + 1]); i += 2
        elif a == "--shots" and i + 1 < len(argv):
            shots_dir = Path(argv[i + 1]); i += 2
        elif a == "--out" and i + 1 < len(argv):
            dest = Path(argv[i + 1]); i += 2
        else:
            die(f"看不懂的参数：{a}（可用：--log / --shots / --out）")

    if not log_path.exists():
        die(f"找不到 {log_path}\n       先在仓库根跑：bash firmware/tests/sim/build.sh all")

    counts, groups = parse_log(log_path)

    shots = {}
    for name, _title, _note in SCENES:
        pgm = shots_dir / f"{name}.pgm"
        if not pgm.exists():
            continue
        w, h, rows = load_pgm(pgm)
        png = render_png(rows, w, h)
        # 顺手落一份独立 PNG：不看报告也能直接双击看屏（out/shots/<name>.png）
        png_path = pgm.with_suffix(".png")
        png_path.write_bytes(png)
        shots[name] = (base64.b64encode(png).decode("ascii"), w, h)

    dest.parent.mkdir(parents=True, exist_ok=True)
    html = build_html(counts, groups, shots, log_path, dest)
    dest.write_text(html, encoding="utf-8")

    print(f"[报告] 检查：{counts['PASS']} 通过 / {counts['FAIL']} 失败 / {counts['SKIP']} 跳过")
    print(f"[报告] 截图：{len(shots)}/{len(SCENES)} 张（{shots_dir}，同名 .png 已放大 4 倍落盘）")
    print(f"[报告] 写出：{dest}（{dest.stat().st_size // 1024} KB，自包含）")
    return 0 if counts["FAIL"] == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
