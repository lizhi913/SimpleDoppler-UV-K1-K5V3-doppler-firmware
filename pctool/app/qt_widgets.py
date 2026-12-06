#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Custom PySide6 instrument widgets & stylesheet for Simple Doppler PC Tool."""
from __future__ import annotations

import math
from PySide6.QtCore import Qt, QPointF, QRectF, QTimer
from PySide6.QtGui import (
    QColor, QFont, QLinearGradient, QPainter, QPainterPath, QPen, QBrush,
)
from PySide6.QtWidgets import QWidget


DARK_QSS = """
* {
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 13px;
}
QMainWindow, QWidget#rootWidget {
    background-color: #0D1117;
    color: #E6EDF3;
}
QFrame#sidebar, QFrame#card, QFrame#toolbar, QFrame#bottomBar {
    background-color: #161B22;
    border: 1px solid #262E3B;
    border-radius: 10px;
}
QFrame#subCard {
    background-color: #12171F;
    border: 1px solid #222A36;
    border-radius: 8px;
}
QLabel {
    color: #E6EDF3;
    background: transparent;
}
QLabel#dimLabel {
    color: #8B949E;
    font-size: 12px;
}
QLabel#titleLabel {
    color: #F0F6FC;
    font-size: 16px;
    font-weight: 700;
}
QLabel#satNameLabel {
    color: #F8FAFC;
    font-size: 20px;
    font-weight: 700;
}
QLabel#freqBigLabel {
    color: #38BDF8;
    font-family: "Cascadia Mono", "Consolas", monospace;
    font-size: 26px;
    font-weight: 700;
}
QLabel#monoLabel {
    font-family: "Cascadia Mono", "Consolas", monospace;
    color: #C9D1D9;
    font-size: 12px;
}
QLabel#badgeOk {
    background-color: #0F2E24;
    color: #34D399;
    border: 1px solid #1E5A44;
    border-radius: 6px;
    padding: 3px 8px;
    font-size: 12px;
    font-weight: 600;
}
QLabel#badgeErr {
    background-color: #30171B;
    color: #F87171;
    border: 1px solid #6E262E;
    border-radius: 6px;
    padding: 3px 8px;
    font-size: 12px;
    font-weight: 600;
}
QLabel#badgeInfo {
    background-color: #16253A;
    color: #60A5FA;
    border: 1px solid #243F63;
    border-radius: 6px;
    padding: 2px 7px;
    font-size: 12px;
    font-weight: 600;
}
QLabel#badgeWarn {
    background-color: #332510;
    color: #FBBF24;
    border: 1px solid #634618;
    border-radius: 6px;
    padding: 2px 7px;
    font-size: 12px;
    font-weight: 600;
}
QLineEdit, QComboBox {
    background-color: #0D1117;
    color: #F0F6FC;
    border: 1px solid #30363D;
    border-radius: 6px;
    padding: 5px 8px;
    min-height: 20px;
    selection-background-color: #2563EB;
}
QLineEdit:focus, QComboBox:focus {
    border: 1px solid #38BDF8;
}
QLineEdit[bad="true"] {
    background-color: #421A20;
    border: 1px solid #EF4444;
}
QComboBox::drop-down {
    border: none;
    width: 22px;
}
QComboBox QAbstractItemView {
    background-color: #161B22;
    color: #F0F6FC;
    border: 1px solid #30363D;
    selection-background-color: #1F3A5F;
    outline: none;
}
QPushButton {
    background-color: #21262D;
    color: #E6EDF3;
    border: 1px solid #30363D;
    border-radius: 6px;
    padding: 5px 12px;
    font-weight: 500;
}
QPushButton:hover {
    background-color: #2D3540;
    border-color: #485465;
}
QPushButton:pressed {
    background-color: #1B212A;
}
QPushButton:disabled {
    background-color: #161B22;
    color: #55606E;
    border-color: #232A34;
}
QPushButton#primaryBtn {
    background-color: #2563EB;
    color: #FFFFFF;
    border: 1px solid #3B82F6;
    font-weight: 700;
    padding: 6px 16px;
}
QPushButton#primaryBtn:hover {
    background-color: #3B82F6;
}
QPushButton#primaryBtn:pressed {
    background-color: #1D4ED8;
}
QPushButton#primaryBtn:disabled {
    background-color: #1B2B47;
    color: #6B84AD;
    border-color: #233759;
}
QPushButton#accentBtn {
    background-color: #0D9488;
    color: #FFFFFF;
    border: 1px solid #14B8A6;
    font-weight: 600;
}
QPushButton#accentBtn:hover {
    background-color: #14B8A6;
}
QPushButton[active="true"] {
    background-color: #1D4ED8;
    color: #FFFFFF;
    border: 1px solid #3B82F6;
    font-weight: 600;
}
QPushButton#chipBtn {
    padding: 3px 9px;
    font-size: 12px;
    border-radius: 5px;
}
QCheckBox {
    color: #C9D1D9;
    spacing: 6px;
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border-radius: 4px;
    border: 1px solid #475569;
    background-color: #0D1117;
}
QCheckBox::indicator:checked {
    background-color: #2563EB;
    border-color: #3B82F6;
}
QTableWidget, QListWidget {
    background-color: #0D1117;
    color: #E6EDF3;
    border: 1px solid #262E3B;
    border-radius: 8px;
    gridline-color: #1D2430;
    outline: none;
    alternate-background-color: #11161E;
}
QTableWidget::item, QListWidget::item {
    padding: 4px 6px;
    border: none;
}
QTableWidget::item:selected, QListWidget::item:selected {
    background-color: #1B365D;
    color: #FFFFFF;
}
QHeaderView::section {
    background-color: #161B22;
    color: #94A3B8;
    border: none;
    border-bottom: 1px solid #262E3B;
    border-right: 1px solid #1F2733;
    padding: 6px 8px;
    font-size: 12px;
    font-weight: 600;
}
QHeaderView::section:hover {
    background-color: #1F2733;
    color: #E6EDF3;
}
QProgressBar {
    background-color: #0D1117;
    border: 1px solid #262E3B;
    border-radius: 5px;
    height: 8px;
    text-align: center;
}
QProgressBar::chunk {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #2563EB, stop:1 #38BDF8);
    border-radius: 4px;
}
QSplitter::handle {
    background-color: #0D1117;
    width: 6px;
    height: 6px;
}
QScrollBar:vertical {
    background: #0D1117;
    width: 10px;
    margin: 2px;
    border-radius: 5px;
}
QScrollBar::handle:vertical {
    background: #30363D;
    min-height: 28px;
    border-radius: 5px;
}
QScrollBar::handle:vertical:hover {
    background: #485465;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QScrollBar:horizontal {
    background: #0D1117;
    height: 10px;
    margin: 2px;
    border-radius: 5px;
}
QScrollBar::handle:horizontal {
    background: #30363D;
    min-width: 28px;
    border-radius: 5px;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}
"""


