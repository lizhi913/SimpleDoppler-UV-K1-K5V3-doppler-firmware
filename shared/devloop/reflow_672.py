#!/usr/bin/env python3
"""把 7 个版面 JSON 从 780 压到 672（原地改 y/h，保留注释与排版风格）。

设计基准 360×780 → 360×672，是为了在本机（页面区 672dp）等比 1:1 铺满、
不留右侧黑边、也不压扁字形。改动只碰 y/h 数值，不动节点顺序与注释。

用法：
  python verify/reflow_672.py --dry      # 只打印将要改的节点
  python verify/reflow_672.py --apply
  python verify/reflow_672.py --check    # 只跑几何检查
"""
import io
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LAYOUT = HERE.parent.parent / "doppler-ng" / "app" / "src" / "main" / "assets" / "layout"

H_OLD = 780.0
H_NEW = 672.0
DY = H_OLD - H_NEW  # 108

# 逐页显式表：节点下标 → (新 y, 新 h, 是否只改 h?)。
# 下标来自 verify/dump_layout.py 的编号（= JSON 里的出现顺序）。
EXPLICIT = {
    "sky": {
        2: (34, 320),     # 天图圆盘画布：390 → 320，给下面的图例/选中卡腾位置
    },
    "list": {
        22: (170, 502),   # 卫星列表（可滚动）缩到页底
        23: (250, 422),   # 时刻表列表
        24: (0, 672),     # 整页背景
        25: (0, 672),     # 整页点空白收键盘
        27: (466, 206),   # 空状态卡背景
    },
    "detail": {
        24: (292, 316),   # 过境列表
        25: (608, 64),    # 页脚条
        26: (618, 44),    # 名单按钮
        27: (618, 44),    # 写入按钮
    },
    "settings": {
        4: (56, 582),     # 设置列表
        6: (637, 1),      # 分隔线
        5: (638, 34),     # 页脚条
        7: (647, 16),     # 页脚提示
    },
    "sstv": {
        3: (70, 200),     # 图像画布        4: (280, 8),      # 进度条
        5: (292, 14),
        6: (292, 14),
        7: (310, 6),
        8: (328, 48),     # 收听/停止
        9: (328, 48),     # 模式选择
        10: (386, 40),
        11: (386, 40),
        12: (434, 16),
        13: (434, 16),
        14: (496, 176),   # 收到列表
    },
    "track": {
        5: (48, 180),     # 罗盘：264 → 180
        6: (232, 12),     # 提示
        7: (248, 12), 9: (248, 12),
        8: (260, 24), 10: (260, 24),
        11: (288, 12), 13: (288, 12),
        12: (300, 24), 14: (300, 24),
        15: (328, 12), 17: (328, 12),
        16: (340, 24), 18: (340, 24),
        19: (368, 12), 21: (368, 12),
        20: (380, 24), 22: (380, 24),
        23: (408, 12), 25: (408, 12),
        24: (420, 24), 26: (420, 24),
        27: (446, 14), 28: (446, 14),
        29: (462, 8),     # 进度条
        30: (474, 14),    # 脚本轨迹
        31: (492, 18),    # 微调标签
        32: (490, 30), 33: (490, 30), 34: (490, 30),
        35: (524, 32),    # 停止模拟 / 重新模拟
        36: (532, 16),    # 演示电台
        39: (560, 13),    # 已推 N 帧
        37: (576, 12),    # 连接提示
        38: (590, 12),    # 留档说明
        40: (604, 68),    # 页脚条
        41: (604, 1),     # 页脚描边
        42: (616, 44),    # 记一笔
        43: (616, 44),    # 交还
    },
}

# 分段平移：page → [(y_min, y_max, dy), ...]，只对未出现在 EXPLICIT 里的节点生效
SHIFT = {
    "sky": [(-70, 430, 564), (-DY, 604, 900)],
    "map": [(-DY, 604, 900)],
}


def node_spans(text):
    """返回 nodes 数组里每个节点对象 (start, end) 的字符区间。"""
    i = text.index('"nodes"')
    i = text.index("[", i)
    spans, depth, start = [], 0, None
    j = i
    in_str = False
    while j < len(text):
        c = text[j]
        if in_str:
            if c == "\\":
                j += 2
                continue
            if c == '"':
                in_str = False
            j += 1
            continue
        # 注释里也会有花括号（例如 "// 顶部 {sat.name}"），必须跳过
        if c == "/" and j + 1 < len(text) and text[j + 1] == "/":
            while j < len(text) and text[j] != "\n":
                j += 1
            continue
        if c == "/" and j + 1 < len(text) and text[j + 1] == "*":
            j += 2
            while j + 1 < len(text) and not (text[j] == "*" and text[j + 1] == "/"):
                j += 1
            j += 2
            continue
        if c == '"':
            in_str = True
        elif c == "{":
            if depth == 0:
                start = j
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0 and start is not None:
                spans.append((start, j + 1))
                start = None
        elif c == "]" and depth == 0:
            break
        j += 1
    return spans


