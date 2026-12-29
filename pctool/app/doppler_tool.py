"""Doppler tool - window.

Left: satellite list (favourites on top, search box). Right: the bird's card,
the passes over your site, the detail of the selected pass, and the button
that pushes the table into the radio.

Run:  python doppler_tool.py
"""
from __future__ import annotations

import json
import os
import re
import struct
import sys
import threading
import time
from datetime import datetime, timezone, timedelta
from html import escape
from PySide6.QtCore import QAbstractListModel, QModelIndex, QObject, QSignalBlocker, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QIcon, QKeySequence, QPixmap, QShortcut
from PySide6.QtWidgets import (
    QAbstractItemView, QApplication, QCheckBox, QFrame,
    QHBoxLayout, QHeaderView, QLabel, QLineEdit, QListView, QMainWindow, QMessageBox,
    QProgressBar, QPushButton, QScrollArea, QSizePolicy, QSplitter, QTableWidget,
    QTableWidgetItem, QVBoxLayout, QWidget,
)
from qt_widgets import (
    DARK_QSS, ChoiceBox, DopplerCurveWidget, ElidedLabel,
    PassCheckDelegate, PolarSkyWidget, SatelliteDelegate, SpinnerWidget, satellite_icon,
)

import doppler_core as core
import geo_locate
import i18n
import radio_proto
from i18n import tr

# ---------------------------------------------------------------- 路径的唯一出处
# 源码运行和打包成 exe 运行，"程序在哪"和"用户数据该写哪"是两回事：
# PyInstaller 单文件模式每次启动都把内嵌资源解到一个随机命名的临时目录
# （sys._MEIPASS），退出即删。__file__ 在那里指向的就是这个临时窝，
# 把配置/缓存/日志写进去等于每次开机失忆，还会在 %TEMP% 里留一堆垃圾。
# 所以拆成两个：RES_DIR 只读（星图这类随包走的资源），
# DATA_DIR 可写（配置、TLE 缓存、日志），exe 模式落到 %LOCALAPPDATA%。
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
RES_DIR = getattr(sys, "_MEIPASS", SCRIPT_DIR)
if getattr(sys, "frozen", False):
    DATA_DIR = os.path.join(
        os.environ.get("LOCALAPPDATA") or os.path.expanduser("~"),
        "DopplerPass")
    os.makedirs(DATA_DIR, exist_ok=True)
else:
    DATA_DIR = SCRIPT_DIR

BASE = DATA_DIR
CONFIG = os.path.join(DATA_DIR, "doppler_tool.json")
PIC_DIR = os.path.join(RES_DIR, "sat_pics")
import sat_freq
from sgp4.api import Satrec

try:
    import serial
    from serial.tools import list_ports
    HAVE_SERIAL = True
except Exception:
    HAVE_SERIAL = False

APP_DIR = DATA_DIR       # 兼容旧引用；路径的唯一出处在上面

BG = "#12151C"
FG = "#E2E8F0"
DIM = "#94A3B8"
ACC = "#3B82F6"
OK = "#10B981"
HOT = "#F59E0B"
WARN = "#F59E0B"
ERR = "#EF4444"
CARD = "#1B202B"
SIDE = "#161A23"
INPUT_BG = "#262D3D"
BTN_SEC = "#232A3B"
BTN_HOV = "#2E374D"
SEL_BG = "#1E3A5F"
LINE = "#262D3D"
BAD = "#5A2429"       # 输入框标红：框里的数给不出可用频率

# 转发器下拉最后一项。它只是个显示项，不在 sat.transponders 里：
# 索引 == len(transponders) 时选中就是它（见 sel_trans）。
CUSTOM_TRANS_LABEL = sat_freq.CUSTOM_TRANS_LABEL

# 时区唯一真值：手动填写 > 系统时区（系统时区自带各国政策与夏令时）。
# 界面显示、表头 aos2、对时推的钟，三处都走 Tool._tz_hours()。
# 历史：最早写死 +8（U-P-19）→ 系统时区 → 短暂试过纯经度太阳时（不认政策，
# 新疆会显示成 UTC+6），最终定稿"系统 + 可手动覆盖"。


# ------------------------------------------------------------------ radio link
MASK = bytes([0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
              0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80])


def crc16(data):
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def xor_mask(data):
    return bytes(b ^ MASK[i % 16] for i, b in enumerate(data))


def frame(msg):
    """Same layout as tools/serialtool/msg.py: the CRC covers the clear
    message, afterwards message and CRC are XOR-obfuscated together. Getting
    this wrong is silent - the radio simply never answers."""
    if len(msg) & 1:
        msg += b"\x00"
    n = len(msg)
    buf = bytearray(8 + n)
    buf[0:2] = bytes([0xAB, 0xCD])
    buf[2:4] = struct.pack("<H", n)
    buf[4:4 + n] = msg
    buf[4 + n:6 + n] = struct.pack("<H", crc16(msg))
    buf[6 + n:8 + n] = b"\xdc\xba"
    for i in range(n + 2):
        buf[4 + i] ^= MASK[i % 16]
    return bytes(buf)


def msg_of(cmd, payload=b""):
    return struct.pack("<HH", cmd, len(payload)) + payload


# 产品名统一为 SimpleDoppler；BG0FPJ 为作者署名。
APP_NAME = "SimpleDoppler"
APP_VERSION = "4.0.0"

# 能读写多普勒过境表的最低固件 proto（0x076A 回包第一字节）。
# 6 = 带第二套逻辑页 + 表族命令；比它老的固件没有 0x0760/0x0762/0x0764。
MIN_PROTO = 6

# 0x0776 的解锁令牌，必须与固件 doppler.h 的 DPH_UNLOCK_TOKEN 一模一样
# （"DPU1" 的小端整数）。比这一条的是第 8 层 verify_table_fit.py（它读 doppler.h
# 取常量再比这里）；第 2 层 verify_link_ask.py 再拿假电台实测一次能不能借到额度。
# 以前这里写的 verify_three_way.py 一个字都没比过令牌 —— 注释替不存在的检查背书。
UNLOCK_TOKEN = 0x31555044


def log_line(tag: str, text: str) -> None:
    """往 logs/pc-YYYYMMDD.log 落一行（跟着 exe/脚本所在目录走）。

    为什么要有：写表失败时界面上只有最后一句话，而"擦到第几个扇区、第几遍
    重写、最后在哪个地址不符"这些前因全在滚动发生的瞬间，人一回头就没了。
    这个文件永不覆盖、永不抛异常 —— 记录失败不能反过来把主流程搞挂。
    """
    try:
        d = os.path.join(DATA_DIR, "logs")
        os.makedirs(d, exist_ok=True)
        path = os.path.join(d, "pc-" + datetime.now().strftime("%Y%m%d") + ".log")
        try:
            if os.path.getsize(path) > 4 * 1024 * 1024:      # 4 MB 滚动一档
                os.replace(path, path + ".1")
        except OSError:
            pass
        with open(path, "a", encoding="utf-8") as f:
            f.write(datetime.now().strftime("%m-%d %H:%M:%S")
                    + f"  {tag:5s} {text}{chr(10)}")
    except Exception:
        pass


class Link:
    def __init__(self, port, timeout=1.0):
        self.ser = serial.Serial(port, 38400, timeout=timeout)
        self.buf = bytearray()

    def __enter__(self):
        return self

    def __exit__(self, *_exc):
        self.close()
        return False

    def close(self):
        try:
            self.ser.close()
        except Exception:
            pass

    def _read(self, n, deadline):
        while len(self.buf) < n and time.time() < deadline:
            chunk = self.ser.read(max(1, n - len(self.buf)))
            if chunk:
                self.buf += chunk
        if len(self.buf) < n:
            raise TimeoutError(tr("电台没有响应"))
        out = bytes(self.buf[:n])
        del self.buf[:n]
        return out

    def ask(self, cmd, payload=b"", expect=0, timeout=1.5):
        """Send one command, return the reply body (ID + paylen + payload).

        The radio frames replies as 0xABCD + len + obfuscated body + footer,
        so the transport header, the body and the footer all have to be peeled
        off here; everything above this line only deals with plain bytes.

        FIX(PROTO): `expect` 是**回包 body（内层帧）的字节数**，不是载荷长度。
        body = ID(2) + paylen(2) + payload，所以 body = 4 + 载荷。
        以前 erase/write/read 三处传的是载荷长度，各短 4 字节：擦除读出来的
        r[8] 越界抛 IndexError、写完的状态字节 r[10] 永远取不到（状态检查成了
        死代码）、回读每轮少 4 字节 —— n 退到 4 之后 r[11:15] 恒空，
        `while len(out) < length` 就再也出不来，整个"写入电台"流程卡死在
        busy、UI 永久禁用。详见 proto 报告 A3。

        回包现在还做三件事（以前只验 AB CD 和长度，坏帧会被当成好数据）：
        ID 必须是 cmd+1、paylen 与 body 长度自洽、CRC16 相符（固件恒填
        0xFFFF 时按协议跳过，见 radio_proto.py 顶部说明）。
        """
        # Resynchronise before every command. A reply that arrived late (or a
        # few extra bytes left over from the previous one) would otherwise be
        # parsed as the head of this reply, which is how the header check ended
        # up reading "01e30845" instead of "DPT1".
        self.buf.clear()
        try:
            self.ser.reset_input_buffer()
        except Exception:
            pass

        self.ser.write(frame(msg_of(cmd, payload)))
        if not expect:
            return b""

        deadline = time.time() + timeout
        try:
            hdr = self._read(4, deadline)
            if hdr[0:2] != bytes([0xAB, 0xCD]):
                raise RuntimeError(tr("回包头不对: {h}").format(h=hdr.hex()))
            n = hdr[2] | (hdr[3] << 8)          # body 长度 = 内层 msg 长度
            # 掩码覆盖 msg + CRC(2)，脚标 DC BA 不在掩码内 —— 这就是以前
            # "读 n 再读 4 字节脚标"为什么字节数没错、却永远校验不了 CRC 的原因。
            raw = xor_mask(self._read(n + 2, deadline))
            body, crc_rx = raw[:n], raw[n] | (raw[n + 1] << 8)
            foot = self._read(2, deadline)
            if foot != bytes([0xDC, 0xBA]):
                raise RuntimeError(tr("回包脚标不对: {f}").format(f=foot.hex()))
            if n < 4:
                raise RuntimeError(tr("回包 body 太短: {n} 字节 {b}").format(n=n, b=body.hex()))
            rid = body[0] | (body[1] << 8)
            if rid != ((cmd + 1) & 0xFFFF):
                raise RuntimeError(tr(
                    "回包 ID 0x{rid:04X} 不是 0x{want:04X}（发的 0x{cmd:04X}）body={body}"
                ).format(rid=rid, want=(cmd + 1) & 0xFFFF, cmd=cmd, body=body.hex()))
            paylen = body[2] | (body[3] << 8)
            if 4 + paylen > n:
                raise RuntimeError(tr(
                    "回包 paylen={paylen} 与 body 长度 {n} 矛盾 body={body}"
                ).format(paylen=paylen, n=n, body=body.hex()))
            if crc_rx != 0xFFFF and crc_rx != crc16(body):
                raise RuntimeError(tr(
                    "回包 CRC 不符 收 0x{rx:04X} 算 0x{calc:04X}"
                ).format(rx=crc_rx, calc=crc16(body)))
            if n != expect:
                # 0x0764 的"拒绝"回包：固件回 11 字节（ID 2 + Size 2 +
                # Addr 4 + Size=0 + Status=1），Status=1 表示它不认这个地址
                # ——uart.c 里是 `len > PY25Q16_RAW_CHUNK_SIZE || !DPH_TableRangeOk()`。
                # 这不是链路坏了，最常见的原因是**电台固件比 PC 工具老**：
                # 表区 32 KiB（止于 0x16A000）的固件读到 0x16A000 就拒不认账，
                # 而新工具一上来就整块探测 64 KiB。以前这里只说"回包长度 11
                # 少于预期 139"，谁看了都以为是串口掉字节。
                if cmd == 0x0764 and n == 11 and body[10]:
                    raddr = struct.unpack("<I", body[4:8])[0]
                    rst = body[10]
                    raise RuntimeError(tr(
                        "电台拒读 0x{addr:06X}（Status={st}，回包 Size=0）："
                        "这个地址不在电台认识的表区里。工具会自己试两条线"
                        "（6.3 线 0x162000..0x172000、7.0 线 0x1BA000..0x1CA000），"
                        "还在报这句说明这条线是探测时剩的最后一条 —— "
                        "先确认电台刷的是带过境表的固件（0x076A 能握手）。"
                    ).format(addr=raddr, st=rst))
                # 只在"比预期短"时算错：固件若多给字段（向前兼容）不该判失败。
                raise RuntimeError(tr(
                    "回包长度 {n} 少于预期 {want}（0x{cmd:04X}）body={body}"
                ).format(n=n, want=expect, cmd=cmd, body=body.hex()))
            return body
        except Exception:
            # A late or partial reply must never be parsed as the next one.
            self.buf.clear()
            try:
                self.ser.reset_input_buffer()
            except Exception:
                pass
            raise

    # Reply layouts (see App/app/uart.c): Header(4) + Address(4) + [Size(2)] + Status(1) + [Data]
    # FIX(PROTO): 下面三处 expect 一律写成 body 长度 = 4 + 载荷长度。
    def hello(self):
        """0x076A/0x076B → (proto, state, phase)。

        写表前必须先握一次手：不握手就擦，等于拿"串口能打开"当"这台机器
        是带多普勒表固件"的证据。回包 body 恒 7 字节（uart.c 的 0x076B，
        App 侧 fwInfo 的 expect 也是 7，动它会连连接都保不住）。
        """
        r = self.ask(0x076A, b"", 7)
        return r[4], r[5], r[6]

    def fw_tag(self):
        """0x0772/0x0773 → 固件标识 dict（老固件不认这条命令，返回 None）。"""
        try:
            # 载荷 12 字节（Ver[8]+Ppm+PpmMax+Proto+Phase，uart.c:1529-1542），
            # 回包 body = 4 + 12 = 16，载荷从 r[4:] 起。
            r = self.ask(0x0772, b"", 16)
        except Exception:
            return None
        return radio_proto.parse_fw_tag(r[4:])

    def unlock_region(self):
        """0x0776/0x0777 → 借出"允许擦除表区里别人的扇区"的额度。

        返回 (回显的令牌, 剩余额度)。额度为 0 表示固件没认（老固件不实现
        这条命令、或令牌不对）。额度在固件 RAM 里，掉电清零 —— 每次上电
        都要重新借一次，这是故意的：不搞"开一次永久畅通"。
        """
        r = self.ask(0x0776, struct.pack("<I", UNLOCK_TOKEN), 9)  # Token(4)+Credits(1)
        token = struct.unpack_from("<I", r, 4)[0]
        return token, r[8]

    def erase(self, addr):
        r = self.ask(0x0760, struct.pack("<I", addr), 9)      # Addr(4)+Status(1) -> body 9
        if r[8]:
            raise RuntimeError(tr("擦除失败 0x{addr:06X} code={code}").format(addr=addr, code=r[8]))
        time.sleep(0.06)                 # sector erase needs ~50 ms internally

    def write(self, addr, data):
        """Write in 128-byte chunks, confirming each one before moving on.

        The flash part needs a moment per page; sending the next chunk too soon
        silently drops it, which showed up as "回读不一致 @0x162080" (the second
        chunk of the table).
        """
        for off in range(0, len(data), self.CHUNK):
            chunk = data[off:off + self.CHUNK]
            here = addr + off
            last = None
            for attempt in range(4):
                try:
                    r = self.ask(0x0762,
                                 struct.pack("<IH", here, len(chunk)) + chunk,
                                 expect=11)      # Addr(4)+Size(2)+Status(1) -> body 11
                    # 固件 uart.c 把这块的编程结果放在回包 body[10]：以前只等
                    # 体长、不看状态字节，写失败只能靠"最后回读不符"暴露，现场
                    # 看到的是"地址对不上"而不是"这块没写进去"（报告 第六部分·回归项 13）。
                    if len(r) > 10 and r[10]:
                        last = tr("写块失败 0x{here:06X} code={code}").format(here=here, code=r[10])
                        time.sleep(0.04 * (attempt + 1))
                        continue
                    time.sleep(0.012)
                    back = self.read(here, len(chunk))
                    if back == chunk:
                        last = None
                        break
                    last = tr("回读不符 @0x{here:06X}").format(here=here)
                except serial.SerialException:
                    raise
                except Exception as e:
                    last = str(e)
                time.sleep(0.04 * (attempt + 1))
            if last:
                raise TimeoutError(tr("写入 0x{here:06X} 失败：{why}").format(here=here, why=last))

    def set_clock(self, when=None):
        """Push the wall clock so the radio does not need six keypad digits."""
        when = when or datetime.now()
        secs = when.hour * 3600 + when.minute * 60 + when.second
        days = (when.date() - datetime(2000, 1, 1).date()).days
        try:
            r = self.ask(0x0766, struct.pack("<II", days, secs), 9)
        except TimeoutError:
            # 回退分支也必须发满 8 字节：固件 uart.c 里 Size != 8 直接 break、
            # 不回包，以前这里只发 4 字节，于是第二次 ask 又超时（报告 第六部分·回归项 10）。
            r = self.ask(0x0766, struct.pack("<HIH", days, secs, 0), 9)
        if r[8]:
            raise RuntimeError(tr("对时失败 code={code}").format(code=r[8]))
        # 回包里 Seconds 是固件**真正收下**的秒数（uart.c 的 0x0767 载荷）。
        # 只验 Status 会漏掉两种现场：串口线上字节被吃掉，固件按收到的字节
        # 算出一个别的秒数，照样返回 Status=0；或者时钟内部钳位没生效。
        # 两种都会让表里的绝对时间戳整体偏移，而电台屏幕上完全看不出来。
        # 回显必须等于我们发下去的值。固件 Reply.Seconds 就是入参 secs 原样回显
        # （uart.c:1647），以前这里只看 Status，于是"电台收下了但时钟没生效"
        # （例如 DOPPLER_SetClock 内部按年/日钳位、或中途被别的串口命令打断）
        # 完全看不出来 —— 表面 ✓ 对时成功，实际整张过境表的时间轴整体偏移。
        back = struct.unpack("<I", r[4:8])[0]
        if back != secs:
            raise RuntimeError(tr(
                "对时回显不符：发了 {want} s，电台回 {got} s（差 {diff:+d} s）——电台时钟没跟着走"
            ).format(want=secs, got=back, diff=back - secs))
        return secs

    CHUNK = 128      # the radio only ever moves one flash chunk per command

    def read(self, addr, length):
        out = bytearray()
        while len(out) < length:
            n = min(self.CHUNK, length - len(out))
            payload = struct.pack("<I", addr + len(out)) + struct.pack("<H", n)
            r = None
            last = None
            for attempt in range(3):
                try:
                    r = self.ask(0x0764, payload, 11 + n)   # Addr(4)+Size(2)+Status(1)+Data(n)
                except serial.SerialException:
                    raise
                except Exception as e:
                    last = e
                    time.sleep(0.05 * (attempt + 1))
                    continue
                break
            if r is None:
                # FIX(PROTO): 以前这里一律说"三次都没回包"。真机上最常见的原因
                # 恰恰是**回了**但字节不对（长度/CRC/ID），把它说成"没回包"会
                # 把排查方向指错。现在把最后一次的真实原因带上。
                raise TimeoutError(tr(
                    "回读 0x{addr:06X} 三次都失败：{last}"
                ).format(addr=addr + len(out), last=last))
            if r[10]:
                raise RuntimeError(tr("回读失败 0x{addr:06X} code={code}").format(
                    addr=addr + len(out), code=r[10]))
            out += r[11:11 + n]
        return bytes(out)


