"""PC 端自动定位模块：优先 Windows 原生定位服务，失败回退多源 IP 粗定位。

零第三方依赖，仅使用 Python 标准库，兼容 PyInstaller 单文件打包。
"""
from __future__ import annotations

import dataclasses
import json
import math
import subprocess
import sys
import urllib.request
from typing import Optional


@dataclasses.dataclass
class LocationResult:
    lat: float
    lon: float
    source: str          # "windows" | "ip"
    accuracy_m: Optional[float] = None
    city: str = ""


def _valid_coord(lat: object, lon: object) -> bool:
    try:
        la = float(lat)
        lo = float(lon)
    except (TypeError, ValueError):
        return False
    if math.isnan(la) or math.isnan(lo) or math.isinf(la) or math.isinf(lo):
        return False
    if not (-90.0 <= la <= 90.0 and -180.0 <= lo <= 180.0):
        return False
    if la == 0.0 and lo == 0.0:
        return False
    return True


_PS_LOCATE_SCRIPT = r"""
Add-Type -AssemblyName System.Device
$w = New-Object System.Device.Location.GeoCoordinateWatcher([System.Device.Location.GeoPositionAccuracy]::Default)
$w.Start()
$deadline = [DateTime]::UtcNow.AddMilliseconds(__WAIT_MS__)
while ($w.Status -ne 'Ready' -and $w.Permission -ne 'Denied' -and [DateTime]::UtcNow -lt $deadline) {
    Start-Sleep -Milliseconds 120
}
$c = $w.Position.Location
$w.Stop()
if ($c -and -not $c.IsUnknown) {
    $acc = if ([double]::IsNaN($c.HorizontalAccuracy)) { $null } else { [double]$c.HorizontalAccuracy }
    @{ lat = [double]$c.Latitude; lon = [double]$c.Longitude; accuracy_m = $acc } | ConvertTo-Json -Compress
}
""".strip()


def locate_windows(timeout: float = 6.0) -> Optional[LocationResult]:
    """通过 Windows .NET System.Device.Location 获取本机定位（GPS/Wi-Fi/基站）。"""
    if sys.platform != "win32":
        return None
    wait_ms = max(1000, int((timeout - 1.0) * 1000))
    script = _PS_LOCATE_SCRIPT.replace("__WAIT_MS__", str(wait_ms))
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    try:
        proc = subprocess.run(
            ["powershell", "-NoProfile", "-NonInteractive", "-Command", script],
            capture_output=True,
            text=True,
            timeout=timeout,
            creationflags=flags,
        )
    except Exception:
        return None
    if proc.returncode != 0:
        return None
    raw = (proc.stdout or "").strip()
    if not raw:
        return None
    # 取最后一行有效 JSON，过滤 PowerShell 可能的非 JSON 输出
    for line in reversed(raw.splitlines()):
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            data = json.loads(line)
        except Exception:
            continue
        lat = data.get("lat")
        lon = data.get("lon")
        if _valid_coord(lat, lon):
            acc = data.get("accuracy_m")
            try:
                acc_val = float(acc) if acc is not None else None
                if acc_val is not None and (math.isnan(acc_val) or acc_val < 0):
                    acc_val = None
            except (TypeError, ValueError):
                acc_val = None
            return LocationResult(
                lat=float(lat),
                lon=float(lon),
                source="windows",
                accuracy_m=acc_val,
            )
    return None


def _http_get_json(url: str, timeout: float) -> Optional[dict]:
    req = urllib.request.Request(
        url,
        headers={"User-Agent": "SimpleDoppler-PCTool/1.0"},
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            if getattr(resp, "status", 200) != 200:
                return None
            return json.loads(resp.read().decode("utf-8", errors="replace"))
    except Exception:
        return None


def _parse_ipwho(data: dict) -> Optional[LocationResult]:
    if data.get("success") is False:
        return None
    lat, lon = data.get("latitude"), data.get("longitude")
    if not _valid_coord(lat, lon):
        return None
    return LocationResult(
        lat=float(lat),
        lon=float(lon),
        source="ip",
        city=str(data.get("city") or ""),
    )


def _parse_ipapi(data: dict) -> Optional[LocationResult]:
    if data.get("status") != "success":
        return None
    lat, lon = data.get("lat"), data.get("lon")
    if not _valid_coord(lat, lon):
        return None
    return LocationResult(
        lat=float(lat),
        lon=float(lon),
        source="ip",
        city=str(data.get("city") or ""),
    )


def _parse_ipinfo(data: dict) -> Optional[LocationResult]:
    loc = str(data.get("loc") or "")
    if "," not in loc:
        return None
    parts = loc.split(",", 1)
    if not _valid_coord(parts[0], parts[1]):
        return None
    return LocationResult(
        lat=float(parts[0]),
        lon=float(parts[1]),
        source="ip",
        city=str(data.get("city") or ""),
    )


_IP_PROVIDERS = (
    ("https://ipwho.is/", _parse_ipwho),
    ("http://ip-api.com/json/?fields=status,lat,lon,city", _parse_ipapi),
    ("https://ipinfo.io/json", _parse_ipinfo),
)


def locate_ip(timeout: float = 4.5) -> Optional[LocationResult]:
    """多源 IP 粗定位，任一源返回合法坐标即停。"""
    for url, parser in _IP_PROVIDERS:
        data = _http_get_json(url, timeout=timeout)
        if not isinstance(data, dict):
            continue
        res = parser(data)
        if res is not None:
            return res
    return None


def locate(
    allow_ip_fallback: bool = True,
    timeout_win: float = 6.0,
    timeout_ip: float = 4.5,
) -> Optional[LocationResult]:
    """分级定位：优先 Windows 系统定位，失败按需回退 IP 定位。"""
    res = locate_windows(timeout=timeout_win)
    if res is not None:
        return res
    if allow_ip_fallback:
        return locate_ip(timeout=timeout_ip)
    return None