class PolarSkyWidget(QWidget):
    """Polar sky-track instrument plot (azimuth 0..360, elevation 0..90)."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setMinimumSize(176, 176)
        self._points: list[tuple[float, float]] = []  # (az_deg, el_deg)
        self._max_el = 0.0
        self._aos_az = 0.0
        self._los_az = 0.0

    def set_pass(self, p):
        pts = []
        if p is not None and getattr(p, "samples", None):
            for s in p.samples:
                el = float(s[2])
                az = float(s[5]) if len(s) > 5 else 0.0
                pts.append((az, max(0.0, min(90.0, el))))
            self._max_el = float(getattr(p, "max_el", 0.0) or 0.0)
            self._aos_az = float(getattr(p, "aos_az", 0.0) or 0.0)
            self._los_az = float(getattr(p, "los_az", 0.0) or 0.0)
        else:
            self._max_el = 0.0
        self._points = pts
        self.update()

    def paintEvent(self, _ev):
        qp = QPainter(self)
        qp.setRenderHint(QPainter.Antialiasing)
        w, h = self.width(), self.height()
        cx, cy = w * 0.5, h * 0.5
        R = max(24.0, min(w, h) * 0.5 - 20.0)

        # Background disc
        qp.setPen(QPen(QColor("#263042"), 1.2))
        qp.setBrush(QBrush(QColor("#0B1018")))
        qp.drawEllipse(QPointF(cx, cy), R, R)

        # Elevation rings (30°, 60°) + crosshair
        ring_pen = QPen(QColor("#1F2937"), 1.0, Qt.DashLine)
        qp.setPen(ring_pen)
        qp.setBrush(Qt.NoBrush)
        for el in (30.0, 60.0):
            rr = R * (1.0 - el / 90.0)
            qp.drawEllipse(QPointF(cx, cy), rr, rr)
        qp.drawLine(QPointF(cx - R, cy), QPointF(cx + R, cy))
        qp.drawLine(QPointF(cx, cy - R), QPointF(cx, cy + R))

        # Cardinal labels N/E/S/W
        f_lbl = QFont("Cascadia Mono", 8)
        f_lbl.setBold(True)
        qp.setFont(f_lbl)
        qp.setPen(QColor("#64748B"))
        qp.drawText(QRectF(cx - 10, cy - R - 16, 20, 14), Qt.AlignCenter, "N")
        qp.drawText(QRectF(cx - 10, cy + R + 2, 20, 14), Qt.AlignCenter, "S")
        qp.drawText(QRectF(cx + R + 3, cy - 7, 14, 14), Qt.AlignCenter, "E")
        qp.drawText(QRectF(cx - R - 17, cy - 7, 14, 14), Qt.AlignCenter, "W")

        if not self._points:
            qp.setPen(QColor("#475569"))
            qp.drawText(QRectF(0, cy - 8, w, 16), Qt.AlignCenter, "—")
            return

        def xy(az_deg: float, el_deg: float) -> QPointF:
            rad = math.radians(az_deg)
            rr = R * (1.0 - max(0.0, min(90.0, el_deg)) / 90.0)
            return QPointF(cx + rr * math.sin(rad), cy - rr * math.cos(rad))

        path = QPainterPath()
        best_pt = None
        best_el = -1.0
        for idx, (az, el) in enumerate(self._points):
            pt = xy(az, el)
            if idx == 0:
                path.moveTo(pt)
            else:
                path.lineTo(pt)
            if el > best_el:
                best_el = el
                best_pt = pt

        qp.setPen(QPen(QColor("#38BDF8"), 2.2))
        qp.drawPath(path)

        p_aos = xy(*self._points[0])
        p_los = xy(*self._points[-1])

        # AOS dot (emerald)
        qp.setPen(Qt.NoPen)
        qp.setBrush(QColor("#10B981"))
        qp.drawEllipse(p_aos, 4.0, 4.0)
        # LOS dot (red)
        qp.setBrush(QColor("#EF4444"))
        qp.drawEllipse(p_los, 4.0, 4.0)
        # TCA peak dot (amber)
        if best_pt is not None:
            qp.setBrush(QColor("#F59E0B"))
            qp.drawEllipse(best_pt, 4.2, 4.2)


class DopplerCurveWidget(QWidget):
    """Doppler frequency shift (Hz) & elevation profile curve for selected pass."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setMinimumSize(240, 176)
        self._samples: list[tuple[float, float, float]] = []  # (t_sec, dopp_hz, el_deg)
        self._dur = 1.0
        self._span = (0.0, 0.0)

    def set_pass(self, p):
        pts = []
        if p is not None and getattr(p, "samples", None):
            t0 = p.samples[0][0]
            for s in p.samples:
                t_val = (s[0] - t0).total_seconds() if hasattr(s[0], "timestamp") else float(s[0])
                pts.append((t_val, float(s[1]), float(s[2])))
            self._dur = max(1.0, pts[-1][0] if pts else 1.0)
            self._span = p.span
        else:
            self._dur = 1.0
            self._span = (0.0, 0.0)
        self._samples = pts
        self.update()

    def paintEvent(self, _ev):
        qp = QPainter(self)
        qp.setRenderHint(QPainter.Antialiasing)
        w, h = self.width(), self.height()
        ml, mr, mt, mb = 52.0, 14.0, 22.0, 24.0
        pw = max(20.0, w - ml - mr)
        ph = max(20.0, h - mt - mb)

        # Plot frame
        qp.setPen(QPen(QColor("#222A36"), 1.0))
        qp.setBrush(QBrush(QColor("#0B1018")))
        qp.drawRoundedRect(QRectF(ml, mt, pw, ph), 6.0, 6.0)

        f_mono = QFont("Cascadia Mono", 8)
        qp.setFont(f_mono)

        if len(self._samples) < 2:
            qp.setPen(QColor("#475569"))
            qp.drawText(QRectF(ml, mt, pw, ph), Qt.AlignCenter, "—")
            return

        lo, hi = self._span
        peak = max(abs(lo), abs(hi), 500.0)
        y_lim = math.ceil(peak / 500.0) * 500.0

        def px_x(t_s: float) -> float:
            return ml + pw * (t_s / self._dur)

        def px_y_dopp(hz: float) -> float:
            return mt + ph * (0.5 - 0.46 * (hz / y_lim))

        def px_y_el(el: float) -> float:
            return mt + ph * (1.0 - max(0.0, min(90.0, el)) / 95.0)

        # Zero line & top/bottom guides
        mid_y = mt + ph * 0.5
        qp.setPen(QPen(QColor("#263042"), 1.0, Qt.DashLine))
        qp.drawLine(QPointF(ml, mid_y), QPointF(ml + pw, mid_y))
        qp.setPen(QColor("#64748B"))
        qp.drawText(QRectF(2, mt - 4, ml - 6, 14), Qt.AlignRight | Qt.AlignVCenter, f"+{int(y_lim)}")
        qp.drawText(QRectF(2, mid_y - 7, ml - 6, 14), Qt.AlignRight | Qt.AlignVCenter, "0 Hz")
        qp.drawText(QRectF(2, mt + ph - 10, ml - 6, 14), Qt.AlignRight | Qt.AlignVCenter, f"-{int(y_lim)}")

        # Elevation shaded area
        el_path = QPainterPath()
        el_path.moveTo(px_x(self._samples[0][0]), mt + ph)
        for t_s, _hz, el in self._samples:
            el_path.lineTo(px_x(t_s), px_y_el(el))
        el_path.lineTo(px_x(self._samples[-1][0]), mt + ph)
        el_path.closeSubpath()
        grad = QLinearGradient(0, mt, 0, mt + ph)
        grad.setColorAt(0.0, QColor(245, 158, 11, 55))
        grad.setColorAt(1.0, QColor(245, 158, 11, 6))
        qp.setPen(Qt.NoPen)
        qp.setBrush(grad)
        qp.drawPath(el_path)

        # Doppler curve (cyan)
        d_path = QPainterPath()
        for idx, (t_s, hz, _el) in enumerate(self._samples):
            pt = QPointF(px_x(t_s), px_y_dopp(hz))
            if idx == 0:
                d_path.moveTo(pt)
            else:
                d_path.lineTo(pt)
        qp.setPen(QPen(QColor("#38BDF8"), 2.2))
        qp.setBrush(Qt.NoBrush)
        qp.drawPath(d_path)

        # Legend & time axis
        qp.setPen(QColor("#38BDF8"))
        qp.drawText(QRectF(ml + 4, 3, max(160.0, pw - 44.0), 16), Qt.AlignLeft | Qt.AlignVCenter,
                    f"Doppler {hi:+.0f} .. {lo:+.0f} Hz")
        qp.setPen(QColor("#F59E0B"))
        qp.drawText(QRectF(ml + pw - 42, 3, 40, 16), Qt.AlignRight | Qt.AlignVCenter, "EL°")
        qp.setPen(QColor("#64748B"))
        qp.drawText(QRectF(ml, mt + ph + 3, 60, 16), Qt.AlignLeft, "AOS 0s")
        qp.drawText(QRectF(ml + pw - 80, mt + ph + 3, 80, 16), Qt.AlignRight,
                    f"LOS {int(self._dur // 60)}:{int(self._dur % 60):02d}")