def manual_tz_hours(text):
    """手动时区输入：-12..14 的小时数（允许 5.5 / 5.75 这种半小时制）。
    空/越界/非数返回 None —— 由调用方退回系统时区并在界面上标出来。"""
    try:
        v = float(str(text).strip())
    except (TypeError, ValueError):
        return None
    if -12.0 <= v <= 14.0:
        return v
    return None


def local(dt, hours=None):
    """UTC → 台站本地时刻。

    hours 必须由界面侧显式传（单一真值 Tool._tz_hours()）；不传只服务
    命令行老路径，退回系统时区。"""
    return dt + timedelta(hours=core.local_tz_hours() if hours is None else hours)


def tz_label(hours):
    """UTC 偏移的显示串。

    负偏移必须拼成 "-3:30"，不能直接 f"UTC{int(h):+d}"
    ——那会拼出 "UTC+-3" 这种非法字符串。"""
    sign = "-" if hours < 0 else "+"
    total = abs(int(round(hours * 60)))
    return f"UTC{sign}{total // 60}:{total % 60:02d}"


# TLE 超过这个天数就算"老"了，界面上要提示（低轨元素 2 周后位置误差已上百公里）。
TLE_TTL_DAYS = 14


def cache_file_time():
    """tle_cache.json 的修改时间，当作"这批数据什么时候抓的"。

    老缓存只有 3 个字段、没有时间戳，光看内容判不出新旧；文件 mtime 是个
    足够好的近似，比"时间未知"有用。"""
    try:
        return os.path.getmtime(os.path.join(BASE, "tle_cache.json"))
    except OSError:
        return 0.0


def tle_stamp(v):
    """缓存条目的时间戳（epoch 秒），取不到就 0。

    4 字段 = 本文件写的抓取时间；5+ 字段 = refresh_tle.py 的新格式
    （第 4 项抓取时间、第 5 项 TLE 历元）。都拿不到时返回 0，由调用方
    决定当"未知"处理，而不是当成"新鲜"。"""
    for i in (3, 4):
        if len(v) > i:
            try:
                x = float(v[i])
                if x > 1e8:  # 1990-01-01 之后，排除占位 0
                    return x
            except (TypeError, ValueError):
                pass
    return 0.0


