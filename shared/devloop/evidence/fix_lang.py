# -*- coding: utf-8 -*-
"""把 lang_en.json 的新增键文本插进 HEAD 原文，保住原有 CRLF 与格式（只多 6 行）。"""
import json, subprocess

P = "pctool/app/lang_en.json"
head = subprocess.run(["git", "show", "HEAD:" + P], capture_output=True).stdout
cur = open(P, "rb").read()
old = json.loads(head.decode("utf-8-sig"))
new = json.loads(cur.decode("utf-8-sig"))
added = [(k, new[k]) for k in new if k not in old]
assert not [k for k in old if k in new and old[k] != new[k]], "已有键的值被改动"
assert not [k for k in old if k not in new], "有键被删"
print("added", len(added))

text = head.decode("utf-8-sig")
nl = "\r\n" if "\r\n" in text else "\n"
lines = text.split(nl)
# 最后一个非空行应当是 "}"
idx = max(i for i, l in enumerate(lines) if l.strip())
assert lines[idx].strip() == "}", lines[idx]
body = lines[:idx]
if body and not body[-1].rstrip().endswith(","):
    body[-1] = body[-1] + ","
for k, v in added:
    body.append("  " + json.dumps(k, ensure_ascii=False) + ": " + json.dumps(v, ensure_ascii=False) + ",")
body[-1] = body[-1][:-1]        # 末条不留逗号
out = nl.join(body + ["}"]) + nl
open(P, "wb").write(out.encode("utf-8"))
chk = json.loads(open(P, encoding="utf-8-sig").read())
assert chk == new, "语义变了"
print("ok keys", len(chk), "bytes", len(out.encode("utf-8")), "head_bytes", len(head))
