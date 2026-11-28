
import ast, io, json, os, sys
APP = "pctool/app"
cat = json.load(io.open(os.path.join(APP, "lang_en.json"), encoding="utf-8"))
keys = {}
for fname in ("doppler_tool.py", "doppler_core.py"):
    tree = ast.parse(open(os.path.join(APP, fname), encoding="utf-8").read())
    for node in ast.walk(tree):
        if (isinstance(node, ast.Call) and isinstance(node.func, ast.Name)
                and node.func.id == "tr" and node.args
                and isinstance(node.args[0], ast.Constant)
                and isinstance(node.args[0].value, str)):
            k = node.args[0].value
            if any('\u4e00' <= ch <= '\u9fff' for ch in k) and k not in cat:
                keys.setdefault(k, []).append(f"{fname}:{node.lineno}")
for k, v in keys.items():
    print(json.dumps({"k": k, "n": v[0], "cnt": len(v)}, ensure_ascii=False))
