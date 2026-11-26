#!/usr/bin/env python3
"""把 doppler-ng 的版面 JSON（带 // 注释的 JSONC）读进来，按 y 排序列出节点。
用法：python dump_layout.py <page|all>"""
import io
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LAYOUT = HERE.parent.parent / "doppler-ng" / "app" / "src" / "main" / "assets" / "layout"


def strip_jsonc(s: str) -> str:
    out = []
    i, n = 0, len(s)
    in_str = False
    while i < n:
        c = s[i]
        if in_str:
            out.append(c)
            if c == "\\":
                if i + 1 < n:
                    out.append(s[i + 1])
                    i += 2
                    continue
            elif c == '"':
                in_str = False
            i += 1
            continue
        if c == '"':
            in_str = True
            out.append(c)
            i += 1
            continue
        if c == "/" and i + 1 < n and s[i + 1] == "/":
            while i < n and s[i] != "\n":
                i += 1
            continue
        if c == "/" and i + 1 < n and s[i + 1] == "*":
            i += 2
            while i + 1 < n and not (s[i] == "*" and s[i + 1] == "/"):
                i += 1
            i += 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def load(path: Path):
    return json.loads(strip_jsonc(io.open(path, encoding="utf-8").read()))


def show(page: str):
    path = LAYOUT / f"{page}.json"
    doc = load(path)
    body = doc["screens"][page]
    nodes = body["nodes"]
    print(f"== {page}.json  {len(nodes)} nodes  keys={list(body.keys())}")
    rows = []
    for idx, nd in enumerate(nodes):
        y = nd.get("y", 0)
        h = nd.get("h", 0)
        rows.append((y, idx, nd))
    rows.sort()
    for y, idx, nd in rows:
        t = nd.get("type", "?")
        txt = (nd.get("text") or "")[:26].replace("\n", " ")
        ident = nd.get("id") or nd.get("name") or ""
        print(f"  [{idx:3d}] y={y:4} h={nd.get('h', 0):4} x={nd.get('x', 0):4} w={nd.get('w', 0):4} "
              f"{t:<8} {('id=' + ident) if ident else '':<22} {txt}")


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "all"
    pages = [p.stem for p in sorted(LAYOUT.glob("*.json"))] if what == "all" else [what]
    for p in pages:
        show(p)
        print()