def age_label(stamp):
    """把 epoch 时间说成人话：0 分钟 / 3 小时 / 6 天。"""
    if not stamp:
        return tr("时间未知")
    d = max(0.0, time.time() - stamp)
    if d < 3600:
        return tr("{n} 分钟前").format(n=int(d // 60))
    if d < 86400:
        return tr("{n} 小时前").format(n=int(d // 3600))
    return tr("{n} 天前").format(n=int(d // 86400))


# ------------------------------------------------------------------ app
def _res(name):
    """随包资源路径：exe 模式在 _MEIPASS，源码模式在脚本目录。"""
    base = getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(base, name)


def table_stats(table):
    """表长 / 扇区 / 条目 / 样点 / 步长 / 数据偏移 —— 与 App 的 TableBuilder 同口径。

    这六个数只在写表时算一次，GUI 日志和命令行都从这里取，避免两处各算一遍
    时口径漂移（表长是 16 + 40×条目 + DPH_PT×样点，扇区数是向上取整）。
    """
    magic, ver, count, hdr_size, data_off, _res = struct.unpack_from(
        "<4sBBHII", table, 0)
    pts = 0
    step_ms = 0
    for i in range(count):
        f = struct.unpack_from("<16sIIIHHHHHBB", table,
                              core.DPH_HDR + i * core.DPH_ENTRY)
        pts += f[6]
        if i == 0:
            step_ms = f[7]
    entry_area = core.DPH_HDR + count * core.DPH_ENTRY
    return {"magic": magic, "ver": ver, "count": count, "hdr": hdr_size,
            "data_off": data_off, "pts": pts, "step_ms": step_ms,
            "len": len(table), "entry_area": entry_area,
            "sectors": (len(table) + core.DPH_SECTOR - 1) // core.DPH_SECTOR}


def probe_region(link):
    """把整块表区读回来分三类。64 KiB / 512 B 一帧 = 128 次往返。"""
    blob = bytearray()
    step = 512
    for off in range(0, core.DPH_REGION, step):
        n = min(step, core.DPH_REGION - off)
        blob += link.read(core.TABLE_START + off, n)
    return core.classify_region(bytes(blob))


def verify_table(link, table, tick):
    """整表回读比对。None = 全对；否则 (首个不符偏移, 设备字节)。"""
    step = 512
    for off in range(0, len(table), step):
        want = table[off:off + step]
        got = link.read(core.TABLE_START + off, len(want))
        if got == want:
            continue
        n = min(len(got), len(want))
        for i in range(n):
            if got[i] != want[i]:
                return off + i, got[i]
        return off + n, 0xFF
    tick(tr("回读 {n} B 一致").format(n=len(table)))
    return None


def radio_write(port, table, allow_unlock=False, tick=None, notes=None,
                tz_hours=None):
    """把一张表写进电台。GUI 与命令行共用这一条路径。

    tick(text, done, total)：进度回调，命令行传 None 就只走日志。
    notes：输出参数，回填 fw 标识与对时备注。失败抛 RuntimeError。
    tz_hours：台站时区。表里的 aos2 和对时推的钟必须同一个基准，
    所以这里收的是界面算好的那一个数；命令行不传=系统时区（旧行为）。
    """
    tick = tick or (lambda text, done, total: None)
    notes = notes if notes is not None else {}
    sectors = core.erase_plan(len(table))
    link = None
    done = [0]
    total = [1]

    def step_text(text):
        done[0] += 1
        tick(text, done[0], total[0])

    try:
        link = Link(port)

        # ── 0. 握手：先证明对面是"带多普勒表的固件"，再动一个字节 ──
        # 旧流程拿"串口能打开 + 能读 16 字节"当证据。碰到没刷多普勒固件的
        # 机器，它是在**擦完扇区之后**才发现 0x0762 没人应答 —— 表已经没了。
        try:
            proto, state, phase = link.hello()
        except Exception as e:
            raise RuntimeError(tr(
                "电台没回应握手（0x076A）：{e} —— 检查 USB 线、端口号，"
                "或者这台机器刷的不是带多普勒功能的固件").format(e=e))
        if proto < MIN_PROTO:
            raise RuntimeError(tr(
                "固件 proto={p} 太老（要 ≥{m}，带过境表读写），"
                "先刷 v6.3.0 以上的多普勒固件；电台里的旧表没动"
            ).format(p=proto, m=MIN_PROTO))
        # ── 0.1 选表区：6.3 线（0x162000..0x172000）还是 7.0 线（0x1BA000..0x1CA000）──
        # 2.1.2 发布集里的固件是 6.3 线，而这份工具写死过 0x1BA000：读第一帧就被
        # 回 Status=1，报"电台拒读 0x1BA000 三次都失败"。现在先向真机读 16 字节，
        # 哪条线读得到就用哪条，禁区和擦除计划一并跟着切；两条都读不到才报错。
        base = core.detect_layout(link)
        # 表可能是按另一条线的表区建的（GUI 先建表、再连电台）：把表头与
        # 每条条目里的绝对 data_off 改到刚选中的表区，否则 validate_table
        # 会判不符、整表按旧地址取样点。
        try:
            table = core.relocate_table(table)
        except Exception as e:
            raise RuntimeError(tr("表地址重定位失败：{e}").format(e=e))
        sectors = core.erase_plan(len(table))
        log_line("LAYOUT", tr("表区 0x{lo:06X}..0x{hi:06X}（{k} KiB，{s} 扇区）").format(
            lo=core.TABLE_START, hi=core.TABLE_END,
            k=core.DPH_REGION // 1024, s=len(sectors)))
        # 固件标识只用来"说清是哪台机器"，不参与放行：老固件不认 0x0772
        # 是常态，不能因为读不到版本就拒绝写表。
        try:
            tag = link.fw_tag()
        except Exception:
            tag = None
        notes["fw"] = (tr(" · {v} ppm={p:+d} 修正").format(v=tag['ver'], p=tag['ppm']) if tag
                       else tr(" · 固件标识读不到（老固件）"))
        log_line("HELLO", tr("{port} proto={proto} state={state} phase={phase}{fw} 表={tb}B 擦={s}扇区").format(
            port=port, proto=proto, state=state, phase=phase, fw=notes['fw'],
            tb=len(table), s=len(sectors)))
        st = table_stats(table)
        # D2：与 App 同口径的六个数字，一次写入打一行。len 必须等于
        # 16 + 40×entries + DPH_PT×pts（v6 是 8 B/点），这是三端锁死的公式。
        log_line("TABLE", f"len={st['len']} sectors={st['sectors']} "
                          f"entries={st['count']} pts={st['pts']} "
                          f"step_ms={st['step_ms']} data_off=0x{st['data_off']:06X}")
        # 表长 = 0x1000（表头+条目区，固定预留 4 KiB）+ DPH_PT B × 总样点。
        # 条目区里 16 + 40×entries 只是"用到的"部分，其余补 0——所以
        # 16 + 40×entries + DPH_PT×Σpts 只在 entries 占满 4 KiB（=102 条）时
        # 才等于文件长度，这也是 App TableBuilder 的 total 口径。
        log_line("FORMULA", f"len=0x{core.DPH_SAMPLE_OFF:X}+{core.DPH_PT}×{st['pts']}={st['len']} "
                            f"entry_area=16+40×{st['count']}={st['entry_area']} "
                            f"pad={core.DPH_SAMPLE_OFF - st['entry_area']}")

        errs = core.validate_table(table)
        if errs:
            raise RuntimeError(tr("表格自检没通过，已中止（电台里的旧表没动）：{errs}")
                               .format(errs="；".join(errs[:3])))

        # ── 0.5 归属探测：擦第一个扇区之前，先把整块表区读回来认主 ──
        # 固件在擦除命令里也会逐个扇区判（DPH_TableErase），但那个判断
        # 发生在"已经擦掉前面几个扇区之后"——一旦中途拒写，电台里留下的是
        # 半张表。这里先整块读回来（表区 16 个扇区、64 KiB，
        # 512 B 一帧是 128 次往返，16 秒上下 —— 比擦完再发现的代价小得多），
        # 有问题就一个字节都不动地退出，并说清是谁占着。
        classes = probe_region(link)
        why = core.occupied_reason(classes)
        if why:
            # 用户显式勾了"允许擦除表区"才走这条：先借额度，
            # 借不到（老固件/令牌不对）就原样退出，一个字节不动。
            if not allow_unlock:
                raise RuntimeError(tr(
                    "表区被人占着，已中止（一个字节都没动）：{why}"
                    "\n\n要在这个位置装表，勾上写表按钮左边的"
                    "「允许擦除表区」再点一次（那块数据不可恢复），"
                    "或者先跑 clear_table.py --yes。").format(why=why))
            token, credits = link.unlock_region()
            if credits == 0:
                raise RuntimeError(tr(
                    "固件不认这次解锁（0x0776 没应答或令牌不符），已中止："
                    "一个字节都没动。\n这台机器的固件不支持受控清地，"
                    "先刷本轮固件，或用旧版 clear_table.py --yes。"))
            log_line("UNLOCK", tr("token=0x{tok:08X} credits={c} 表区将被清空后重写").format(
                tok=token, c=credits))
        log_line("PROBE", " ".join(f"0x{a:06X}:{c}" for a, c in classes))

        # 对时失败就不再往下写：表里的时间戳是相对电台时钟的绝对秒，
        # 时钟差多少，整张表的过境就整体偏多少 —— 而电台屏幕上看不出
        # 这件事（它照着自己的钟倒计时）。以前这里只记一句备注继续写，
        # 结果是"写入成功、过境全错"。宁可在擦除前退出，旧表一根不动。
        try:
            if tz_hours is None:
                link.set_clock()
            else:
                link.set_clock(datetime.now(timezone.utc) + timedelta(hours=tz_hours))
        except Exception as e:
            raise RuntimeError(tr(
                "对时失败，已中止（电台里的旧表没动）：{e}"
                "\n先把电台的日期/时间校准，或在按「写入电台」前确认 "
                "{port} 只被本程序占用").format(e=e, port=port))
        body_len = max(0, len(table) - core.DPH_HDR)
        total[0] = len(sectors) + (body_len + 127) // 128 + 3

        # ── 1. 擦 + 写 + 整表回读，最多两遍 ────────────────────────
        # 一页一页写、一页一页回读只能保证"这一页当场对了"。真机上出现过
        # 40 KB 写完、表头也对，整段样点却是 0xFF（擦除与写入之间的 WIP
        # 竞争）—— 逐页回读全过，电台照样按垃圾样点乱调频。
        # 所以收尾必须**整表**回读比对；不一致就整表重写一遍（擦除幂等），
        # 仍不一致才报错，并报出第一个不同的地址。
        #
        # 写入顺序：先样点、最后 16 字节表头。表头没落盘之前那 16 字节是
        # 擦除后的 0xFF，固件只会报 NO TABLE，不会装作有一张好表；反过来
        # 就会留下"magic/count 全合法 + 样点全是垃圾"的半表。
        attempt = 0
        while True:
            attempt += 1
            # 擦除顺序：**从高地址往低地址**，表头扇区（最低）留到最后。
            # 固件 DPH_TableErase 有一道归属闸门：扇区自己不是全 FF、而表头
            # 已经不是 DPT1 时判 OCCUPIED(4) 拒擦。先擦表头 → 后面每个数据
            # 扇区都变成"别人的数据"，第 2 个扇区就回 code=4，表只剩半张
            # （2026-11-08 真机上踩到过）。反过来擦就一路 own=OURS 放行。
            for a in sorted(sectors, reverse=True):
                link.erase(a)
                step_text(tr("擦除 0x{a:06X}").format(a=a)
                          + (tr(" · 第 {n} 遍").format(n=attempt) if attempt > 1 else ""))
            step_text(tr("擦除完成"))
            if body_len:
                link.write(core.TABLE_START + core.DPH_HDR, table[core.DPH_HDR:])
                step_text(tr("写入 {n} B").format(n=body_len))
            link.write(core.TABLE_START, table[:core.DPH_HDR])
            step_text(tr("表头 {n} B").format(n=core.DPH_HDR))

            bad = verify_table(link, table, step_text)
            if bad is None:
                break
            if attempt >= 2:
                off, got = bad
                raise RuntimeError(tr(
                    "整表回读两遍都不符，最后在 0x{addr:06X}"
                    "（设备 0x{dev:02X} ≠ 表 0x{want:02X}）——"
                    "电台里现在是一张不可信的表，再写一次；"
                    "连续出现就换 USB 线、换口，或降低串口抖动"
                ).format(addr=core.TABLE_START + off, dev=got, want=table[off]))
            log_line("RETRY", tr("整表回读不符 @0x{addr:06X}（设备 0x{dev:02X}），第 {n} 遍重写").format(
                addr=core.TABLE_START + bad[0], dev=bad[1], n=attempt))
            step_text(tr("回读不符 @0x{addr:06X}，重写").format(addr=core.TABLE_START + bad[0]))

        log_line("OK", tr("写入完成 {n}B / 擦 {s} 扇区{fw}").format(
            n=len(table), s=len(sectors), fw=notes['fw']))
        return st
    finally:
        if link:
            link.close()


# ------------------------------------------------------------------ 搜索与显示名
# TLE 里这颗星叫 "LUCA (RS90S)"，操作员搜的是 "RS90"：名字砍成第一段就把
# 业余编号砍没了，AMSAT 编号表里它又叫 RS90S。所以搜索键覆盖每一个别名段，
# 显示名保留完整名字，放不下才退回第一段。
_NAME_SEP = re.compile(r"[()/,]|·")
_NONKEY = re.compile(r"[^0-9a-z\u4e00-\u9fff]")


def name_parts(name):
    """'LUCA (RS90S)' → ['LUCA', 'RS90S']；'JO-97 / JY1SAT' → ['JO-97', 'JY1SAT']。"""
    return [p.strip() for p in _NAME_SEP.split(name or "") if p.strip()]


def norm_key(text):
    """搜索归一化：小写，丢掉空格与连字符 —— 'RS-44'、'rs 44'、'RS44' 同一个键。"""
    return _NONKEY.sub("", str(text or "").lower())


def name_keys(sat):
    """一颗星的名字类搜索键：国际名、每个别名段、中文名（整串与分段）。"""
    keys = {norm_key(sat.name)}
    keys.update(norm_key(p) for p in name_parts(sat.name))
    cn = sat_freq.CNNAME.get(sat.norad)
    if cn:
        keys.add(norm_key(cn))
        keys.update(norm_key(p) for p in name_parts(cn))
    return {k for k in keys if k}


def _search_words(query):
    return tuple(w for w in (norm_key(x) for x in query.split()) if w)


def _matches(keys, number, words):
    """模糊匹配。查询按空格切成词，这些词必须**一起出现在同一个键里**：
    分开判会让 "rs 90" 命中 TDRS 11（NORAD 49013 里正好有 90）。
    NORAD 只在整串查询时单独比，它是编号不是名字。"""
    if not words:
        return True
    if len(words) == 1:
        word = words[0]
        return word in number or any(word in k for k in keys)
    return any(all(w in k for w in words) for k in keys)


def sat_match(sat, query):
    return _matches(name_keys(sat), str(sat.norad), _search_words(query))


def wide_len(text):
    """列宽按字符宽度算：汉字占两格。"""
    return sum(2 if ord(c) > 127 else 1 for c in text)


# 业余身份的唯一真源是 数据/amateur_allow.json（和 App/生成器共用同一份）。
# exe 里这份文件不随包走，读不到就退回频点表 —— 默认视图少几颗，但不会空。
_ALLOW_PATHS = [
    os.path.normpath(os.path.join(DATA_DIR, os.pardir, os.pardir, "data", "amateur_allow.json")),
    os.path.normpath(os.path.join(SCRIPT_DIR, os.pardir, os.pardir, "data", "amateur_allow.json")),
    os.path.join(DATA_DIR, "amateur_allow.json"),
    os.path.join(RES_DIR, "amateur_allow.json"),
]


def amateur_base_norads():
    """白名单 keep 里的 NORAD，加上频点表收录的星和 EXTRA 名单。"""
    out = set(sat_freq.FREQ) | set(sat_freq.EXTRA)
    for p in _ALLOW_PATHS:
        try:
            with open(p, encoding="utf-8") as f:
                keep = json.load(f).get("keep") or []
            for e in keep:
                try:
                    out.add(int(e["norad"]))
                except (TypeError, ValueError, KeyError):
                    continue
            break
        except Exception:
            continue
    return out


def merge_cached(sats, cache):
    """把本地全量缓存里**没被联网结果覆盖**的星补进池子。

    为什么必须并：celestrak 的 GROUP=amateur 只回 96 颗，**不含 67287
    (RS90S)**；AMSAT 的 nasabare 是 97 颗，也不含它。这些星只活在本地的
    tle_cache.json 里（条数随每次刷新变化，别在这里写死：2026-11-28 实测 15,965 条）。以前联网分支直接 `sats = []` 重建，
    点一次「更新 TLE」就把缓存池整个盖掉 —— 之后在 exe 里怎么模糊都搜不到
    RS90S，而界面上明明写着"已更新"。

    联网那份优先：同一个 NORAD 两边都有时，用联网的新星历，缓存只补缺。
    返回新的列表，不改入参。
    """
    have = {s.norad for s in sats}
    out = list(sats)
    for norad_s, v in (cache or {}).items():
        try:
            norad = int(norad_s)
        except Exception:
            continue
        if norad in have:
            continue
        try:
            name, l1, l2 = v[0], v[1], v[2]
        except Exception:
            continue
        st = core.Sat(norad, sat_freq.EXTRA.get(norad) or name, 145.800, "未知", "")
        st.tle = (name, l1, l2)
        if norad in sat_freq.EXTRA:
            sat_freq.fill_extra(st)
        else:
            sat_freq.fill(st)
        out.append(st)
        have.add(norad)
    return out


def _trans_freqs(tr):
    """一条转发器的 (freq10, up10, ctcss10)，10 Hz / 0.1 Hz 单位。"""
    def pick(prop, mhz_attr, scale):
        v = getattr(tr, prop, None)
        if v is None:
            v = float(getattr(tr, mhz_attr, 0.0) or 0.0) * scale
        return int(round(float(v)))

    c10 = getattr(tr, "ctcss10", None)
    if c10 is None:
        tone = getattr(tr, "tone_hz", None)
        if tone is None:
            tone = getattr(tr, "tone", 0.0) or 0.0
        c10 = float(tone) * 10
    return (pick("freq10", "down_mhz", 1e5),
            pick("up10", "up_mhz", 1e5),
            int(round(float(c10))))


def match_transponder(sat, name):
    """在这颗星上按名字找转发器：先精确，再忽略大小写/空白，最后比 label。"""
    trs = list(getattr(sat, "transponders", None) or [])
    key = str(name or "").strip()
    if not key:
        return None
    for tr in trs:
        if str(getattr(tr, "name", "")) == key:
            return tr
    low = key.lower()
    for tr in trs:
        if str(getattr(tr, "name", "")).strip().lower() == low:
            return tr
    for tr in trs:
        if str(getattr(tr, "label", "")).strip().lower() == low:
            return tr
    # 最后一层宽松：只比字母数字（"RS 90"/"RS-90"/"rs90" 认为是同一条）。
    # 数据里同一条转发器在 PC 与手机两端名字写法不一致时靠这条兜住。
    squash = re.sub(r"[\s\-_]+", "", low)
    if squash:
        for tr in trs:
            cand = re.sub(r"[\s\-_]+", "", str(getattr(tr, "name", "")).strip().lower())
            if cand == squash:
                return tr
    return None


def refresh_entry_freqs(sats, entries, current_sat=None):
    """写表前，按每条过境自己的星 + 转发器重取一遍下行/上行/哑音。

    为什么必须重取：待写队列里的条目是 `queue_add()` **那一刻**的快照
    （`name/freq10/up10/ctcss10` 复制进去）。之后操作员在界面上换转发器、
    改「下行 MHz」、甚至换一颗星，队列里那几条的数一个都不会跟着变，而
    `write_radio()` 又优先用队列 —— 结果每次写进电台的都是第一次入队时的
    那张表。现场表现就是"写什么频率，电台上都是同几趟、同一个频率"。

    这里以星 + 转发器名为准重新算，队列只提供"哪一颗星、哪一条转发器"。
    找不到星的条目保留原值并记进 `missing`，由调用方提示操作员。

    返回 (changed, missing)：changed 是值真的变了的条数；missing 是找不到
    对应卫星的条目描述（"星名 MM-DD HH:MM"）。
    """
    by_norad = {}
    for st in sats or []:
        try:
            by_norad[int(getattr(st, "norad", 0) or 0)] = st
        except (TypeError, ValueError):
            continue

    changed = 0
    missing = []
    for e in entries or []:
        sat = None
        try:
            sat = by_norad.get(int(getattr(e, "norad", 0) or 0))
        except (TypeError, ValueError):
            sat = None
        if sat is None and current_sat is not None:
            if str(getattr(e, "name", "")) == str(getattr(current_sat, "name", ""))[:16]:
                sat = current_sat
        if sat is None:
            when = getattr(e, "aos", None)
            try:
                stamp = when.strftime("%m-%d %H:%M") if when else ""
            except Exception:
                stamp = ""
            missing.append(f"{str(getattr(e, 'name', '?'))[:16]} {stamp}".strip())
            continue

        if getattr(e, "trans_name", None) in (i18n.tr("自定义"), "\u81ea\u5b9a\u4e49"):
            continue

        tr = match_transponder(sat, getattr(e, "trans_name", None))
        if tr is None and not getattr(sat, "known", False):
            # 频点表里没有这颗星、名字又对不上任何转发器：它连标称下行都没有，
            # sat.freq_mhz 只是载入时塞的 145.800 占位值。拿它覆盖操作员手填的
            # 437.180，就是"手动填了频率、写进电台还是错"的那条路 —— 保留原值，
            # 记进 missing 让调用方提示。
            when = getattr(e, "aos", None)
            try:
                stamp = when.strftime("%m-%d %H:%M") if when else ""
            except Exception:
                stamp = ""
            missing.append(f"{str(getattr(e, 'name', '?'))[:16]} {stamp}".strip())
            continue
        if tr is not None:
            f10, u10, c10 = _trans_freqs(tr)
            tname = str(getattr(tr, "name", "") or "")
        else:
            f10 = int(round(float(getattr(sat, "freq_mhz", 0.0) or 0.0) * 1e5))
            u10 = int(round(float(getattr(sat, "up_mhz", 0.0) or 0.0) * 1e5))
            c10 = int(round(float(getattr(sat, "up_tone", 0.0) or 0.0) * 10))
            tname = str(getattr(sat, "mode", "") or "")
        sname = str(getattr(sat, "name", ""))[:16]

        before = (getattr(e, "name", None), getattr(e, "freq10", None),
                  getattr(e, "up10", None), getattr(e, "ctcss10", None))
        e.name = sname
        e.freq10 = f10
        e.up10 = u10
        e.ctcss10 = c10
        if tname:
            e.trans_name = tname
        if before != (e.name, e.freq10, e.up10, e.ctcss10):
            changed += 1
    return changed, missing


# ------------------------------------------------------------------ PySide6 UI
class _QtBridge(QObject):
    cached_sats = Signal(object, float)           # (sats, timestamp)
    sats_loaded = Signal(object, object)          # (sats_or_None, err_or_None)
    next_ready = Signal(object, object, bool)     # (job, batch, last)
    passes_ready = Signal(int, object)            # (gen, passes)
    passes_failed = Signal(int, str)
    ports_ready = Signal(object)                  # (list[str])
    write_progress = Signal(str, int)             # (text, pct)
    write_done = Signal(str, str)                 # (text, level)
    write_finished = Signal()
    locate_done = Signal(bool, object, object)    # (manual, LocationResult|None, err|None)


class _SatelliteModel(QAbstractListModel):
    """Only format rows requested by Qt, even with a full TLE catalogue."""

    def __init__(self, window):
        super().__init__(window)
        self.items = []
        self.favourites = set()
        self.tz = None

    def replace(self, items, favourites, tz):
        self.beginResetModel()
        self.items, self.favourites, self.tz = items, favourites, tz
        self.endResetModel()

    def rowCount(self, parent=QModelIndex()):
        return 0 if parent.isValid() else len(self.items)

    def data(self, index, role=Qt.DisplayRole):
        if not index.isValid() or not 0 <= index.row() < len(self.items):
            return None
        sat = self.items[index.row()]
        if role in (Qt.DisplayRole, Qt.AccessibleTextRole):
            return f"{sat.name}  ·  NORAD {sat.norad}"
        if role not in (Qt.UserRole, Qt.ToolTipRole):
            return None
        window = self.parent()
        upcoming = window.nextp.get(sat.norad)
        when = local(upcoming[0], self.tz) if upcoming else None
        if role == Qt.ToolTipRole:
            text = f"{sat.name}  ·  NORAD {sat.norad}"
            if upcoming:
                text += f"\n{when:%m-%d %H:%M}  ·  {upcoming[1]:.0f}°"
            return text
        pending = not window.station_unset and sat.norad not in window.nextp
        return (window._label(sat, self.favourites).strip(), str(sat.norad),
                when.strftime("%H:%M") if when else ("…" if pending else "—"),
                upcoming[1] if upcoming else None)


class _CompatLineEdit(QLineEdit):
    """QLineEdit with thin .get()/.delete(0,'end')/.insert(0,v) shims for legacy unit stubs."""

    def get(self):
        return self.text()

    def delete(self, _a=0, _b=None):
        self.clear()

    def insert(self, _idx, val):
        self.setText(str(val))


class Tool(QMainWindow):
    def __init__(self):
        super().__init__()
        self.cfg = self.load_cfg()
        i18n.set_language(self.cfg.get("lang", "zh"))
        self._lang_hooks = []

        self.setWindowTitle(tr("{app} · 写表").format(app=tr(APP_NAME)))
        self._load_window_icon()
        area = self.screen().availableGeometry()
        self.setMinimumSize(960, 580)
        self.resize(min(1340, area.width() - 24), min(860, area.height() - 52))

        self.sats = []
        self.sat_model = _SatelliteModel(self)
        self._search_index = []
        self._next_job = None
        self._next_timer = QTimer(self)
        self._next_timer.setSingleShot(True)
        self._next_timer.timeout.connect(self._start_next_passes)
        self._am_base = None
        self.station_unset = False
        self.np_err = []
        self.tle_at = 0.0
        self.tle_offline = False
        self.tle_err = ""
        self.tle_from_cache = False
        self._tle_loading = False
        self.by_norad = {}
        self.sat = None
        self.satrec = None
        self.custom_tr = None
        self._last_trans_i = 0
        self.passes = []
        self.nextp = {}
        self._loaded = None
        self.low_el = 10.0
        self.queue = []
        self.rows = []
        self.checked = set()
        self.busy = False
        self.sort_key = "time"
        self.sort_rev = False
        self.group_ok = False
        self.list_sort = "time"
        self.el_filter = 0
        self.only_checked = False
        self._recalc_gen = 0
        self._pass_timer = QTimer(self)
        self._pass_timer.setSingleShot(True)
        self._pass_timer.timeout.connect(self._run_prediction)
        self._pass_thread = None
        self._pending_prediction = None
        self._pass_note = None
        self._ui_updating = False
        self._auto_clock_port = None
        self._locating = False

        self._bridge = _QtBridge(self)
        self._bridge.cached_sats.connect(self._on_cached_sats)
        self._bridge.sats_loaded.connect(self._on_sats_loaded)
        self._bridge.next_ready.connect(self._on_next_ready)
        self._bridge.passes_ready.connect(self._on_passes_ready)
        self._bridge.passes_failed.connect(self._on_passes_failed)
        self._bridge.ports_ready.connect(self._apply_ports)
        self._bridge.write_progress.connect(self._on_write_progress)
        self._bridge.write_done.connect(self._on_write_done)
        self._bridge.write_finished.connect(self._on_write_finished)
        self._bridge.locate_done.connect(self._on_locate_done)

        self.build()
        self.reload_ports(async_scan=True)
        self.load_group()
        QTimer.singleShot(300, lambda: self._start_locate(manual=False))

        self._tle_timer = QTimer(self)
        self._tle_timer.timeout.connect(self._auto_refresh_tle)
        self._tle_timer.start(600_000)

    def closeEvent(self, event):
        super().closeEvent(event)
        if event.isAccepted():
            self._cancel_next_passes()
            self._pass_timer.stop()
            self._pending_prediction = None
            self._recalc_gen += 1
            self._tle_timer.stop()

    def _load_window_icon(self):
        icon = QIcon()
        for sz in (16, 32, 48, 256):
            p = _res(os.path.join("ico", f"app_{sz}.png"))
            if os.path.exists(p):
                icon.addFile(p)
        ico_p = _res("app.ico")
        if icon.isNull() and os.path.exists(ico_p):
            icon = QIcon(ico_p)
        if not icon.isNull():
            self.setWindowIcon(icon)

    # --- config -----------------------------------------------------
    def load_cfg(self):
        base = {"lat": "", "lon": "", "days": 3, "min_el": 10.0,
                "step": 10.0, "norad": 25544, "port": "", "fav": [25544],
                "freq": {}, "lang": "zh", "tz_mode": "auto", "tz": ""}
        try:
            with open(CONFIG, encoding="utf-8") as f:
                base.update(json.load(f))
        except Exception:
            pass
        try:
            floor_s = core.DPH_STEP_MS_MIN / 1000.0
            if float(base.get("step", floor_s)) < floor_s:
                base["step"] = max(floor_s, core.DPH_STEP_S_DEFAULT)
        except (TypeError, ValueError):
            base["step"] = core.DPH_STEP_S_DEFAULT
        return base

    def save_cfg(self):
        tmp = CONFIG + ".tmp"
        try:
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(self.cfg, f, indent=2)
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, CONFIG)
        except Exception:
            pass

    # --- language ----------------------------------------------------
    def _tx(self, w, key):
        def apply():
            w.setText(tr(key))
        apply()
        self._lang_hooks.append(apply)
        return w

    # --- timezone ----------------------------------------------------
    def _tz_hours(self):
        if self.cfg.get("tz_mode") == "manual":
            v = manual_tz_hours(self.cfg.get("tz", ""))
            if v is not None:
                return v
        return core.local_tz_hours()

    def cur_tz(self):
        return self._tz_hours()

    def _tz_row_refresh(self):
        mode = self.cfg.get("tz_mode", "auto")
        if hasattr(self, "cb_tz_mode"):
            self._ui_updating = True
            self.cb_tz_mode.blockSignals(True)
            self.cb_tz_mode.clear()
            self.cb_tz_mode.addItems([tr("自动（系统）"), tr("手动")])
            self.cb_tz_mode.setCurrentIndex(1 if mode == "manual" else 0)
            self.cb_tz_mode.blockSignals(False)
            self._ui_updating = False
        if hasattr(self, "e_tz"):
            self.e_tz.setVisible(mode == "manual")
        if hasattr(self, "lbl_tz"):
            self.lbl_tz.setText(self.tz_text())

    def on_tz_mode(self, idx=None):
        if self._ui_updating:
            return
        if idx is None:
            idx = self.cb_tz_mode.currentIndex()
        self.cfg["tz_mode"] = "manual" if idx == 1 else "auto"
        self.save_cfg()
        self._tz_row_refresh()
        self.fill_list()
        if self.passes:
            self.show_passes(self.passes)

    def on_tz_edit(self):
        raw = self.e_tz.text().strip()
        self.cfg["tz"] = raw
        self.save_cfg()
        self.lbl_tz.setText(self.tz_text())
        self.fill_list()
        if self.passes:
            self.show_passes(self.passes)

    def tz_text(self):
        tz = self._tz_hours()
        if self.cfg.get("tz_mode") == "manual":
            raw = self.cfg.get("tz", "").strip()
            if not raw:
                return tr("手动：填 -12~14 的数字，如 5.5")
            if manual_tz_hours(raw) is None:
                return tr("手动值无效，退回 {tz}").format(tz=tz_label(tz))
            return tr("时区 {tz} · 手动").format(tz=tz_label(tz))
        return tr("时区 {tz} · 按系统").format(tz=tz_label(tz))

    def set_language(self, code):
        i18n.set_language(code)
        self.cfg["lang"] = i18n.get_language()
        self.save_cfg()
        self.setWindowTitle(tr("{app} · 写表").format(app=tr(APP_NAME)))
        self.btn_lang.setText("EN" if i18n.get_language() == "zh" else "中")
        for fn in self._lang_hooks:
            try:
                fn()
            except Exception:
                pass
        self._tz_row_refresh()
        self._render_count()
        self._render_tle_line()
        self._render_port_badge()
        self._rebuild_trans_values()
        self.fill_list()
        if self.sat:
            self._show_freq()
            self.lbl_blurb.setText(tr(self.sat.blurb or "业余卫星"))
        if self._pass_note:
            self._pass_message(*self._pass_note)
        else:
            self.show_passes(self.passes)
        if self.queue:
            self.queue_update()

    def _render_count(self):
        n = len(self._list)
        if self.e_search.text().strip():
            self.lbl_count.setText(tr("{n} 个结果").format(n=n))
        else:
            self.lbl_count.setText(tr("{n} 颗").format(n=n))

    def _render_tle_line(self):
        n = len(self.sats)
        if self._tle_loading:
            self.btn_tle.setText(tr("更新中…"))
            self.lbl_tle.setText(tr("正在更新星历…") if n else tr("正在载入星历…"))
            self.lbl_tle.setStyleSheet("color: #7FB7F7; font-size: 12px;")
            return
        if not n:
            return
        if self.tle_offline:
            self.lbl_tle.setText(tr("离线 · 缓存 {n} 颗 · {age}").format(
                n=n, age=age_label(self.tle_at)))
            self.lbl_tle.setStyleSheet("color: #FBBF24; font-size: 12px;")
        elif self.tle_from_cache:
            self.lbl_tle.setText(tr("缓存 {n} 颗 · {age}").format(
                n=n, age=age_label(self.tle_at)))
            self.lbl_tle.setStyleSheet("color: #8B949E; font-size: 12px;")
        elif self.tle_at:
            when = datetime.fromtimestamp(self.tle_at).strftime("%H:%M")
            self.lbl_tle.setText(tr("已更新 · {n} 颗 · {when}").format(n=n, when=when))
            self.lbl_tle.setStyleSheet("color: #34D399; font-size: 12px;")
        else:
            self.lbl_tle.setText(tr("已更新 · {n} 颗").format(n=n))
            self.lbl_tle.setStyleSheet("color: #34D399; font-size: 12px;")

    def _trans_values(self):
        out = []
        for t in self._trs():
            out.append(f"{t.down_mhz:.4f} MHz · {tr(t.name)}" if hasattr(t, "down_mhz") else tr(t.label))
        return out + [tr(CUSTOM_TRANS_LABEL)]

    def _rebuild_trans_values(self):
        if not hasattr(self, "cb_trans"):
            return
        idx = self.cb_trans.currentIndex()
        vals = self._trans_values()
        self.cb_trans.blockSignals(True)
        self.cb_trans.clear()
        self.cb_trans.addItems(vals)
        if 0 <= idx < len(vals):
            self.cb_trans.setCurrentIndex(idx)
        elif vals:
            self.cb_trans.setCurrentIndex(0)
        self.cb_trans.blockSignals(False)

    # --- UI build ---------------------------------------------------
    def build(self):
        root = QWidget(self)
        root.setObjectName("rootWidget")
        self.setCentralWidget(root)

        outer = QVBoxLayout(root)
        outer.setContentsMargins(10, 10, 10, 10)
        outer.setSpacing(8)

        # ---- Top header bar ----
        top = QFrame()
        top.setObjectName("toolbar")
        top_l = QHBoxLayout(top)
        top_l.setContentsMargins(12, 6, 12, 6)
        top_l.setSpacing(8)

        logo = QLabel()
        logo.setPixmap(satellite_icon(30, self.devicePixelRatioF()))
        top_l.addWidget(logo)
        self.lbl_app = QLabel()
        self.lbl_app.setObjectName("titleLabel")
        self._tx(self.lbl_app, APP_NAME)
        top_l.addWidget(self.lbl_app)

        lbl_ver = QLabel(f"v{APP_VERSION} · BG0FPJ")
        lbl_ver.setObjectName("versionLabel")
        top_l.addWidget(lbl_ver)
        top_l.addStretch(1)

        self.lbl_tz = ElidedLabel()
        self.lbl_tz.setObjectName("dimLabel")
        top_l.addWidget(self.lbl_tz)
        self.cb_tz_mode = ChoiceBox()
        self.cb_tz_mode.setMinimumWidth(128)
        self.cb_tz_mode.currentIndexChanged.connect(self.on_tz_mode)
        top_l.addWidget(self.cb_tz_mode)
        self.e_tz = _CompatLineEdit(str(self.cfg.get("tz", "")))
        self.e_tz.setFixedWidth(56)
        self.e_tz.editingFinished.connect(self.on_tz_edit)
        top_l.addWidget(self.e_tz)
        top_l.addSpacing(8)

        self.tle_spinner = SpinnerWidget(16)
        top_l.addWidget(self.tle_spinner)

        self.lbl_tle = ElidedLabel()
        self.lbl_tle.setObjectName("dimLabel")
        top_l.addWidget(self.lbl_tle)

        self.btn_tle = QPushButton()
        self._tx(self.btn_tle, "更新 TLE")
        self.btn_tle.clicked.connect(lambda: self.load_group(force=True))
        top_l.addWidget(self.btn_tle)

        self.btn_lang = QPushButton("EN" if i18n.get_language() == "zh" else "中")
        self.btn_lang.setFixedWidth(52)
        self.btn_lang.clicked.connect(
            lambda: self.set_language("en" if i18n.get_language() == "zh" else "zh"))
        top_l.addWidget(self.btn_lang)

        outer.addWidget(top)

        # ---- Main 2-column splitter ----
        splitter = QSplitter(Qt.Horizontal)
        splitter.setChildrenCollapsible(False)
        splitter.setHandleWidth(8)
        outer.addWidget(splitter, 1)

        # ==== LEFT SIDEBAR: Satellites ====
        left = QFrame()
        left.setObjectName("sidebar")
        left.setMinimumWidth(250)
        left.setMaximumWidth(390)
        ll = QVBoxLayout(left)
        ll.setContentsMargins(10, 10, 10, 8)
        ll.setSpacing(8)

        lhdr = QHBoxLayout()
        lbl_sat_hdr = QLabel()
        lbl_sat_hdr.setObjectName("sectionTitle")
        self._tx(lbl_sat_hdr, "卫星")
        lhdr.addWidget(lbl_sat_hdr)
        lhdr.addStretch(1)
        self.lbl_count = QLabel("")
        self.lbl_count.setObjectName("dimLabel")
        lhdr.addWidget(self.lbl_count)
        ll.addLayout(lhdr)

        self.e_search = _CompatLineEdit()
        self.e_search.setObjectName("satSearch")
        self.e_search.setClearButtonEnabled(True)
        def _upd_search_ph():
            self.e_search.setPlaceholderText(tr("搜索：名字/别名/NORAD"))
            self.e_search.setAccessibleName(tr("搜索：名字/别名/NORAD"))
        _upd_search_ph()
        self._lang_hooks.append(_upd_search_ph)
        self.e_search.textChanged.connect(self.fill_list)
        self.e_search.returnPressed.connect(self._open_search_result)
        QShortcut(QKeySequence.Find, self).activated.connect(self._focus_search)
        down = QShortcut(QKeySequence(Qt.Key_Down), self.e_search)
        down.setContext(Qt.WidgetShortcut)
        down.activated.connect(self._open_search_result)
        clear_search = QShortcut(QKeySequence(Qt.Key_Escape), left)
        clear_search.setContext(Qt.WidgetWithChildrenShortcut)
        clear_search.activated.connect(self.e_search.clear)
        ll.addWidget(self.e_search)

        sort_row = QHBoxLayout()
        sort_row.setSpacing(6)
        self.sort_btns = {}
        for k, tk_key in (("time", "过境"), ("elev", "仰角"), ("name", "名称")):
            b = QPushButton()
            b.setObjectName("chipBtn")
            self._tx(b, tk_key)
            b.clicked.connect(lambda _c=False, key=k: self.set_sort(key))
            sort_row.addWidget(b, 1)
            self.sort_btns[k] = b
        ll.addLayout(sort_row)

        self.sat_table = QListView()
        self.sat_table.setObjectName("satList")
        self.sat_table.setModel(self.sat_model)
        self.sat_table.setItemDelegate(SatelliteDelegate(self.sat_table))
        self.sat_table.setUniformItemSizes(True)
        self.sat_table.setMouseTracking(True)
        self.sat_table.setCursor(Qt.PointingHandCursor)
        self.sat_table.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        self.sat_table.setVerticalScrollMode(QAbstractItemView.ScrollPerPixel)
        self.sat_table.setSelectionMode(QAbstractItemView.SingleSelection)
        self.sat_table.setEditTriggers(QAbstractItemView.NoEditTriggers)
        self.sat_table.selectionModel().selectionChanged.connect(self.on_pick)
        ll.addWidget(self.sat_table, 1)

        self.sat_empty = QLabel()
        self.sat_empty.setObjectName("dimLabel")
        self.sat_empty.setAlignment(Qt.AlignCenter)
        self.sat_empty.setWordWrap(True)
        self._tx(self.sat_empty, "没有匹配的卫星\n试试别名或 NORAD 编号")
        self.sat_empty.hide()
        ll.addWidget(self.sat_empty, 1)
        shortcuts = QLabel()
        shortcuts.setObjectName("shortcutHint")
        shortcuts.setAlignment(Qt.AlignCenter)
        self._tx(shortcuts, "Ctrl+F 搜索   ·   Enter 打开   ·   Esc 清除")
        ll.addWidget(shortcuts)

        splitter.addWidget(left)

        # ==== RIGHT WORKSPACE ====
        right_w = QWidget()
        right_w.setObjectName("workspace")
        rl = QVBoxLayout(right_w)
        rl.setContentsMargins(0, 0, 0, 0)
        rl.setSpacing(8)

        # -- 1. Satellite Card --
        card = QFrame()
        card.setObjectName("card")
        cl = QHBoxLayout(card)
        cl.setContentsMargins(12, 10, 12, 10)
        cl.setSpacing(12)

        self.lbl_pic = QLabel()
        self.lbl_pic.setFixedSize(80, 80)
        self.lbl_pic.setAlignment(Qt.AlignCenter)
        self.lbl_pic.setStyleSheet(
            "background-color: #0B1018; border: 1px solid #263042; border-radius: 10px; color: #475569; font-weight: 700;")
        cl.addWidget(self.lbl_pic, 0, Qt.AlignTop)

        info_col = QVBoxLayout()
        info_col.setSpacing(4)

        r0 = QHBoxLayout()
        r0.setSpacing(8)
        self.lbl_name = ElidedLabel("—")
        self.lbl_name.setObjectName("satNameLabel")
        r0.addWidget(self.lbl_name)
        self.lbl_norad = QLabel("")
        self.lbl_norad.setObjectName("badgeInfo")
        r0.addWidget(self.lbl_norad)
        self.lbl_mode = QLabel("")
        self.lbl_mode.setObjectName("badgeWarn")
        r0.addWidget(self.lbl_mode)
        r0.addStretch(1)
        self.btn_fav = QPushButton()
        self._lang_hooks.append(self._render_favourite)
        self._render_favourite()
        self.btn_fav.clicked.connect(self.toggle_fav)
        r0.addWidget(self.btn_fav)
        info_col.addLayout(r0)

        r1 = QHBoxLayout()
        r1.setSpacing(12)
        self.lbl_freq = QLabel("—")
        self.lbl_freq.setObjectName("freqBigLabel")
        r1.addWidget(self.lbl_freq)
        self.lbl_tone = ElidedLabel()
        self.lbl_tone.setObjectName("monoLabel")
        r1.addWidget(self.lbl_tone)
        r1.addStretch(1)
        info_col.addLayout(r1)

        r2 = QHBoxLayout()
        r2.setSpacing(8)
        lbl_tr = QLabel()
        lbl_tr.setObjectName("dimLabel")
        self._tx(lbl_tr, "转发器")
        r2.addWidget(lbl_tr)
        self.cb_trans = ChoiceBox()
        self.cb_trans.setMinimumWidth(222)
        self.cb_trans.setSizeAdjustPolicy(ChoiceBox.AdjustToMinimumContentsLengthWithIcon)
        self.cb_trans.currentIndexChanged.connect(self.on_trans_change)
        r2.addWidget(self.cb_trans)
        self.lbl_extra = ElidedLabel()
        self.lbl_extra.setObjectName("monoLabel")
        r2.addWidget(self.lbl_extra, 1)
        info_col.addLayout(r2)

        # Custom frequency row (hidden unless Custom selected or unknown sat)
        self.frm_custom = QWidget()
        fc = QHBoxLayout(self.frm_custom)
        fc.setContentsMargins(0, 2, 0, 2)
        fc.setSpacing(8)
        lbl_cd = QLabel()
        lbl_cd.setObjectName("dimLabel")
        self._tx(lbl_cd, "下行 MHz（标称）")
        fc.addWidget(lbl_cd)
        self.ent_custom_down = _CompatLineEdit()
        self.ent_custom_down.setFixedWidth(115)
        self.ent_custom_down.editingFinished.connect(self._on_custom_commit)
        fc.addWidget(self.ent_custom_down)

        lbl_cu = QLabel()
        lbl_cu.setObjectName("dimLabel")
        self._tx(lbl_cu, "上行 MHz（空=仅接收）")
        fc.addWidget(lbl_cu)
        self.ent_custom_up = _CompatLineEdit()
        self.ent_custom_up.setFixedWidth(115)
        self.ent_custom_up.editingFinished.connect(self._on_custom_commit)
        fc.addWidget(self.ent_custom_up)
        fc.addStretch(1)
        self.frm_custom.setVisible(False)
        info_col.addWidget(self.frm_custom)

        self.lbl_blurb = QLabel("")
        self.lbl_blurb.setObjectName("dimLabel")
        self.lbl_blurb.setWordWrap(True)
        self.lbl_blurb.setAlignment(Qt.AlignTop | Qt.AlignLeft)
        self.lbl_blurb.setTextFormat(Qt.PlainText)
        self.lbl_blurb.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Minimum)
        info_col.addWidget(self.lbl_blurb)

        cl.addLayout(info_col, 1)
        rl.addWidget(card)

        # -- 2. Ground station & calc parameters strip --
        pbar = QFrame()
        pbar.setObjectName("card")
        pl = QHBoxLayout(pbar)
        pl.setContentsMargins(10, 7, 10, 7)
        pl.setSpacing(6)

        def _add_param(key, val, width):
            lb = QLabel()
            lb.setObjectName("dimLabel")
            self._tx(lb, key)
            pl.addWidget(lb)
            ed = _CompatLineEdit(str(val))
            ed.setFixedWidth(width)
            ed.returnPressed.connect(self.recalc)
            pl.addWidget(ed)
            return ed

        self.e_lat = _add_param("纬度", self.cfg.get("lat", ""), 82)
        self.e_lon = _add_param("经度", self.cfg.get("lon", ""), 90)

        self.btn_locate = QPushButton()
        self.btn_locate.setObjectName("chipBtn")
        self._tx(self.btn_locate, "定位")
        self._lang_hooks.append(lambda: self.btn_locate.setToolTip(tr("自动定位（优先系统定位，失败回退 IP 粗定位）")))
        self._lang_hooks[-1]()
        self.btn_locate.clicked.connect(lambda: self._start_locate(manual=True))
        pl.addWidget(self.btn_locate)

        pl.addStretch(1)
        self.e_days = _add_param("天数", self.cfg.get("days", 3), 40)
        self.e_el = _add_param("仰角°", self.cfg.get("min_el", 10.0), 54)
        self.e_step = _add_param("间隔s", self.cfg.get("step", 10.0), 54)

        self.btn_calc = QPushButton()
        self.btn_calc.setObjectName("accentBtn")
        self._tx(self.btn_calc, "计算")
        self.btn_calc.clicked.connect(self.recalc)
        pl.addStretch(1)
        pl.addWidget(self.btn_calc)

        rl.addWidget(pbar)

        # -- 3. Middle area: Pass table (top) + Instrument panel (bottom) --
        self.vsplit = QSplitter(Qt.Vertical)
        self.vsplit.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Ignored)
        self.vsplit.setHandleWidth(8)
        self.vsplit.setChildrenCollapsible(False)
        rl.addWidget(self.vsplit, 1)

        # Pass list panel
        pass_card = QFrame()
        pass_card.setObjectName("card")
        pass_card.setMinimumHeight(142)
        pcl = QVBoxLayout(pass_card)
        pcl.setContentsMargins(10, 8, 10, 8)
        pcl.setSpacing(8)

        frow = QHBoxLayout()
        frow.setSpacing(6)
        lbl_flt = QLabel()
        lbl_flt.setObjectName("sectionTitle")
        self._tx(lbl_flt, "过境预报")
        frow.addWidget(lbl_flt)
        frow.addSpacing(6)

        self.fbtns = {}
        for val, key in ((0, "全部"), (30, "30°+"), (60, "60°+")):
            b = QPushButton()
            b.setObjectName("chipBtn")
            if val == 0:
                self._tx(b, key)
            else:
                b.setText(key)
            b.clicked.connect(lambda _c=False, v=val: self.set_filter(v))
            frow.addWidget(b)
            self.fbtns[val] = b

        self.btn_checked = QPushButton()
        self.btn_checked.setObjectName("chipBtn")
        self._tx(self.btn_checked, "只看勾选")
        self.btn_checked.clicked.connect(self.toggle_only_checked)
        frow.addWidget(self.btn_checked)

        frow.addStretch(1)
        self.lbl_checked = ElidedLabel()
        self.lbl_checked.setObjectName("dimLabel")
        frow.addWidget(self.lbl_checked)

        self.btn_toggle_inst = QPushButton()
        self.btn_toggle_inst.setObjectName("chipBtn")
        self._tx(self.btn_toggle_inst, "轨道视图")
        self.btn_toggle_inst.setProperty("active", True)
        self.btn_toggle_inst.clicked.connect(self.toggle_inst_panel)
        frow.addWidget(self.btn_toggle_inst)
        pcl.addLayout(frow)

        self.pass_table = QTableWidget(0, 7)
        self.pass_table.setItemDelegateForColumn(0, PassCheckDelegate(self.pass_table))
        self.pass_table.setSelectionBehavior(QAbstractItemView.SelectRows)
        self.pass_table.setSelectionMode(QAbstractItemView.SingleSelection)
        self.pass_table.setEditTriggers(QAbstractItemView.NoEditTriggers)
        self.pass_table.setAlternatingRowColors(True)
        self.pass_table.setMouseTracking(True)
        self.pass_table.setCursor(Qt.PointingHandCursor)
        self.pass_table.verticalHeader().setVisible(False)
        self.pass_table.setShowGrid(False)
        hdr = self.pass_table.horizontalHeader()
        self._lang_hooks.append(lambda: hdr.setToolTip(tr("点表头排序")))
        self._lang_hooks[-1]()
        hdr.setSectionResizeMode(0, QHeaderView.Fixed)
        self.pass_table.setColumnWidth(0, 36)
        for col in range(1, 7):
            hdr.setSectionResizeMode(col, QHeaderView.Stretch)
        hdr.sectionClicked.connect(self._on_header_click)
        self.pass_table.cellClicked.connect(self._on_pass_cell_click)
        self.pass_table.itemSelectionChanged.connect(self.on_row)
        check_pass = QShortcut(QKeySequence(Qt.Key_Space), self.pass_table)
        check_pass.setContext(Qt.WidgetShortcut)
        check_pass.activated.connect(lambda: self._on_pass_cell_click(self.pass_table.currentRow(), 0))
        self.pass_empty = QLabel()
        self.pass_empty.setObjectName("dimLabel")
        self.pass_empty.setAlignment(Qt.AlignCenter)
        self.pass_empty.setWordWrap(True)
        self.pass_empty.setAttribute(Qt.WA_TransparentForMouseEvents)
        empty_layout = QVBoxLayout(self.pass_table.viewport())
        empty_layout.addWidget(self.pass_empty)
        pcl.addWidget(self.pass_table, 1)

        self.vsplit.addWidget(pass_card)

        # Instrument & detail panel (3 sub-cards: Polar Sky | Doppler Curve | Pass Metrics)
        self.inst_card = QFrame()
        self.inst_card.setObjectName("card")
        self.inst_card.setMinimumHeight(132)
        il = QHBoxLayout(self.inst_card)
        il.setContentsMargins(10, 6, 10, 6)
        il.setSpacing(10)

        self.polar = PolarSkyWidget()
        self.polar.setMaximumWidth(225)
        il.addWidget(self.polar, 2)

        self.curve = DopplerCurveWidget()
        il.addWidget(self.curve, 4)

        det_box = QFrame()
        det_box.setObjectName("subCard")
        dl = QVBoxLayout(det_box)
        dl.setContentsMargins(8, 6, 8, 6)
        det_scroll = QScrollArea()
        det_scroll.setWidgetResizable(True)
        det_scroll.setFrameShape(QFrame.NoFrame)
        det_scroll.setStyleSheet("QScrollArea { background: transparent; border: none; }")
        self.lbl_detail = QLabel("")
        self.lbl_detail.setObjectName("monoLabel")
        self.lbl_detail.setTextFormat(Qt.RichText)
        self.lbl_detail.setStyleSheet("font-size: 12px; color: #C9D4E1; background: transparent;")
        self.lbl_detail.setTextInteractionFlags(Qt.TextSelectableByMouse)
        self.lbl_detail.setWordWrap(True)
        self.lbl_detail.setAlignment(Qt.AlignTop | Qt.AlignLeft)
        det_scroll.setWidget(self.lbl_detail)
        dl.addWidget(det_scroll, 1)
        il.addWidget(det_box, 5)

        self.vsplit.addWidget(self.inst_card)
        self.vsplit.setCollapsible(0, False)
        self.vsplit.setCollapsible(1, False)
        self.vsplit.setStretchFactor(0, 3)
        self.vsplit.setStretchFactor(1, 2)
        self._saved_vsplit_sizes = [340, 210]
        self.vsplit.setSizes(self._saved_vsplit_sizes)
        self.vsplit.setMinimumHeight(self.vsplit.minimumSizeHint().height())

        # -- 4. Bottom Radio Write & Queue Control Bar --
        bot = QFrame()
        bot.setObjectName("bottomBar")
        bl = QVBoxLayout(bot)
        bl.setContentsMargins(10, 7, 10, 7)
        bl.setSpacing(4)

        row_ctrl = QHBoxLayout()
        row_ctrl.setSpacing(6)

        self.btn_port = QPushButton()
        self._tx(self.btn_port, "端口")
        self.btn_port.clicked.connect(lambda: self.reload_ports(async_scan=True))
        row_ctrl.addWidget(self.btn_port)

        self.cb_port = ChoiceBox()
        self.cb_port.setEditable(True)
        self.cb_port.setFixedWidth(88)
        row_ctrl.addWidget(self.cb_port)

        self._port_count = 0
        self.lbl_port_badge = QLabel()
        self.lbl_port_badge.setObjectName("badgeErr")
        self._render_port_badge()
        row_ctrl.addStretch(1)
        self.btn_qadd = QPushButton()
        self._tx(self.btn_qadd, "＋ 待写")
        self.btn_qadd.clicked.connect(self.queue_add)
        row_ctrl.addWidget(self.btn_qadd)

        self.btn_qclr = QPushButton()
        self._tx(self.btn_qclr, "清空")
        self.btn_qclr.clicked.connect(self.queue_clear)
        row_ctrl.addWidget(self.btn_qclr)

        self.chk_unlock = QCheckBox()
        self._tx(self.chk_unlock, "允许擦除表区")
        row_ctrl.addWidget(self.chk_unlock)

        row_ctrl.addStretch(1)

        self.btn_write = QPushButton()
        self.btn_write.setObjectName("primaryBtn")
        self._tx(self.btn_write, "写入电台")
        self.btn_write.clicked.connect(self.write_radio)
        row_ctrl.addWidget(self.btn_write)

        bl.addLayout(row_ctrl)

        status_row = QHBoxLayout()
        status_row.addWidget(self.lbl_port_badge)
        self.lbl_status = ElidedLabel()
        self.lbl_status.setObjectName("dimLabel")
        status_row.addWidget(self.lbl_status, 1)
        bl.addLayout(status_row)

        self.prog = QProgressBar()
        self.prog.setRange(0, 100)
        self.prog.setValue(0)
        self.prog.setTextVisible(False)
        self.prog.setFixedWidth(120)
        self.prog.hide()
        status_row.addWidget(self.prog)

        rl.addWidget(bot)
        # Let compact displays scroll instead of overlapping the station
        # controls and the pass table when the satellite description wraps.
        workspace = QScrollArea()
        workspace.setFrameShape(QFrame.NoFrame)
        workspace.setWidgetResizable(True)
        workspace.setStyleSheet("QScrollArea { background: transparent; }")
        workspace.setMinimumWidth(670)
        workspace.setWidget(right_w)
        right_w.setAutoFillBackground(False)
        splitter.addWidget(workspace)
        splitter.setSizes([300, 1010])

        self._tz_row_refresh()
        self._style_sort_chips()
        self._style_filter_chips()

    def _style_sort_chips(self):
        for k, b in self.sort_btns.items():
            b.setProperty("active", k == self.list_sort)
            b.style().unpolish(b)
            b.style().polish(b)

    def _style_filter_chips(self):
        for v, b in self.fbtns.items():
            b.setProperty("active", v == self.el_filter)
            b.style().unpolish(b)
            b.style().polish(b)
        self.btn_checked.setProperty("active", self.only_checked)
        self.btn_checked.style().unpolish(self.btn_checked)
        self.btn_checked.style().polish(self.btn_checked)

    def _set_status(self, text, level="info"):
        colors = {"info": "#94A3B8", "ok": "#34D399", "warn": "#FBBF24", "error": "#F87171"}
        self.lbl_status.setText(text)
        self.lbl_status.setStyleSheet(f"color: {colors.get(level, '#94A3B8')}; font-weight: 600;")

    def _set_busy(self, busy):
        self.prog.setVisible(busy)
        self.busy = busy
        self._busy_radio = busy
        self.btn_tle.setEnabled(not busy and not self._tle_loading)
        for w in (self.btn_write, self.btn_calc, self.btn_qadd, self.btn_qclr, self.btn_port):
            w.setEnabled(not busy)

    # --- serial ports -----------------------------------------------
    def ports(self):
        if not HAVE_SERIAL:
            return []
        return [p.device for p in list_ports.comports()]

    def _apply_ports(self, plist):
        cur = self.cb_port.currentText().strip()
        pref = (self.cfg.get("port") or "").strip()
        self.cb_port.blockSignals(True)
        self.cb_port.clear()
        self.cb_port.addItems(plist)
        target = ""
        if cur and cur in plist:
            target = cur
        elif pref and pref in plist:
            target = pref
        elif "COM7" in plist:
            target = "COM7"
        elif plist:
            target = plist[0]
        if target:
            self.cb_port.setCurrentText(target)
        self.cb_port.blockSignals(False)

        self._port_count = len(plist)
        self._render_port_badge()

        sel = self.cb_port.currentText().strip()
        if sel and sel in plist and self._auto_clock_port != sel:
            self._auto_clock_port = sel
            self._auto_sync_clock(sel)

    def _render_port_badge(self):
        if not hasattr(self, "lbl_port_badge"):
            return
        n = getattr(self, "_port_count", 0)
        if n > 0:
            self.lbl_port_badge.setObjectName("badgeOk")
            self.lbl_port_badge.setText(tr("串口就绪 ({n})").format(n=n))
        else:
            self.lbl_port_badge.setObjectName("badgeErr")
            self.lbl_port_badge.setText(tr("未检测到串口"))
        self.lbl_port_badge.style().unpolish(self.lbl_port_badge)
        self.lbl_port_badge.style().polish(self.lbl_port_badge)

    def _auto_sync_clock(self, port):
        if getattr(self, "_busy_radio", False):
            return
        def work():
            try:
                with Link(port, timeout=1.0) as link:
                    tz_hours = self._tz_hours()
                    if tz_hours is None:
                        link.set_clock()
                    else:
                        link.set_clock(datetime.now(timezone.utc) + timedelta(hours=tz_hours))
            except Exception:
                pass
        threading.Thread(target=work, daemon=True).start()

    def reload_ports(self, async_scan=False):
        if not async_scan:
            self._apply_ports(self.ports())
            return
        def work():
            self._bridge.ports_ready.emit(self.ports())
        threading.Thread(target=work, daemon=True).start()

    # --- satellite list & TLE ---------------------------------------
    def _tle_for(self, norad):
        cache = self._tle_cache()
        hit = cache.get(str(norad))
        if hit and len(hit) >= 3:
            stamp = tle_stamp(hit) or cache_file_time()
            fresh = bool(stamp) and (time.time() - stamp < 600)
            if fresh or self.tle_offline:
                return hit[0], hit[1], hit[2]
        try:
            bulk = core._fetch_bulk()
            got = bulk.get(int(norad))
            if got:
                name, l1, l2 = got
                cache[str(norad)] = [name, l1, l2, time.time()]
                with open(os.path.join(BASE, "tle_cache.json"), "w", encoding="utf-8") as f:
                    json.dump(cache, f, ensure_ascii=False, indent=1)
                return name, l1, l2
        except Exception:
            pass
        return (hit[0], hit[1], hit[2]) if hit else None

    def _tle_cache(self):
        merged = {}
        try:
            with open(os.path.join(RES_DIR, "builtin_tle.json"), encoding="utf-8") as f:
                data = json.load(f)
                if isinstance(data, dict):
                    merged.update(data)
        except Exception:
            pass
        try:
            with open(os.path.join(BASE, "tle_cache.json"), encoding="utf-8") as f:
                data = json.load(f)
                if isinstance(data, dict):
                    merged.update(data)
        except Exception:
            pass
        return merged

    def load_group(self, force=False):
        if self._tle_loading or self.busy:
            return
        self._tle_loading = True
        self.btn_tle.setEnabled(False)
        self.tle_spinner.start()
        self._render_tle_line()
        if not self.sats:
            self.lbl_count.setText(tr("载入…"))

        def work():
            try:
                # A cold start should be usable immediately, even when the
                # network times out. Only one refresh may be in flight.
                if not force:
                    cache = self._tle_cache()
                    cached = merge_cached([], cache)
                    if cached:
                        stamps = [tle_stamp(v) for v in cache.values() if isinstance(v, (list, tuple))]
                        stamp = min((s for s in stamps if s), default=cache_file_time())
                        self._bridge.cached_sats.emit(cached, stamp)

                got = core.fetch_group("amateur")
                sats = []
                for name, l1, l2 in got:
                    try:
                        norad = int(l1[2:7])
                    except (TypeError, ValueError):
                        continue
                    s = core.Sat(norad, name.strip(), 145.800, "未知", "")
                    s.tle = (name, l1, l2)
                    sat_freq.fill(s)
                    sats.append(s)
                have = {x.norad for x in sats}
                for norad in [n for n in sat_freq.EXTRA if n not in have]:
                    got_one = self._tle_for(norad)
                    if not got_one:
                        continue
                    s = core.Sat(norad, sat_freq.EXTRA[norad], 145.800, "未知", "")
                    s.tle = tuple(got_one)
                    sat_freq.fill_extra(s)
                    sats.append(s)
                if not sats:
                    raise ValueError(tr("星历更新失败"))
                sats = merge_cached(sats, self._tle_cache())
                self._bridge.sats_loaded.emit(sats, None)
            except Exception as e:
                self._bridge.sats_loaded.emit(None, str(e))

        threading.Thread(target=work, daemon=True).start()

    def _on_cached_sats(self, sats, stamp):
        self.tle_at = stamp
        self.tle_from_cache = True
        self.set_sats(sats, True)

    def _on_sats_loaded(self, sats, err):
        self._tle_loading = False
        self.tle_spinner.stop()
        self.btn_tle.setEnabled(not self.busy)
        self.btn_tle.setText(tr("更新 TLE"))
        self.tle_offline = sats is None
        self.tle_err = err or ""
        if sats is None:
            if self.sats:
                self._render_tle_line()
            else:
                self.lbl_count.setText(tr("取失败"))
                self.lbl_tle.setText(tr("星历更新失败"))
                self.lbl_tle.setStyleSheet("color: #F87171; font-size: 12px;")
                self._set_status(tr("卫星表失败：{err}").format(err=self.tle_err), "error")
            return
        self.tle_from_cache = False
        self.tle_at = time.time()
        self.set_sats(sats, True)

    def _auto_refresh_tle(self):
        if (not self.busy) and (time.time() - getattr(self, "tle_at", 0.0) >= 600):
            self.load_group(force=True)

    @property
    def _list(self):
        return self.sat_model.items

    def compute_next(self, redraw=True):
        self._cancel_next_passes()
        self.nextp = {}
        self.np_err = []
        try:
            self._ground()
            self.station_unset = False
        except (TypeError, ValueError):
            self.station_unset = True
        if redraw:
            self.fill_list()

    def _ground(self):
        return core.Ground(float(self.cfg.get("lat", "")),
                           float(self.cfg.get("lon", "")))

    def _cancel_next_passes(self):
        self._next_timer.stop()
        if self._next_job is not None:
            self._next_job.set()
            self._next_job = None

    def _start_next_passes(self):
        """Run only for the latest query and station. Never block a list click."""
        missing = [s for s in self._list if s.norad not in self.nextp]
        if self.station_unset or not missing:
            return
        ground = self._ground()
        job = self._next_job = threading.Event()

        def work():
            batch = []
            for sat in missing:
                if job.is_set():
                    return
                result, error = None, None
                try:
                    sr = Satrec.twoline2rv(sat.tle[1], sat.tle[2])
                    result = core.next_pass_fast(sr, ground, min_el=0.0, horizon_h=48.0)
                except Exception as exc:
                    error = repr(exc)
                batch.append((sat.norad, result, error))
                if len(batch) == 64:
                    self._bridge.next_ready.emit(job, batch, False)
                    batch = []
            self._bridge.next_ready.emit(job, batch, True)

        threading.Thread(target=work, daemon=True).start()

    def _on_next_ready(self, job, batch, last):
        if job is not self._next_job:
            return
        for number, result, error in batch:
            # Cache a negative result too. Some satellites never rise here.
            self.nextp[number] = result
            if error:
                self.np_err.append((number, error))
        if last:
            self._next_job = None
            self._display_satellites(list(self._list))
        else:
            self.sat_table.viewport().update()

    def set_sats(self, sats, ok):
        self.group_ok = ok
        self.sats = sats
        self.by_norad = {s.norad: s for s in sats}
        self._search_index = [(s, name_keys(s), str(s.norad)) for s in sats]
        self._render_tle_line()
        self.compute_next(redraw=False)
        want = self.sat.norad if self.sat else self.cfg.get("norad", 25544)
        target = self.by_norad.get(want) or (sats[0] if sats else None)
        if target:
            if (self.sat and self.sat.norad == target.norad
                    and self.sat.name == target.name and self.sat.tle == target.tle):
                # An unchanged refresh must not wipe checked passes or edits.
                self.sat = target
            else:
                self.select_sat(target)
        self.fill_list()

    def set_sort(self, key):
        self.list_sort = key
        self._style_sort_chips()
        self.fill_list()

    def _grade(self, s):
        np_ = self.nextp.get(s.norad)
        if not np_:
            return 2
        return 0 if np_[1] >= self.low_el else 1

    def _next_key(self, s):
        np_ = self.nextp.get(s.norad)
        return np_[0].timestamp() if np_ else 9e18

    def _amateur_norads(self):
        if self._am_base is None:
            self._am_base = amateur_base_norads()
        try:
            manual = {int(k) for k in (self.cfg.get("freq") or {})}
        except (TypeError, ValueError):
            manual = set()
        return self._am_base | manual | set(self.cfg.get("fav", []))

    def _label(self, s, fav):
        full = (s.name or "").strip()
        parts = name_parts(full)
        short = parts[0] if parts else full
        cn = None if i18n.get_language() == "en" else sat_freq.CNNAME.get(s.norad)
        if cn:
            if norm_key(short) and norm_key(short) in norm_key(cn):
                base = cn
            elif wide_len(f"{cn} · {full}") <= 25:
                base = f"{cn} · {full}"
            else:
                base = cn
        else:
            base = full if wide_len(full) <= 25 else short
        if wide_len(base) > 25:
            while base and wide_len(base) + 2 > 25:
                base = base[:-1]
            base += "…"
        return ("★" if s.norad in fav else " ") + base

    def fill_list(self):
        self._cancel_next_passes()
        words = _search_words(self.e_search.text())
        if words:
            items = [s for s, keys, number in self._search_index if _matches(keys, number, words)]
        else:
            am = self._amateur_norads()
            items = [s for s in self.sats if s.norad in am]
        self._display_satellites(items)
        if not self.station_unset and any(s.norad not in self.nextp for s in items):
            self._next_timer.start(120)

    def _display_satellites(self, items):
        fav = set(self.cfg.get("fav", []))
        if self.list_sort == "time":
            items.sort(key=lambda s: (s.norad not in fav, self._grade(s), self._next_key(s)))
        elif self.list_sort == "elev":
            items.sort(key=lambda s: (s.norad not in fav, self._grade(s), -(
                self.nextp[s.norad][1] if self.nextp.get(s.norad) else -1)))
        else:
            items.sort(key=lambda s: (s.norad not in fav, self._grade(s), s.name))

        query = self.e_search.text().strip()
        if query.isdecimal():
            items.sort(key=lambda s: str(s.norad) != query)

        # Row numbers change on every search. Only the opened NORAD may stay
        # selected. A recycled selection suppresses Qt's next selectionChanged.
        view = self.sat_table
        selected = self.sat.norad if self.sat else None
        row = next((i for i, s in enumerate(items) if s.norad == selected), -1)
        with QSignalBlocker(view.selectionModel()):
            view.selectionModel().clear()
            self.sat_model.replace(items, fav, self.cur_tz())
            if row >= 0:
                view.setCurrentIndex(self.sat_model.index(row))
            else:
                view.scrollToTop()
        empty = bool(query and not items)
        view.setVisible(not empty)
        self.sat_empty.setVisible(empty)
        self._render_count()

    def _focus_search(self):
        self.e_search.setFocus()
        self.e_search.selectAll()

    def _open_search_result(self):
        if self._list:
            self.sat_table.setCurrentIndex(self.sat_model.index(0))
            self.sat_table.setFocus()

    def on_pick(self):
        rows = self.sat_table.selectionModel().selectedRows()
        if not rows:
            return
        idx = rows[0].row()
        if 0 <= idx < len(self._list) and self.sat is not self._list[idx]:
            self.select_sat(self._list[idx])

    def _render_favourite(self):
        active = bool(self.sat and self.sat.norad in self.cfg.get("fav", []))
        self.btn_fav.setText(tr("★ 已收藏") if active else tr("☆ 收藏"))
        self.btn_fav.setProperty("favourite", active)
        self.btn_fav.style().unpolish(self.btn_fav)
        self.btn_fav.style().polish(self.btn_fav)

    def toggle_fav(self):
        if not self.sat:
            return
        fav = list(self.cfg.get("fav", []))
        if self.sat.norad in fav:
            fav.remove(self.sat.norad)
        else:
            fav.append(self.sat.norad)
        self.cfg["fav"] = fav
        self._render_favourite()
        self.save_cfg()
        self.fill_list()

    def _set_sat_picture(self, norad):
        p = os.path.join(PIC_DIR, f"{norad}.png")
        if os.path.exists(p):
            pm = QPixmap(p)
            if not pm.isNull():
                self.lbl_pic.setPixmap(pm.scaled(76, 76, Qt.KeepAspectRatio, Qt.SmoothTransformation))
                return
        self.lbl_pic.setPixmap(satellite_icon(50, self.devicePixelRatioF()))

    def select_sat(self, s):
        same_sat = self.sat is not None and self.sat.norad == s.norad
        old_channels = self._trs()
        old_index = self.cb_trans.currentIndex()
        custom = same_sat and old_index == len(old_channels)
        previous = None
        if same_sat and 0 <= old_index < len(old_channels):
            previous = match_transponder(s, old_channels[old_index].name)
        self.sat = s
        self._render_favourite()
        self.cfg["norad"] = s.norad
        self.save_cfg()

        self.lbl_name.setText(s.name)
        self.lbl_norad.setText(f"NORAD {s.norad}")
        self._set_sat_picture(s.norad)

        trs = self._trs()
        channel = trs.index(previous) if previous else 0
        with QSignalBlocker(self.cb_trans):
            self.cb_trans.clear()
            self.cb_trans.addItems(self._trans_values())
            self.cb_trans.setCurrentIndex(len(trs) if custom else channel)

        self.custom_tr = None
        self._last_trans_i = channel
        self._show_custom(custom or not trs)
        if not custom:
            self._fill_custom_defaults(channel)
        self._show_freq()

        extra = []
        if s.aprs:
            extra.append(f"APRS {s.aprs:g} MHz")
        if s.sstv:
            sstv_mhz = getattr(s, "sstv_mhz", 0.0) or 0.0
            extra.append((f"SSTV {sstv_mhz:.3f} MHz {s.sstv}".strip()
                          if sstv_mhz else f"SSTV {s.sstv}"))
        self.lbl_extra.setText("   ".join(extra))
        self.lbl_blurb.setText(tr(s.blurb or "业余卫星"))

        try:
            self.satrec = core.Satrec.twoline2rv(s.tle[1], s.tle[2])
        except Exception:
            self.satrec = None
        self.recalc()

    def _trs(self):
        s = self.sat
        return list(getattr(s, "transponders", []) or []) if s else []

    def _show_custom(self, show):
        self.frm_custom.setVisible(bool(show))

    def _custom_bad(self, bad):
        self.ent_custom_down.setProperty("bad", bool(bad))
        self.ent_custom_down.style().unpolish(self.ent_custom_down)
        self.ent_custom_down.style().polish(self.ent_custom_down)

    def _manual_freq(self, norad):
        v = (self.cfg.get("freq") or {}).get(str(norad))
        if not isinstance(v, dict):
            return None
        try:
            down = float(v["down"])
            up = float(v.get("up") or 0.0)
        except (KeyError, TypeError, ValueError):
            return None
        return (down, up) if down > 0 else None

    def _remember_manual(self, norad, tr0):
        table = self.cfg.setdefault("freq", {})
        want = {"down": round(tr0.down_mhz, 4), "up": round(tr0.up_mhz, 4)}
        if table.get(str(norad)) != want:
            table[str(norad)] = want
            self.save_cfg()

    def _fill_custom_defaults(self, up_from_index=0):
        s = self.sat
        trs = self._trs()
        down = up = ""
        if s is not None:
            if s.known:
                down = f"{s.freq_mhz:.4f}"
                if 0 <= up_from_index < len(trs) and trs[up_from_index].up_mhz:
                    up = f"{trs[up_from_index].up_mhz:.4f}"
            else:
                saved = self._manual_freq(s.norad)
                if saved:
                    down = f"{saved[0]:.4f}"
                    up = f"{saved[1]:.4f}" if saved[1] else ""
        for e, v in ((self.ent_custom_down, down), (self.ent_custom_up, up)):
            e.delete(0, "end")
            if v:
                e.insert(0, v)
        self._custom_bad(False)

    def sel_trans(self):
        s = self.sat
        if not s:
            return None
        trs = self._trs()
        i = self.cb_trans.currentIndex()
        if i == len(trs):
            base_tone = trs[0].tone_hz if trs else (getattr(s, "up_tone", 0.0) or 0.0)
            tr0 = sat_freq.make_custom_transponder(
                self.ent_custom_down.text(), self.ent_custom_up.text(), base_tone)
            if tr0 is None:
                self._custom_bad(True)
                return self.custom_tr
            self._custom_bad(False)
            self.custom_tr = tr0
            return tr0
        if not (0 <= i < len(trs)):
            if not trs:
                return None
            i = 0
        return trs[i]

    def _show_freq(self):
        s = self.sat
        if not s:
            return
        tr0 = self.sel_trans()
        if not s.known and tr0 is None:
            self.lbl_freq.setText(tr("频率未知"))
            self.lbl_tone.setText("")
            self.lbl_mode.setText(tr("手动填下行频点"))
            return
        down_mhz = tr0.down_mhz if tr0 else s.freq_mhz
        up_mhz = tr0.up_mhz if tr0 else (getattr(s, "up_mhz", 0.0) or 0.0)
        tone_hz = tr0.tone_hz if tr0 else (getattr(s, "up_tone", 0.0) or 0.0)
        mode_txt = tr(tr0.name if tr0 else s.mode)
        self.lbl_freq.setText(f"{down_mhz:.4f} MHz ↓")
        if up_mhz > 0:
            t_str = tr(" · 亚音 {t} Hz").format(t=f"{tone_hz:g}") if tone_hz else ""
            self.lbl_tone.setText(tr("上行 {m} MHz{t}").format(m=f"{up_mhz:.4f}", t=t_str))
        else:
            self.lbl_tone.setText(tr("下行"))
        self.lbl_mode.setText(mode_txt)

    def _on_custom_commit(self):
        if not self.sat:
            return
        tr0 = self.sel_trans()
        if tr0 is not None and not self.sat.known:
            self._remember_manual(self.sat.norad, tr0)
        self._show_freq()
        self.recalc()

    def on_trans_change(self, idx=None):
        if not self.sat:
            return
        trs = self._trs()
        i = self.cb_trans.currentIndex()
        is_custom = (i == len(trs))
        if is_custom:
            self._fill_custom_defaults(self._last_trans_i)
        else:
            self._last_trans_i = i
        self._show_custom(is_custom)
        self._show_freq()
        self.recalc()

    # --- geolocation ------------------------------------------------
    def _has_saved_coord(self) -> bool:
        try:
            la = float(self.e_lat.text().strip())
            lo = float(self.e_lon.text().strip())
            return -90.0 <= la <= 90.0 and -180.0 <= lo <= 180.0
        except (TypeError, ValueError):
            return False

    def _start_locate(self, manual: bool = False):
        if self._locating:
            return
        has_coord = self._has_saved_coord()
        allow_ip = manual or (not has_coord)
        self._locating = True
        if hasattr(self, "btn_locate"):
            self.btn_locate.setEnabled(False)
            if manual:
                self.btn_locate.setText(tr("定位中…"))
                self._set_status(tr("正在定位…"), "info")

        def work():
            try:
                res = geo_locate.locate(allow_ip_fallback=allow_ip)
                self._bridge.locate_done.emit(manual, res, None)
            except Exception as e:
                self._bridge.locate_done.emit(manual, None, str(e))

        threading.Thread(target=work, daemon=True).start()

    def _on_locate_done(self, manual: bool, res, err):
        self._locating = False
        if hasattr(self, "btn_locate"):
            self.btn_locate.setEnabled(True)
            self.btn_locate.setText(tr("定位"))
        if res is None:
            if manual:
                self._set_status(
                    tr("定位失败，请检查系统位置权限或网络，或手动输入经纬度"),
                    "warn",
                )
            return
        lat_s = f"{res.lat:.4f}"
        lon_s = f"{res.lon:.4f}"
        prev_ll = (self.cfg.get("lat"), self.cfg.get("lon"))
        self.e_lat.setText(lat_s)
        self.e_lon.setText(lon_s)
        self.cfg["lat"] = float(lat_s)
        self.cfg["lon"] = float(lon_s)
        self.save_cfg()
        if res.source == "windows":
            msg = tr("已定位（系统定位：{lat}, {lon}）").format(lat=lat_s, lon=lon_s)
        else:
            if res.city:
                msg = tr("已定位（IP 粗定位 · {city}：{lat}, {lon}，可手动微调）").format(
                    city=res.city, lat=lat_s, lon=lon_s
                )
            else:
                msg = tr("已定位（IP 粗定位：{lat}, {lon}，可手动微调）").format(
                    lat=lat_s, lon=lon_s
                )
        self._set_status(msg, "info")
        if prev_ll != (self.cfg["lat"], self.cfg["lon"]):
            self.compute_next(redraw=True)
        if self.satrec:
            self.recalc()

    # --- pass calculation -------------------------------------------
    def params(self, for_passes=False):
        def invalid(key, level="error", **fields):
            if for_passes:
                self._pass_message(key, level, fields)
            else:
                self._set_status(tr(key).format(**fields), level)

        raw_lat = self.e_lat.text().strip()
        raw_lon = self.e_lon.text().strip()
        if not raw_lat or not raw_lon:
            return invalid("先填经纬度（十进制度，如 31.2304 / 121.4737）", "warn")
        try:
            lat = float(raw_lat)
            lon = float(raw_lon)
            days = int(float(self.e_days.text()))
            min_el = float(self.e_el.text())
            step = float(self.e_step.text())
        except (ValueError, OverflowError):
            return invalid("经纬度/天数/仰角/间隔 填数字")
        if not (-90 <= lat <= 90 and -180 <= lon <= 180):
            return invalid("纬度 -90..90，经度 -180..180")
        min_step = core.DPH_STEP_MS_MIN / 1000.0
        if not min_step <= step < float("inf"):
            return invalid("间隔最小 {n} 秒", n=int(min_step))
        if not (1 <= days <= 10):
            return invalid("天数 1..10")
        prev_ll = (self.cfg.get("lat"), self.cfg.get("lon"))
        self.cfg.update(lat=lat, lon=lon, days=days, min_el=min_el, step=step)
        self.save_cfg()
        if prev_ll != (lat, lon):
            self.compute_next(redraw=True)
        return lat, lon, days, min_el, step

    def recalc(self):
        # Invalidate old work before any early return, including missing TLE,
        # station or frequency. A checked pass must never migrate to a new sat.
        self._recalc_gen += 1
        gen = self._recalc_gen
        self._pass_timer.stop()
        self._pending_prediction = None
        if self.only_checked:
            self.only_checked = False
            self._style_filter_chips()
        self._pass_message("计算中…", "info")
        self.show_passes([])
        if not self.satrec:
            self._pass_message("星历不可用，请更新 TLE")
            return
        p = self.params(for_passes=True)
        if not p:
            return
        lat, lon, days, min_el, step = p
        gnd = core.Ground(lat, lon)
        sat_now = self.sat
        satrec_now = self.satrec
        tr_now = self.sel_trans()
        if tr_now is None and not sat_now.known:
            self._pass_message("先填下行频点")
            return
        freq = (tr_now.down_mhz if tr_now else sat_now.freq_mhz) * 1e6

        def work():
            try:
                ps = core.find_passes(satrec_now, gnd, freq, days=days,
                                      min_el=min_el, step=step,
                                      max_passes=core.DPH_PASS_MAX)
            except Exception as exc:
                self._bridge.passes_failed.emit(gen, str(exc))
                return
            for one in ps:
                one.name = sat_now.name[:16]
                one.norad = sat_now.norad
                one.step_ms = int(round(step * 1000))
                if tr_now:
                    one.freq10 = tr_now.freq10
                    one.trans_name = tr_now.name
                    one.up10 = tr_now.up10
                    one.ctcss10 = tr_now.ctcss10
            self._bridge.passes_ready.emit(gen, ps)

        # The card updates immediately. Wait for quick keyboard navigation to
        # settle before launching the expensive multi-day prediction.
        self._pending_prediction = work
        self._pass_timer.start(75)

    def _run_prediction(self):
        if self._pending_prediction is None:
            return
        if self._pass_thread and self._pass_thread.is_alive():
            self._pass_timer.start(35)
            return
        self._pass_thread = threading.Thread(target=self._pending_prediction, daemon=True)
        self._pending_prediction = None
        self._pass_thread.start()

    def _pass_message(self, key, level="warn", fields=None):
        self._pass_note = (key, level, fields)
        text = tr(key).format(**(fields or {}))
        self.pass_empty.setText(text)
        self._set_status(text, level)

    def _on_passes_failed(self, gen, error):
        if gen == self._recalc_gen:
            self._pass_message("过境计算失败：{err}", "error", {"err": error})

    def _on_passes_ready(self, gen, ps):
        if gen != self._recalc_gen:
            return
        self._pass_note = None
        self._pass_tz = self._tz_hours()
        self.show_passes(ps)

    def set_filter(self, val, redraw=True):
        self.el_filter = val
        self._style_filter_chips()
        if redraw:
            self.show_passes(self.passes)

    def toggle_only_checked(self):
        self.only_checked = not self.only_checked
        self._style_filter_chips()
        self.show_passes(self.passes)

    def toggle_inst_panel(self):
        showing = not self.inst_card.isVisible()
        if not showing:
            cur = self.vsplit.sizes()
            if len(cur) == 2 and cur[1] > 0:
                self._saved_vsplit_sizes = cur
            self.inst_card.setVisible(False)
        else:
            self.inst_card.setVisible(True)
            self.vsplit.setSizes(self._saved_vsplit_sizes or [340, 210])
        self.vsplit.setMinimumHeight(self.vsplit.minimumSizeHint().height())
        self.btn_toggle_inst.setProperty("active", showing)
        self.btn_toggle_inst.style().unpolish(self.btn_toggle_inst)
        self.btn_toggle_inst.style().polish(self.btn_toggle_inst)

    def _on_header_click(self, col):
        col_keys = {1: "time", 2: "time", 3: "time", 4: "dur", 5: "el", 6: "az"}
        k = col_keys.get(col)
        if k:
            self.sort_by(k)

    def sort_by(self, key):
        if key == "down":
            key = "time"
        if self.sort_key == key:
            self.sort_rev = not self.sort_rev
        else:
            self.sort_key = key
            self.sort_rev = key in ("el", "dur")
        self.show_passes(self.passes)

    def show_passes(self, ps):
        self.passes = ps
        key = self.sort_key
        if key == "el":
            ordered = sorted(ps, key=lambda p: p.max_el, reverse=self.sort_rev)
        elif key == "dur":
            ordered = sorted(ps, key=lambda p: p.duration, reverse=self.sort_rev)
        elif key == "az":
            ordered = sorted(ps, key=lambda p: p.tca_az, reverse=self.sort_rev)
        else:
            ordered = sorted(ps, key=lambda p: p.aos, reverse=self.sort_rev)

        if self.el_filter > 0:
            ordered = [p for p in ordered if p.max_el >= self.el_filter]
        if self.only_checked:
            ordered = [p for p in ordered if id(p) in self.checked]

        self.rows = ordered
        ids = {id(p) for p in ps}
        self.checked &= ids
        self._render_checked()

        arrow = " ▼" if self.sort_rev else " ▲"
        sk = "time" if key == "time" else key
        headers = [
            "✓",
            tr("日期") + (arrow if sk == "time" else ""),
            tr("开始"),
            tr("结束"),
            tr("时长") + (arrow if sk == "dur" else ""),
            tr("最高仰角") + (arrow if sk == "el" else ""),
            tr("方位") + (arrow if sk == "az" else ""),
        ]
        self.pass_table.setHorizontalHeaderLabels(headers)

        self.pass_table.blockSignals(True)
        self.pass_table.setRowCount(len(ordered))
        tz = self.cur_tz()
        for i, p in enumerate(ordered):
            up, dn = local(p.aos, tz), local(p.los, tz)
            picked = id(p) in self.checked
            vals = [
                "",
                up.strftime("%m-%d"),
                up.strftime("%H:%M:%S"),
                dn.strftime("%H:%M:%S"),
                f"{p.duration // 60}:{p.duration % 60:02d}",
                f"{p.max_el:.0f}°",
                f"{p.tca_az:.0f}°",
            ]
            for c, v in enumerate(vals):
                item = QTableWidgetItem(v)
                item.setTextAlignment(Qt.AlignCenter)
                if c == 0:
                    self._mark_pass(item, picked)
                elif p.max_el >= 60 and c == 5:
                    item.setForeground(QColor("#F59E0B"))
                elif picked:
                    item.setForeground(QColor("#93C5FD"))
                self.pass_table.setItem(i, c, item)
            self.pass_table.setRowHeight(i, 28)

        hot = sum(1 for p in ps if p.max_el >= 60)
        if not self._pass_note:
            self._set_status(tr("{n} 个过境 · {hot} 个 60°+").format(n=len(ps), hot=hot), "info")
        self.pass_empty.setVisible(not ordered)
        if ordered:
            self.pass_table.selectRow(0)
            self.pass_table.blockSignals(False)
            self.show_detail(ordered[0])
        else:
            self.pass_table.blockSignals(False)
            if not self._pass_note:
                self.pass_empty.setText(tr("当前筛选下没有过境，请调整筛选条件") if ps else
                                        tr("暂无过境，请增加天数或降低最低仰角"))
            self.polar.set_pass(None)
            self.curve.set_pass(None)
            self.lbl_detail.setText("")

    def _render_checked(self):
        self.lbl_checked.setText(tr("已勾选 {n} 趟").format(n=len(self.checked)) if self.checked else "")

    @staticmethod
    def _mark_pass(item, picked):
        item.setData(Qt.UserRole, picked)
        item.setData(Qt.AccessibleTextRole, tr("已勾选") if picked else tr("未勾选"))

    def _on_pass_cell_click(self, row, col):
        if not (0 <= row < len(self.rows)):
            return
        p = self.rows[row]
        if col == 0:
            if id(p) in self.checked:
                self.checked.discard(id(p))
            else:
                self.checked.add(id(p))
            picked = id(p) in self.checked
            if self.only_checked:
                self.show_passes(self.passes)
                return
            self._render_checked()
            self._mark_pass(self.pass_table.item(row, 0), picked)
        self.show_detail(p)

    def on_row(self):
        rows = self.pass_table.selectionModel().selectedRows()
        if rows:
            idx = rows[0].row()
            if 0 <= idx < len(self.rows):
                self.show_detail(self.rows[idx])

    def show_detail(self, p):
        self.polar.set_pass(p)
        self.curve.set_pass(p)

        tr0 = self.sel_trans()
        down_mhz = tr0.down_mhz if tr0 else self.sat.freq_mhz
        up_mhz = tr0.up_mhz if tr0 else (getattr(self.sat, "up_mhz", 0.0) or 0.0)
        if tr0:
            tone_txt = f"{tr0.tone_hz:g} Hz" if tr0.tone_hz else ""
        else:
            tone_txt = self.sat.tone or ""
        mode_txt = tr(tr0.name if tr0 else self.sat.mode)
        freq = (getattr(p, "freq10", 0) or round(down_mhz * 1e5)) * 10
        tz = self.cur_tz()
        up, tc, dn = local(p.aos, tz), local(p.tca, tz), local(p.los, tz)
        lo, hi = p.span
        sstv_hz = getattr(self.sat, "sstv_mhz", 0.0) or 0.0
        sstv_txt = (f"{sstv_hz:.3f} MHz {self.sat.sstv or ''}".strip()
                    if sstv_hz > 0 else (self.sat.sstv or "—"))

        # The three labels use the same colours as the polar plot.
        events = (
            (tr("升起"), "#49DBAF", up, p.aos_el, p.aos_az),
            (tr("最高"), "#F9C66B", tc, p.max_el, p.tca_az),
            (tr("落下"), "#FF878E", dn, p.los_el, p.los_az),
        )
        times = "".join(
            f'<tr><td style="color:{color}">{event}</td><td>{when:%m-%d %H:%M:%S}</td>'
            f'<td align="right">{tr("仰角")} {max(0.0, el):.1f}°</td>'
            f'<td align="right">{tr("方位")} {az:.0f}°</td></tr>'
            for event, color, when, el, az in events
        )
        lines = [
            f"{tr('直线距离')}  {tr('{r} km   径向速度 {v} km/s').format(r=f'{p.tca_range:.0f}', v=f'{p.tca_rate:+.2f}')}",
            f"{tr('多普勒')}  {hi:+.0f} … {lo:+.0f} Hz   @ {freq / 1e6:.4f} MHz",
            f"{tr('收发')}  {tr('{m} {d} MHz ↓ / {u} MHz ↑{tone}').format(m=mode_txt, d=f'{down_mhz:.3f}', u=f'{up_mhz:.3f}', tone=(tr('  哑音 {t}').format(t=tone_txt) if tone_txt else ''))}",
        ]
        vr = getattr(self.sat, "voice_rx_mhz", 0.0) or 0.0
        if vr > 0:
            vt = getattr(self.sat, "voice_tx_mhz", 0.0) or 0.0
            lines.append(f"{tr('语音')}  {tr('{v} MHz ↓ / {u} MHz ↑（欧洲上行 145.200）   直通，不走中继').format(v=f'{vr:.3f}', u=f'{vt:.3f}')}")
        lines.append(f"SSTV  {tr('{s}（只收）   APRS {a}').format(s=sstv_txt, a=f'{self.sat.aprs or "—"}{" MHz" if self.sat.aprs else ""}')}")
        self.lbl_detail.setText(
            '<table width="100%" cellpadding="0" cellspacing="2">' + times + '</table>'
            + '<br>'.join(escape(line) for line in lines)
        )

    # --- write queue -------------------------------------------------
    def _all_sats(self):
        out, seen = [], set()
        pool = [self.sat] + list(getattr(self, "sats", None) or []) + list(getattr(self, "_list", None) or [])
        for st in pool:
            if st is None:
                continue
            try:
                key = int(getattr(st, "norad", 0) or 0) or id(st)
            except (TypeError, ValueError):
                key = id(st)
            if key in seen:
                continue
            seen.add(key)
            out.append(st)
        return out

    def queue_add(self):
        sel = [p for p in self.rows if id(p) in self.checked]
        if not sel:
            self._set_status(tr("先勾选过境"), "warn")
            self.pass_table.setFocus()
            return
        sat = self.sat
        tr0 = self.sel_trans()
        for p in sel:
            key = (getattr(p, "norad", None), int(p.aos.timestamp()))
            if not any((getattr(q, "norad", None), int(q.aos.timestamp())) == key for q in self.queue):
                p.name = sat.name[:16]
                if tr0:
                    p.freq10 = tr0.freq10
                    p.up10 = tr0.up10
                    p.ctcss10 = tr0.ctcss10
                    p.trans_name = tr0.name
                else:
                    p.freq10 = sat.freq10
                    p.up10 = int(round((getattr(sat, "up_mhz", 0.0) or 0.0) * 1e6 / 10))
                    p.ctcss10 = int(round((getattr(sat, "up_tone", 0.0) or 0.0) * 10))
                    p.trans_name = sat.mode or ""
                self.queue.append(p)
        self.queue_update()

    def queue_clear(self):
        self.queue = []
        self.queue_update()

    def queue_update(self):
        self.btn_qadd.setText(tr("＋ 待写") + (f" ({len(self.queue)})" if self.queue else ""))
        if not self.queue:
            self.btn_qadd.setToolTip("")
            self._set_status("", "info")
            return
        names = {}
        for p in self.queue:
            names[getattr(p, "name", "SAT")] = names.get(getattr(p, "name", "SAT"), 0) + 1
        parts = " ".join(f"{k}×{v}" for k, v in names.items())
        summary = tr("待写 {n} 段：{parts}").format(n=len(self.queue), parts=parts)
        self.btn_qadd.setToolTip(summary)
        self._set_status(summary, "info")

    # --- write ------------------------------------------------------
    def write_radio(self):
        if self.busy:
            return
        if not HAVE_SERIAL:
            self._set_status(tr("没装 pyserial：pip install pyserial"), "error")
            return
        port = self.cb_port.currentText().strip()
        if not port:
            self._set_status(tr("先选串口"), "warn")
            self.cb_port.setFocus()
            return
        if self.sat and self.cb_trans.currentIndex() == len(self._trs()):
            trs = self._trs()
            base_tone = trs[0].tone_hz if trs else (getattr(self.sat, "up_tone", 0.0) or 0.0)
            if sat_freq.make_custom_transponder(
                    self.ent_custom_down.text(), self.ent_custom_up.text(), base_tone) is None:
                self._custom_bad(True)
                self._set_status(tr("自定义频率无效，请检查下行/上行输入"), "error")
                self.ent_custom_down.setFocus()
                return
        sel = list(self.queue) if self.queue else [p for p in self.rows if id(p) in self.checked]
        if not sel:
            self._set_status(tr("没勾选过境"), "warn")
            self.pass_table.setFocus()
            return
        sel.sort(key=lambda q: q.aos)

        checked = [p for p in self.rows if id(p) in self.checked]
        if self.queue and checked and not all(any(c is q for q in self.queue) for c in checked):
            log_line("QUEUE", tr("写入用待写队列 {n} 段；{m} 段勾选未参与（要换请先清队列）")
                     .format(n=len(self.queue), m=len(checked)))

        try:
            changed, missing = refresh_entry_freqs(self._all_sats(), sel, self.sat)
        except Exception as e:
            log_line("QUEUE", f"refresh failed: {type(e).__name__}: {e}")
            changed, missing = 0, []

        if missing:
            QMessageBox.warning(
                self, tr("频率"),
                tr("这 {n} 段找不到对应的卫星，沿用原频率：\n\n{p}").format(
                    n=len(missing), p="\n".join(f"    {m}" for m in missing[:8])))
        for q in sel:
            log_line("QUEUE", "  {n:<16} {d:.4f} ↓  {u:.4f} ↑  {c}".format(
                n=str(getattr(q, "name", ""))[:16],
                d=(getattr(q, "freq10", 0) or 0) / 1e5,
                u=(getattr(q, "up10", 0) or 0) / 1e5,
                c=(f"{q.ctcss10 / 10:.1f} Hz" if getattr(q, "ctcss10", 0) else tr("无哑音"))))
        if changed:
            log_line("QUEUE", tr("已按当前转发器刷新 {n} 段频率").format(n=changed))

        try:
            tr_now = self.sel_trans()
            cur_norad = getattr(self.sat, "norad", None)
            if tr_now is not None and cur_norad is not None:
                f10, u10, c10 = _trans_freqs(tr_now)
                for q in sel:
                    if (getattr(q, "norad", None) == cur_norad
                            and str(getattr(q, "trans_name", "")) == str(getattr(tr_now, "name", ""))):
                        q.freq10, q.up10, q.ctcss10 = f10, u10, c10
        except Exception as e:
            log_line("QUEUE", f"custom trans refresh skipped: {type(e).__name__}: {e}")

        nofreq = [q for q in sel if not getattr(q, "freq10", 0)]
        if nofreq:
            self._set_status(
                tr("{n} 段没有下行频点：请先填下行 MHz 并重算过境").format(n=len(nofreq)), "error")
            return

        if len(sel) > core.DPH_PASS_MAX:
            QMessageBox.critical(
                self, tr("过境"), tr("超过 {m} 条：条目区只放 {m} 条").format(m=core.DPH_PASS_MAX))
            return
        keep = core.fit_keep(sel)
        if keep < len(sel):
            used = core.table_used(sel)
            drop = sel[keep:]
            lines = "\n".join(
                f"    {q.aos.strftime('%m-%d %H:%M')}  {getattr(q, 'duration', 0)} s"
                for q in drop[:6])
            if len(drop) > 6:
                lines += "\n" + tr("…… 还有 {n} 趟").format(n=len(drop) - 6)
            msg = tr("这张表 {used} B，表区 {cap} B，\n超出 {over} B。\n\n"
                     "去掉最后 {d} 趟：剩 {left} 趟 / {fits} B\n{lines}\n\n"
                     "去掉这 {d} 趟？").format(
                used=f"{used:,}", cap=f"{core.DPH_REGION:,}", over=f"{used - core.DPH_REGION:,}",
                d=len(drop), left=len(sel) - len(drop),
                fits=f"{core.table_used(sel[:keep]):,}", lines=lines)
            if QMessageBox.question(self, tr("表格超了"), msg, QMessageBox.Yes | QMessageBox.No, QMessageBox.No) != QMessageBox.Yes:
                return
            for q in drop:
                self.checked.discard(id(q))
                self.queue = [x for x in self.queue if x is not q]
            self.queue_update()
            self.show_passes(self.passes)
            sel = sel[:keep]
            self._set_status(tr("去掉 {d} 趟 · {s} 趟 {b} B").format(
                d=len(drop), s=len(sel), b=f"{core.table_used(sel):,}"), "info")
            if not sel:
                QMessageBox.critical(self, tr("过境"), tr("一趟都装不下：调大间隔"))
                return

        p = self.params()
        if not p:
            return

        try:
            tr0 = self.sel_trans()
            if tr0:
                up10, ctcss10 = tr0.up10, tr0.ctcss10
            else:
                up_mhz = getattr(self.sat, "up_mhz", 0.0) or 0.0
                up_tone = getattr(self.sat, "up_tone", 0.0) or 0.0
                up10 = int(round(up_mhz * 1e6 / 10)) if up_mhz else 0
                ctcss10 = int(round(up_tone * 10)) if up_tone else 0
            step_ms = sel[0].step_ms if getattr(sel[0], "step_ms", None) else int(round(p[4] * 1000))
            if any(getattr(q, "step_ms", step_ms) != step_ms for q in sel):
                QMessageBox.warning(self, tr("采样间隔"), tr("过境不是同一次算的，先点「计算」"))
                return
            tz = self._tz_hours()
            table = core.build_table(sel, tr0.freq10 if tr0 else self.sat.freq10,
                                     step_ms / 1000.0,
                                     name=self.sat.name[:16],
                                     up10=up10, ctcss10=ctcss10,
                                     tz_hours=tz)
        except Exception as e:
            QMessageBox.critical(self, tr("表格"), f"{type(e).__name__}: {e}")
            return

        try:
            sectors = core.erase_plan(len(table))
            for a in sectors:
                core.guard(a, core.DPH_SECTOR)
            for i in range((len(table) + core.DPH_SECTOR - 1) // core.DPH_SECTOR):
                core.guard(core.TABLE_START + i * core.DPH_SECTOR, core.DPH_SECTOR)
        except Exception as e:
            QMessageBox.critical(self, tr("表格"), tr("地址自检失败，未写入：{e}").format(e=e))
            return

        warn = core.validate_warnings(table)
        heads = []
        for q in sel[:12]:
            heads.append(tr("写入：{name} · {f} MHz · {t} · {h}（10 Hz 单位）").format(
                name=str(getattr(q, 'name', 'SAT')).strip(),
                f=f"{q.freq10 * 10 / 1e6:.4f}",
                t=getattr(q, 'trans_name', '') or '—',
                h=f"{q.freq10:,}"))
        if len(sel) > 12:
            heads.append(tr("…… 另有 {n} 段，频率同上表").format(n=len(sel) - 12))
        msg = tr("擦除 {s} 扇区 / {k} KiB，写入 {n} 段 / {b} B\n卫星 {sat}    串口 {port}    时区 {tz}\n\n{heads}\n\n原有表整块替换，过程中不要断电。\n\n写入？").format(
            s=len(sectors), k=len(sectors) * 4, n=len(sel), b=f"{len(table):,}",
            sat=self.sat.name[:16], port=port, tz=tz_label(tz), heads="\n".join(heads))
        if self.chk_unlock.isChecked():
            msg += tr("\n\n已勾选「允许擦除表区」：先借擦除额度，整块清空后再写。不可恢复。")
        if warn:
            msg = tr("注意：\n· {w}\n\n{m}").format(w="\n· ".join(warn), m=msg)
        if QMessageBox.question(self, tr("写入电台 · 确认"), msg, QMessageBox.Yes | QMessageBox.No, QMessageBox.No) != QMessageBox.Yes:
            self._set_status(tr("已取消"), "info")
            return

        self.cfg["port"] = port
        self.save_cfg()
        self._set_busy(True)
        self._set_status(tr("正在连接串口…"), "info")
        threading.Thread(
            target=self._writer,
            args=(port, table, sectors, bool(self.chk_unlock.isChecked()), tz),
            daemon=True,
        ).start()

    def _on_write_progress(self, text, pct):
        self.prog.setValue(pct)
        self._set_status(f"{text} ({pct}%)", "info")

    def _on_write_done(self, text, level):
        self._set_status(text, level)

    def _on_write_finished(self):
        self._set_busy(False)
        self.prog.setValue(0)

    def _writer(self, port, table, sectors, allow_unlock=False, tz_hours=None):
        notes = {}

        def tick(text, done, total):
            pct = int(round(100 * done / max(1, total)))
            self._bridge.write_progress.emit(text, pct)

        try:
            st = radio_write(port, table, allow_unlock=allow_unlock,
                             tick=tick, notes=notes, tz_hours=tz_hours)
            self._bridge.write_done.emit(
                tr("✓ 完成 · {n} 字节 · {s} 扇区{fw}").format(
                    n=st['len'], s=st['sectors'], fw=notes.get('fw', '')),
                "ok",
            )
        except Exception as e:
            msg = str(e)
            low = msg.lower()
            if "timeout" in low or tr("超时") in msg:
                hint = tr("（请检查数据线与电台开机状态后重试）")
            elif "permission" in low or "access" in low or tr("占用") in msg:
                hint = tr("（串口可能被其他软件占用，关闭后重试）")
            elif "filenotfound" in low or "could not open" in low or tr("断开") in msg:
                hint = tr("（串口未就绪或已断开，点「端口」刷新后重试）")
            else:
                hint = ""
            log_line("FAIL", msg.replace(chr(10), " / "))
            self._bridge.write_done.emit(
                tr("✗ {msg}{hint}").format(msg=msg, hint=hint), "error")
        finally:
            self._bridge.write_finished.emit()


def main():
    import traceback

    log_line("start", tr("{app} v{v} BG0FPJ · F4HWN Fusion · 打包={frozen} · py={py} · 数据目录={dir}").format(
        app=tr(APP_NAME), v=APP_VERSION, frozen=getattr(sys, 'frozen', False),
        py=sys.version.split()[0], dir=DATA_DIR))
    if sys.platform == "win32":
        try:
            import ctypes
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID(
                "BG0FPJ.SimpleDoppler.PC")
        except Exception as e:
            log_line("warn", tr("AppUserModelID 设置失败：{e}").format(e=e))
    try:
        app = QApplication(sys.argv)
        app.setStyleSheet(DARK_QSS)
        win = Tool()
        win.show()
        sys.exit(app.exec())
    except SystemExit:
        raise
    except BaseException:
        log_line("fatal", traceback.format_exc())
        raise


if __name__ == "__main__":
    main()
