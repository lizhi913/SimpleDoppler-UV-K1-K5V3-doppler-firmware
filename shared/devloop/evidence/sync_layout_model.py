# -*- coding: utf-8 -*-
"""把固件 doppler_layout.h 的条目原样抄进排版器 defaultModel（固件是权威）。"""
import io, re

HDR = "firmware/App/app/doppler_layout.h"
ED = "pctool/scripts/layout_editor.html"
lay = io.open(HDR, encoding="utf-8").read()
fw = [(int(p), int(f), int(al), int(x), int(y), t) for p, f, al, x, y, t
      in re.findall(r"\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,"
                    r"\s*\"([^\"]*)\"\s*\}", lay)]
ed = io.open(ED, encoding="utf-8", newline="").read()
pages = re.findall(r"'([^']+)'", re.search(r"PAGES\s*=\s*\[(.*?)\]", ed, re.S).group(1))
FONT = {0: "tiny", 1: "small", 2: "bold", 3: "big", 4: "bar"}
ALIGN = {0: "left", 1: "center", 2: "right"}

out = []
cur = None
for p, f, al, x, y, t in fw:
    if p != cur:
        if cur is not None:
            out.append("    ],")
        out.append("    /* %d %s */" % (p, pages[p]))
        out.append("    [")
        cur = p
    entry = "      {text: '%s', font: '%s', x: %d, y: %d, align: '%s'},"
    out.append(entry % (t.replace("\\", "\\\\").replace("'", "\\'"), FONT[f], x, y, ALIGN[al]))
out.append("    ],")

i = ed.index("function defaultModel()")
s = ed.index("  return [", i) + len("  return [")
e = ed.index("\n  ];", i)
new = ed[:s] + "\n" + "\n".join(out) + ed[e:]
assert new != ed
io.open(ED, "w", encoding="utf-8", newline="").write(new)
print("fw entries", len(fw), "pages", len(pages), "block lines", len(out))
