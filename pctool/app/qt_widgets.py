#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Custom PySide6 instrument widgets & stylesheet for Simple Doppler PC Tool."""
from __future__ import annotations

import math
from PySide6.QtCore import Qt, QPointF, QRect, QRectF, QSize, QTimer
from PySide6.QtGui import (
    QColor, QFont, QLinearGradient, QPainter, QPainterPath, QPen, QBrush, QPixmap,
)
from PySide6.QtWidgets import QComboBox, QLabel, QSizePolicy, QStyle, QStyledItemDelegate, QWidget


DARK_QSS = """
* {
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 13px;
}
QMainWindow, QWidget#rootWidget, QWidget#workspace {
    background-color: #0A101A;
    color: #E6EDF3;
}
QFrame#sidebar, QFrame#card, QFrame#toolbar, QFrame#bottomBar {
    background-color: #121E2C;
    border: 1px solid #263647;
    border-radius: 9px;
}
QFrame#subCard {
    background-color: #0E1926;
    border: 1px solid #25384A;
    border-radius: 8px;
}
QLabel {
    color: #E6EDF3;
    background: transparent;
}
QLabel#dimLabel {
    color: #A1B2C6;
    font-size: 12px;
}
QLabel#shortcutHint {
    color: #8FA7BD;
    font-size: 11px;
}
QLabel#sectionTitle {
    color: #ECF4FF;
    font-size: 14px;
    font-weight: 700;
}
QLabel#versionLabel {
    color: #8DA6C1;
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
    color: #58DFCC;
    font-family: "Cascadia Mono", "Consolas", monospace;
    font-size: 25px;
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
    background-color: #202C3B;
    color: #BDCDDC;
    border: 1px solid #36465A;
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
    background-color: #0B1521;
    color: #F0F6FC;
    border: 1px solid #304358;
    border-radius: 6px;
    padding: 5px 8px;
    min-height: 20px;
    selection-background-color: #206883;
}
QLineEdit:focus, QComboBox:focus {
    border: 1px solid #4BD4C4;
}
QLineEdit#satSearch {
    min-height: 24px;
    padding-left: 10px;
}
QListView#satList {
    background: #0E1926;
    border: 1px solid #25384A;
    border-radius: 6px;
    padding: 2px;
    outline: none;
}
QListView#satList:focus {
    border-color: #3A6C7C;
}
QComboBox::down-arrow {
    width: 0px;
    height: 0px;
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
    background-color: #121E2C;
    color: #F0F6FC;
    border: 1px solid #304358;
    selection-background-color: #1F3A5F;
    outline: none;
}
QPushButton {
    background-color: #1D2C3D;
    color: #E6EDF3;
    border: 1px solid #35495E;
    border-radius: 6px;
    padding: 5px 10px;
    font-weight: 500;
}
QPushButton:hover {
    background-color: #293D52;
    border-color: #56718A;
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
    background-color: #54DBCA;
    color: #082324;
    border: 1px solid #65E7D8;
    font-weight: 700;
}
QPushButton#accentBtn:hover {
    background-color: #82EDDE;
}
QPushButton[active="true"] {
    background-color: #163F46;
    color: #79E8D9;
    border: 1px solid #287B79;
    font-weight: 600;
}
QPushButton[active="true"]:hover {
    background-color: #20535A;
}
QPushButton[favourite="true"] {
    color: #FFD887;
    background-color: #342C20;
    border-color: #705633;
}
QPushButton#chipBtn {
    padding: 4px 8px;
    font-size: 12px;
    border-radius: 5px;
}
QCheckBox {
    color: #C9D1D9;
    spacing: 6px;
}
QTableWidget {
    background-color: #0E1926;
    color: #E6EDF3;
    border: 1px solid #262E3B;
    border-radius: 8px;
    gridline-color: #1D2430;
    outline: none;
    alternate-background-color: #112030;
}
QTableWidget::item {
    padding: 3px 5px;
    border: none;
}
QTableWidget::item:hover {
    background-color: #1E3448;
}
QTableWidget::item:selected {
    background-color: #1A4051;
    color: #FFFFFF;
}
QHeaderView::section {
    background-color: #1A2A3C;
    color: #ADBED1;
    border: none;
    border-bottom: 1px solid #262E3B;
    border-right: 1px solid #1F2733;
    padding: 5px 3px;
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
    background-color: #0A101A;
    width: 6px;
    height: 6px;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
    border-radius: 5px;
}
QScrollBar::handle:vertical {
    background: #38516A;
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


def satellite_icon(size, ratio):
    """Scalable satellite symbol for the toolbar and missing artwork."""
    pix = QPixmap(round(size * ratio), round(size * ratio))
    pix.setDevicePixelRatio(ratio)
    pix.fill(Qt.transparent)
    painter = QPainter(pix)
    painter.setRenderHint(QPainter.Antialiasing)
    painter.scale(size / 32, size / 32)
    painter.translate(16, 16)
    painter.rotate(-33)
    painter.setPen(QPen(QColor("#78E8DC"), 1.4, Qt.SolidLine, Qt.RoundCap))
    painter.drawLine(QPointF(-9, 0), QPointF(9, 0))
    painter.setBrush(QColor("#1C606C"))
    for x in (-14, 7):
        painter.drawRoundedRect(QRectF(x, -4, 7, 8), 1, 1)
        painter.drawLine(QPointF(x + 3.5, -3), QPointF(x + 3.5, 3))
    painter.setBrush(QColor("#78E8DC"))
    painter.drawRoundedRect(QRectF(-3, -5, 6, 10), 1, 1)
    painter.setBrush(Qt.NoBrush)
    painter.drawArc(QRectF(-6, 1, 12, 14), 225 * 16, 90 * 16)
    painter.drawArc(QRectF(-9, -2, 18, 21), 225 * 16, 90 * 16)
    painter.end()
    return pix


class ChoiceBox(QComboBox):
    """Keep the arrow visible with the dark Windows and Fusion styles."""

    def paintEvent(self, event):
        super().paintEvent(event)
        painter = QPainter(self)
        painter.setRenderHint(QPainter.Antialiasing)
        painter.setPen(QPen(QColor("#A2BCCF"), 1.6, Qt.SolidLine, Qt.RoundCap))
        x, y = self.width() - 13, self.height() / 2
        painter.drawLine(QPointF(x - 3, y - 1.5), QPointF(x, y + 1.5))
        painter.drawLine(QPointF(x, y + 1.5), QPointF(x + 3, y - 1.5))


class ElidedLabel(QLabel):
    """A single-line status or name that cannot push controls out of view."""

    def __init__(self, text=""):
        super().__init__(text)
        self.setSizePolicy(QSizePolicy.Preferred, QSizePolicy.Preferred)
        self.setTextFormat(Qt.PlainText)

    def minimumSizeHint(self):
        return QSize(0, super().minimumSizeHint().height())

    def paintEvent(self, event):
        if self.fontMetrics().horizontalAdvance(self.text()) <= self.contentsRect().width():
            super().paintEvent(event)
            return
        painter = QPainter(self)
        painter.setPen(self.palette().windowText().color())
        text = self.fontMetrics().elidedText(self.text(), Qt.ElideRight, self.contentsRect().width())
        painter.drawText(self.contentsRect(), self.alignment(), text)

    def setText(self, text):
        self.setToolTip(text)
        super().setText(text)


class SatelliteDelegate(QStyledItemDelegate):
    """Paint one full-width hit target, with the catalogue number always visible."""

    def sizeHint(self, option, index):
        return QSize(180, 48)

    def paint(self, painter, option, index):
        name, number, when, elevation = index.data(Qt.UserRole)
        selected = bool(option.state & QStyle.State_Selected)
        hovered = bool(option.state & QStyle.State_MouseOver)
        painter.save()
        r = option.rect.adjusted(0, 1, 0, -1)
        painter.setClipRect(r)
        if selected or hovered:
            painter.fillRect(r, QColor("#173E4E" if selected else "#1C2A3B"))
        if selected:
            painter.fillRect(QRect(r.x(), r.y(), 3, r.height()), QColor("#50E1CB"))

        area = r.adjusted(10, 0, -10, 0)
        top = QRect(area.x(), area.y() + 3, area.width(), 21)
        bottom = QRect(area.x(), area.y() + 23, area.width(), 18)
        left, right = Qt.AlignVCenter | Qt.AlignLeft, Qt.AlignVCenter | Qt.AlignRight
        font = option.font
        font.setPixelSize(13)
        font.setWeight(QFont.DemiBold)
        painter.setFont(font)
        if name.startswith("★"):
            painter.setPen(QColor("#F9C66B"))
            painter.drawText(top, left, "★")
            top.adjust(17, 0, 0, 0)
            name = name[1:]
        painter.setPen(QColor("#F1F8FA" if selected else "#DEE6F0"))
        painter.drawText(top, left, painter.fontMetrics().elidedText(name, Qt.ElideRight, top.width() - 54))
        painter.setPen(QColor("#D5E7F4" if elevation is not None else "#8599AC"))
        painter.drawText(top, right, when)
        font.setPixelSize(11)
        font.setWeight(QFont.Normal)
        painter.setFont(font)
        painter.setPen(QColor("#A6CAD7" if selected else "#91A4BA"))
        painter.drawText(bottom, left, f"NORAD  {number}")
        if elevation is not None:
            color = "#F9C66B" if elevation >= 60 else "#54D6C7" if elevation >= 10 else "#98A6B6"
            painter.setPen(QColor(color))
            painter.drawText(bottom, right, f"{elevation:.0f}°")
        painter.restore()


class PassCheckDelegate(QStyledItemDelegate):
    """Keep the whole first column clickable, with a centered checkbox."""

    def paint(self, painter, option, index):
        super().paint(painter, option, index)
        painter.save()
        painter.setRenderHint(QPainter.Antialiasing)
        painter.translate(option.rect.center())
        checked = index.data(Qt.UserRole)
        painter.setPen(QPen(QColor("#59DECB" if checked else "#8297AE"), 1.2))
        painter.setBrush(QColor("#59DECB" if checked else "#0D1826"))
        painter.drawRoundedRect(QRectF(-6, -6, 13, 13), 3, 3)
        if checked:
            painter.setPen(QPen(QColor("#073432"), 1.7, Qt.SolidLine, Qt.RoundCap))
            painter.drawLine(QPointF(-3, 0), QPointF(-0.5, 3))
            painter.drawLine(QPointF(-0.5, 3), QPointF(4, -3))
        painter.restore()


class PolarSkyWidget(QWidget):
    """Polar sky-track instrument plot (azimuth 0..360, elevation 0..90)."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setMinimumSize(126, 118)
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
        qp.setPen(QColor("#97AFC6"))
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
        self.setMinimumSize(228, 118)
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
        qp.setPen(QColor("#97AFC6"))
        qp.drawText(QRectF(2, mt - 4, ml - 6, 14), Qt.AlignRight | Qt.AlignVCenter, f"+{int(y_lim)}")
        qp.drawText(QRectF(2, mid_y - 7, ml - 6, 14), Qt.AlignRight | Qt.AlignVCenter, "0 Hz")
        qp.drawText(QRectF(2, mt + ph - 10, ml - 6, 14), Qt.AlignRight | Qt.AlignVCenter, f"-{int(y_lim)}")

        # Elevation shaded area
        el_path = QPainterPath()
        el_path.moveTo(px_x(0), px_y_el(self._samples[0][2]))
        for t_s, _hz, el in self._samples[1:]:
            el_path.lineTo(px_x(t_s), px_y_el(el))
        qp.setBrush(Qt.NoBrush)
        qp.setPen(QPen(QColor("#DBA94E"), 1.3))
        qp.drawPath(el_path)
        el_path.lineTo(px_x(self._samples[-1][0]), mt + ph)
        el_path.lineTo(px_x(0), mt + ph)
        el_path.closeSubpath()
        grad = QLinearGradient(0, mt, 0, mt + ph)
        grad.setColorAt(0.0, QColor(245, 158, 11, 55))
        grad.setColorAt(1.0, QColor(245, 158, 11, 20))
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
        label = f"{hi:+.0f} … {lo:+.0f} Hz"
        if qp.fontMetrics().horizontalAdvance("Doppler " + label) < pw - 44:
            label = "Doppler " + label
        qp.drawText(QRectF(ml + 4, 3, pw - 34, 16), Qt.AlignLeft | Qt.AlignVCenter, label)
        qp.setPen(QColor("#F59E0B"))
        qp.drawText(QRectF(ml + pw - 42, 3, 40, 16), Qt.AlignRight | Qt.AlignVCenter, "EL°")
        qp.setPen(QColor("#97AFC6"))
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
