#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""sim_gui.exe 自检：起窗口 → 通过 8720 按键 → 每步 DUMP → 断言 STATE → QUIT。

跑法：
  python firmware/tests/sim/gui_selftest.py            # 需要时先编译
  python firmware/tests/sim/gui_selftest.py --no-build # 只用现成的 exe
  python firmware/tests/sim/gui_selftest.py --keep     # 结束时留窗口（调试用）

退出码 0 = 全 PASS。每步打一行 PASS/FAIL，最后一行 "RESULT: PASS n/n" 或 "RESULT: FAIL"。
协议（127.0.0.1:8720，一行一条）：KEY <NAME> <ms> / PRESS <NAME> / RELEASE <NAME> /
STATE / DUMP [label] / CLOCK <days> <sec> / WAIT <ms> / QUIT。
"""

import json
import os
import socket
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

SIM = Path(__file__).resolve().parent
ROOT = SIM.parents[2]
EXE = SIM / "out" / "gui" / "sim_gui.exe"
LIVE = SIM / "out" / "live"
HOST, PORT = "127.0.0.1", int(os.environ.get("SIM_GUI_PORT", "8720"))

ENTRY0_HZ = 145800000          # table_sim.bin entry0：SIM-PASS-A 145.800 MHz
ENTRY1_HZ = 145850000          # table_sim.bin entry1：SIM-PASS-B 145.850 MHz
DOPPLER_TOL_HZ = 20000         # AOS 后只断言“明显偏了”，别锁死单点
AOS_CLOCK = (9802, 1)          # 实测：这组时钟让 AOS 落在 ~+9 s


class Step:
    def __init__(self):
        self.pass_n = 0
        self.fail_n = 0
        self.failures = []

    def check(self, name, cond, detail=""):
        if cond:
            self.pass_n += 1
            print(f"PASS {name}" + (f"  ({detail})" if detail else ""))
        else:
            self.fail_n += 1
            self.failures.append(f"{name}: {detail}")
            print(f"FAIL {name}" + (f"  ({detail})" if detail else ""))
        return bool(cond)


class Client:
    def __init__(self, sock):
        self.s = sock
        self.buf = b""

    def cmd(self, line):
        self.s.sendall((line + "\n").encode("utf-8"))
        while b"\n" not in self.buf:
            chunk = self.s.recv(65536)
            if not chunk:
                raise RuntimeError(f"连接断了（等回复：{line}）")
            self.buf += chunk
        out, self.buf = self.buf.split(b"\n", 1)
        return out.decode("utf-8", "replace").strip()

    def state(self):
        rep = self.cmd("STATE")
        if not rep.startswith("{"):
            raise RuntimeError(f"STATE 没回 JSON：{rep}")
        return json.loads(rep)

    def dump(self, label):
        rep = self.cmd(f"DUMP {label}")
        if not rep.startswith("OK "):
            raise RuntimeError(f"DUMP 失败：{rep}")
        return rep[3:].strip()


def png_stats(path):
    """自己解 PNG（写的时候只用了 stored deflate），返回 (w,h,lit_px)。"""
    d = Path(path).read_bytes()
    if d[:8] != b"\x89PNG\r\n\x1a\n":
        raise RuntimeError("不是 PNG")
    off, w, h, idat = 8, 0, 0, b""
    while off < len(d):
        ln = struct.unpack(">I", d[off:off + 4])[0]
        typ = d[off + 4:off + 8]
        data = d[off + 8:off + 8 + ln]
        if typ == b"IHDR":
            w, h = struct.unpack(">II", data[:8])
        elif typ == b"IDAT":
            idat += data
        off += 12 + ln
    raw = zlib.decompress(idat)
    stride = w * 3 + 1
    bits = set()
    for y in range(h):
        row = raw[y * stride + 1:(y + 1) * stride]
        for x in range(w):
            if row[x * 3] > 40:
                bits.add((x, y))
    return w, h, len(bits), bits


def frame_diff(a, b):
    """两张 PNG 的亮像素集合对称差 —— 用来断言"这一下按键确实改了画面"。"""
    return len(png_stats(a)[3] ^ png_stats(b)[3])


def wait_port(deadline_s=20.0):
    t0 = time.time()
    while time.time() - t0 < deadline_s:
        try:
            return socket.create_connection((HOST, PORT), timeout=2.0)
        except OSError:
            time.sleep(0.1)
    raise RuntimeError(f"{deadline_s:.0f}s 内连不上 {HOST}:{PORT}")


def main(argv):
    keep = "--keep" in argv
    if "--no-build" not in argv:
        sys.path.insert(0, str(SIM))
        import gui_build
        rc = gui_build.build(force=False)
        if rc != 0:
            print(f"RESULT: FAIL (编译失败 rc={rc})")
            return rc
    if not EXE.is_file():
        print(f"RESULT: FAIL (没有 {EXE})")
        return 2

    exe_m = EXE.stat().st_mtime
    proc = subprocess.Popen([str(EXE)], cwd=str(ROOT))
    st = Step()
    shots = []
    try:
        cli = Client(wait_port())
        cli.s.settimeout(90.0)          # WAIT 12000 要等 12 s，别让 2 s 的连接超时先炸

        # --- 1. 冷启动：IDLE + 表已加载 -------------------------------------
        s = cli.state()
        st.check("boot.phase_idle", s["phase"] == 0 and s["page"] == "IDLE",
                 f"phase={s['phase']} page={s['page']}")
        st.check("boot.table_ok", bool(s["table_ok"]) and s["table_count"] >= 1,
                 f"table_ok={s['table_ok']} count={s['table_count']}")
        p = cli.dump("splash")
        shots.append(p)
        w, h, lit, _ = png_stats(p)
        st.check("boot.splash_png", (w, h) == (768, 336) and lit > 2000, f"{w}x{h} lit={lit}")

        # --- 2. 进多普勒页：M 短按 → READY ----------------------------------
        rep = cli.cmd("KEY MENU 60")
        st.check("menu.reply", rep == "OK KEY MENU 60", rep)
        s = cli.state()
        st.check("menu.ready", s["phase"] == 1 and s["page"] == "READY",
                 f"phase={s['phase']} page={s['page']}")
        st.check("menu.freq", s["freq_hz"] == ENTRY0_HZ, f"freq_hz={s['freq_hz']}")
        p_ready = cli.dump("ready")
        shots.append(p_ready)
        w, h, lit, _ = png_stats(p_ready)
        st.check("menu.ready_png", (w, h) == (768, 336) and lit > 5000, f"{w}x{h} lit={lit}")

        # --- 3. 频道切换：DOWN / UP ----------------------------------------
        # cur_idx 是 doppler.c 的 static，STATE 里没有；用画面差异证明按键生效：
        # 表里 2 条，DOWN 切到第 2 条（屏上 "1/2"→"2/2"、名称变），UP 切回来。
        cli.cmd("KEY DOWN 60")
        p_dn = cli.dump("ready_ch2")
        shots.append(p_dn)
        s2 = cli.state()
        st.check("chan.down", s2["phase"] == 1 and s2["freq_hz"] == ENTRY1_HZ,
                 f"freq_hz={s2['freq_hz']} (want {ENTRY1_HZ})")
        cli.cmd("KEY UP 60")
        p_up = cli.dump("ready_ch1")
        shots.append(p_up)
        s3 = cli.state()
        st.check("chan.up_back", s3["phase"] == 1 and s3["freq_hz"] == ENTRY0_HZ,
                 f"freq_hz={s3['freq_hz']} frame_diff={frame_diff(p_ready, p_up)}")
        s = s3

        # --- 4. 校准时钟 + 长按 M → 预听（PRE + armed） ----------------------
        rep = cli.cmd(f"CLOCK {AOS_CLOCK[0]} {AOS_CLOCK[1]}")
        st.check("clock.set", rep.startswith("OK CLOCK"), rep)
        cli.cmd("KEY MENU 1200")
        s = cli.state()
        st.check("pre.phase", s["phase"] == 6, f"phase={s['phase']} page={s['page']}")
        st.check("pre.armed", bool(s["armed"]), f"armed={s['armed']} ext={s['ext_active']}")
        p = cli.dump("pre")
        shots.append(p)
        st.check("pre.png", png_stats(p)[2] > 3000, p)

        # --- 5. PTT：按住有效、松手释放 -------------------------------------
        cli.cmd("PRESS PTT")
        time.sleep(0.15)
        s = cli.state()
        st.check("ptt.down", bool(s["ptt_down"]), f"ptt_down={s['ptt_down']}")
        p = cli.dump("ptt")
        shots.append(p)
        cli.cmd("RELEASE PTT")
        time.sleep(0.15)
        s = cli.state()
        st.check("ptt.up", not s["ptt_down"], f"ptt_down={s['ptt_down']}")

        # --- 6. AOS 到点：RUN + tracking，频点被多普勒拉偏 ------------------
        rep = cli.cmd("WAIT 12000")
        st.check("wait.reply", rep.startswith("OK WAIT"), rep)
        s = cli.state()
        st.check("aos.tracking", s["phase"] == 2 and bool(s["tracking"]),
                 f"phase={s['phase']} page={s['page']}")
        drift = s["freq_hz"] - ENTRY0_HZ
        st.check("aos.doppler", abs(drift) > 0 and abs(drift) < DOPPLER_TOL_HZ,
                 f"freq_hz={s['freq_hz']} drift={drift}")
        p = cli.dump("track")
        shots.append(p)
        w, h, lit, _ = png_stats(p)
        st.check("aos.track_png", (w, h) == (768, 336) and lit > 3000, f"{w}x{h} lit={lit}")

        # --- 7. 退出：RUN → DONE，再看关页链路 -------------------------------
        # 固件语义（doppler.c:746-763）：RUN --EXIT--> DONE；DONE --EXIT--> READY。
        # 注意 DONE 之后系统时钟仍指着"这趟已经到点"，一回到 READY，Tick10ms 的
        # AOS 判定（doppler.c:884-901）立刻把 phase 又拉回 RUN —— 这是固件故意
        # 的再捕获，不是卡死。所以先把握把时钟往回拨（AOS 重新落在 +9 s），
        # 再走 READY --EXIT--> 关页，链路才可断定。
        cli.cmd("KEY EXIT 60")
        s = cli.state()
        st.check("exit.done", s["phase"] == 3, f"phase={s['phase']} page={s['page']}")
        shots.append(cli.dump("done"))
        rep = cli.cmd(f"CLOCK {AOS_CLOCK[0]} {AOS_CLOCK[1]}")
        st.check("exit.clock_rewind", rep.startswith("OK CLOCK"), rep)
        cli.cmd("KEY EXIT 60")
        s = cli.state()
        st.check("exit.ready", s["phase"] == 1, f"phase={s['phase']} page={s['page']}")
        cli.cmd("KEY EXIT 60")
        s = cli.state()
        st.check("exit.idle", s["phase"] == 0 and not s["active"],
                 f"phase={s['phase']} page={s['page']}")
        shots.append(cli.dump("closed"))

        # --- 8. QUIT：进程自己退 -------------------------------------------------
        if keep:
            print("[keep] 窗口留着，不发 QUIT")
        else:
            rep = cli.cmd("QUIT")
            st.check("quit.reply", rep.startswith("OK BYE"), rep)
            try:
                proc.wait(timeout=5)
                st.check("quit.exit", proc.returncode == 0, f"rc={proc.returncode}")
            except subprocess.TimeoutExpired:
                st.check("quit.exit", False, "5s 内没退出")
    except Exception as exc:                      # noqa: BLE001 — 自检要报清楚
        st.check("harness", False, f"{type(exc).__name__}: {exc}")
    finally:
        if proc.poll() is None and not keep:
            proc.kill()
            proc.wait()

    fresh = [p for p in shots if Path(p).is_file() and Path(p).stat().st_mtime >= exe_m]
    print(f"SCREENSHOTS ({len(fresh)}):")
    for p in shots:
        print(f"  {p}")
    if st.fail_n == 0 and st.pass_n > 0:
        print(f"RESULT: PASS {st.pass_n}/{st.pass_n}")
        return 0
    print(f"RESULT: FAIL {st.pass_n} passed, {st.fail_n} failed")
    for f in st.failures:
        print(f"  - {f}")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