def get_num(chunk, key, default=0):
    m = re.search(r'"%s"\s*:\s*(-?\d+(?:\.\d+)?)' % key, chunk)
    return float(m.group(1)) if m else default


def set_num(chunk, key, value):
    pat = re.compile(r'("%s"\s*:\s*)(-?\d+(?:\.\d+)?)' % key)
    if not pat.search(chunk):
        raise SystemExit(f'节点里没有 "{key}" 字段：{chunk[:80]}')
    sval = str(int(value)) if float(value).is_integer() else str(value)
    return pat.sub(lambda m: m.group(1) + sval, chunk, count=1)


def load_text(page):
    return io.open(LAYOUT / f"{page}.json", encoding="utf-8").read()


def plan(page):
    """返回 [(idx, old_y, old_h, new_y, new_h)]。"""
    text = load_text(page)
    spans = node_spans(text)
    out = []
    for idx, (a, b) in enumerate(spans):
        chunk = text[a:b]
        if chunk.lstrip().startswith("//"):
            continue
        y, h = get_num(chunk, "y"), get_num(chunk, "h")
        ny, nh = y, h
        if idx in EXPLICIT.get(page, {}):
            ny, nh = EXPLICIT[page][idx]
        else:
            for dy, lo, hi in SHIFT.get(page, []):
                if lo <= y < hi:
                    ny = y + dy
                    break
            # 跨到底部之外的容器，压到页底
            if nh and ny + nh > H_NEW and idx not in EXPLICIT.get(page, {}):
                nh = H_NEW - ny
        out.append((idx, y, h, ny, nh))
    return text, out


def apply(page, text, rows):
    spans = node_spans(text)
    # 从后往前替换，避免下标漂移
    for idx, y, h, ny, nh in sorted(rows, key=lambda r: -r[0]):
        a, b = spans[idx]
        chunk = text[a:b]
        if (ny, nh) == (y, h):
            continue
        new = chunk
        if nh != h:
            new = set_num(new, "h", nh)
        if ny != y:
            new = set_num(new, "y", ny)
        text = text[:a] + new + text[b:]
    io.open(LAYOUT / f"{page}.json", "w", encoding="utf-8", newline="\n").write(text)


def check(page):
    """几何检查：出屏 / 文本·按钮互相压字 / 重复占位。"""
    text = load_text(page)
    spans = node_spans(text)
    bad = []
    items = []
    for idx, (a, b) in enumerate(spans):
        chunk = text[a:b]
        if chunk.lstrip().startswith("//"):
            continue
        t = re.search(r'"type"\s*:\s*"(\w+)"', chunk)
        t = t.group(1) if t else "?"
        x, y = get_num(chunk, "x"), get_num(chunk, "y")
        w, h = get_num(chunk, "w"), get_num(chunk, "h")
        if y + h > H_NEW + 0.5:
            bad.append(f"[{idx}] {t} 出屏：y={y:.0f}+h={h:.0f}={y+h:.0f} > {H_NEW:.0f}")
        if t in ("text", "button", "input", "toggle", "select", "slider", "list", "custom"):
            # 整页透明点击层（w=360 且铺满）会跟所有东西"重叠"，那是设计
            if w >= 359 and h >= H_NEW - 1:
                continue
            items.append((idx, t, x, y, w, h))
    for i in range(len(items)):
        for j in range(i + 1, len(items)):
            i1, t1, x1, y1, w1, h1 = items[i]
            i2, t2, x2, y2, w2, h2 = items[j]
            ox = min(x1 + w1, x2 + w2) - max(x1, x2)
            oy = min(y1 + h1, y2 + h2) - max(y1, y2)
            # 相邻两行"贴着"（≤6dp）在设计里是常态，只报真正压进去的
            if ox > 2 and oy > 6:
                # 背景容器压在别人身上是设计（list/custom 叠层）
                if t1 == "list" or t2 == "list":
                    continue
                bad.append(f"[{i1}]{t1}({x1:.0f},{y1:.0f},{w1:.0f}x{h1:.0f}) ✕ "
                           f"[{i2}]{t2}({x2:.0f},{y2:.0f},{w2:.0f}x{h2:.0f}) 重叠 {ox:.0f}x{oy:.0f}")
    return bad


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "--dry"
    pages = ["list", "detail", "track", "sky", "map", "settings", "sstv"]
    for page in pages:
        text, rows = plan(page)
        changed = [r for r in rows if (r[3], r[4]) != (r[1], r[2])]
        print(f"== {page}: {len(rows)} 节点，改动 {len(changed)} 条")
        if mode == "--dry":
            for idx, y, h, ny, nh in changed:
                print(f"   [{idx:3d}] y {y:4.0f}→{ny:4.0f}   h {h:4.0f}→{nh:4.0f}")
            continue
        if mode == "--apply":
            apply(page, text, rows)
    if mode in ("--apply", "--check"):
        print()
        total = 0
        for page in pages:
            for line in check(page):
                print(f"  {page}: {line}")
                total += 1
        print(f"检查完成：{total} 条问题")


if __name__ == "__main__":
    main()
