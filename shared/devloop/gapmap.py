#!/usr/bin/env python3
"""列出版面页的纵向占位/空白带，用于把 780 压到 672。
用法：python gaps.py <page>"""
import io
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LAYOUT = HERE.parent.parent / "doppler-ng" / "app" / "src" / "main" / "assets" / "layout"


def strip_jsonc(s: str) -> str:
    out, i, n, in_str = [], 0, len(s), False
    while i < n:
        c = s[i]
        if in_str:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(s[i + 1]); i += 2; continue
            if c == '"':
                in_str = False
            i += 1; continue
        if c == '"':
            in_str = True; out.append(c); i += 1; continue
        if c == "/" and i + 1 < n and s[i + 1] == "/":
            while i < n and s[i] != "\n":
                i += 1
            continue
        out.append(c); i += 1
    return "".join(out)


def load(page):
    p = LAYOUT / f"{page}.json"
    return json.loads(strip_jsonc(io.open(p, encoding="utf-8").read()))["screens"][page]["nodes"]


def main(page):
    nodes = load(page)
    rows = sorted(((nd.get("y", 0), nd.get("y", 0) + nd.get("h", 0), nd) for nd in nodes),
                  key=lambda r: (r[0], r[1]))
    bottom = max(r[1] for r in rows)
    print(f"== {page}: {len(nodes)} nodes, 最底 {bottom}")
    cur = 0
    for y0, y1, nd in rows:
        if y0 > cur:
            gap = y0 - cur
            mark = "  <<< 可压" if gap >= 8 else ""
            print(f"  空白 y={cur:3}..{y0:3}  {gap:3}dp{mark}")
        if y1 > cur:
            cur = y1
    if cur < bottom:
        print(f"  空白 y={cur}..{bottom}")

    # 每 40dp 一条的水平占用直方图，帮助判断哪段是"整页都空"
    print("-- 纵向占用（每 10dp 一行，数字=该带内节点数）")
    for band in range(0, 800, 10):
        cnt = sum(1 for r in rows if r[0] < band + 10 and r[1] > band)
        print(f"  {band:3}-{band+10:3} {'#' * min(cnt, 40)} {cnt}")


if __name__ == "__main__":
    main(sys.argv[1])