class SpinnerWidget(QWidget):
    """Lightweight animated arc spinner for background loading states."""

    def __init__(self, size: int = 16, parent=None):
        super().__init__(parent)
        self._size = max(12, int(size))
        self._angle = 0
        self._timer = QTimer(self)
        self._timer.setInterval(40)
        self._timer.timeout.connect(self._tick)
        self.setFixedSize(self._size, self._size)
        self.setVisible(False)

    def start(self):
        self.setVisible(True)
        if not self._timer.isActive():
            self._timer.start()
        self.update()

    def stop(self):
        if self._timer.isActive():
            self._timer.stop()
        self.setVisible(False)

    def is_running(self) -> bool:
        return self._timer.isActive()

    def _tick(self):
        self._angle = (self._angle + 24) % 360
        self.update()

    def paintEvent(self, _ev):
        qp = QPainter(self)
        qp.setRenderHint(QPainter.Antialiasing, True)
        pen_w = max(2.0, self._size * 0.14)
        margin = pen_w / 2.0 + 1.0
        rect = QRectF(margin, margin, self._size - 2 * margin, self._size - 2 * margin)

        # Subtle background track
        bg_pen = QPen(QColor("#30363D"), pen_w)
        bg_pen.setCapStyle(Qt.RoundCap)
        qp.setPen(bg_pen)
        qp.drawEllipse(rect)

        # Animated foreground arc (270 degrees)
        fg_pen = QPen(QColor("#58A6FF"), pen_w)
        fg_pen.setCapStyle(Qt.RoundCap)
        qp.setPen(fg_pen)
        qp.drawArc(rect, int((-self._angle) * 16), -270 * 16)
