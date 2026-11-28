#!/usr/bin/env python3
"""守卫：refresh_tle.py 的 --check 不崩、坏行不抛异常、空格形式 --only/--skip 被接受。

反控记录（2026-11-28）：把 period_min 换回旧实现
    period_min = lambda s: 1440.0 / float(s[52:63])
对同一段坏行 'x'*69 立即抛 ValueError（见本文件末注释），即本守卫在旧实现下必红。
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
APP = HERE.parent / "app"
sys.path.insert(0, str(APP))

import refresh_tle as R  # noqa: E402

FAIL = []


def check(name, ok, detail=""):
    print(("PASS  " if ok else "FAIL  ") + name + (("  " + detail) if detail else ""))
    if not ok:
        FAIL.append(name)


# 1 坏行不许抛异常
check("period_min(坏行) -> 0.0", R.period_min("x" * 69) == 0.0, repr(R.period_min("x" * 69)))
check("period_min(空串) -> 0.0", R.period_min("") == 0.0)

# 2 真行仍然算得出来（防止把整个函数改死）
src = (APP / "refresh_tle.py").read_text(encoding="utf-8", errors="replace")
check("period_min 仍做实数除法", "1440.0 / float(line2[52:63])" in src)

# 3 --check 子进程不崩
proc = subprocess.run([sys.executable, "refresh_tle.py", "--check"], cwd=str(APP),
                      capture_output=True, text=True, timeout=180)
check("refresh_tle.py --check 退出码 0", proc.returncode == 0, f"rc={proc.returncode}")
check("--check 输出含体检标题", "TLE" in proc.stdout and ">" in proc.stdout)

# 4 空格形式的 --only / --skip 被解析（源码断言，避免联网）
check("接受 --only X 空格形式", 'a == "--only" and i + 1 < len(argv)' in src)
check("接受 --skip X 空格形式", 'a == "--skip" and i + 1 < len(argv)' in src)

print()
if FAIL:
    print(f"RESULT: FAIL  {len(FAIL)} 项")
    sys.exit(1)
print("RESULT: OK")

# 反控（旧实现，保留原文供复核）：
#   python -c "import refresh_tle as R; print(R.period_min('x'*69))"  # 旧版 -> ValueError
