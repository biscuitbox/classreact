"""추가 수업 도구 레이어: 주목!, O/X, 스포트라이트, QR, 소음 신호등, 공부 타이머(모래시계)."""
from __future__ import annotations

import math
import time
from typing import Callable

import numpy as np
from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import (QBrush, QColor, QFontMetricsF, QImage, QPainter, QPainterPath, QPen,
                           QRadialGradient)

from .hourglass import Hourglass
from .layers import Layer, draw_bubble, draw_panel, ease_out_back, font


# ---------------------------------------------------------------------------
class AttentionLayer(Layer):
    """'주목!' 신호: 화면이 살짝 어두워지고 큰 글자 + 퍼지는 고리. 3초."""

    DURATION = 3.0

    def __init__(self) -> None:
        self.text = "주목!"
        self.sub = ""
        self.t = 0.0

    def show(self, text: str, sub: str = "") -> None:
        self.text, self.sub, self.t = text, sub, 0.0
        self.active = True

    def tick(self, dt: float) -> bool:
        self.t += dt
        if self.t > self.DURATION:
            self.active = False
        return True

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        alpha = min(1.0, self.t / 0.15, max(0.0, (self.DURATION - self.t) / 0.4))
        p.save()
        p.setOpacity(alpha)
        p.fillRect(rect, QColor(10, 12, 20, 150))
        c = rect.center()
        for k in range(3):  # 퍼지는 고리
            ph = (self.t * 0.9 + k / 3) % 1.0
            pen = QPen(QColor(255, 214, 10, int(200 * (1 - ph))))
            pen.setWidthF(H * 0.012)
            p.setPen(pen)
            p.setBrush(Qt.BrushStyle.NoBrush)
            r = H * (0.15 + ph * 0.45)
            p.drawEllipse(c, r, r)
        s = ease_out_back(self.t / 0.35) * (1 + 0.04 * math.sin(self.t * 9))
        p.translate(c)
        p.scale(s, s)
        p.setPen(QColor(255, 214, 10))
        p.setFont(font(H * 0.2))
        p.drawText(QRectF(-rect.width() / 2, -H * 0.17, rect.width(), H * 0.25), Qt.AlignmentFlag.AlignCenter,
                   self.text)
        if self.sub:
            p.setPen(QColor(255, 255, 255))
            p.setFont(font(H * 0.055))
            p.drawText(QRectF(-rect.width() / 2, H * 0.09, rect.width(), H * 0.09), Qt.AlignmentFlag.AlignCenter,
                       self.sub)
        p.restore()


# ---------------------------------------------------------------------------
class OXLayer(Layer):
    """O/X 퀴즈: 3·2·1 카운트다운 → '들어요!', 또는 큰 O(정답) / X(오답)."""

    def __init__(self) -> None:
        self.mode = "o"
        self.t = 0.0
        self.duration = 2.5
        self.on_count: Callable[[int], None] | None = None  # 3,2,1 → 0(들어요!) 때마다 (효과음)
        self._last_count = -1

    def show(self, mode: str) -> None:
        self.mode, self.t, self._last_count = mode, 0.0, -1
        self.duration = 4.6 if mode == "count" else 2.6
        self.active = True
        self._count_tick()

    def _count_tick(self) -> None:
        if self.mode != "count":
            return
        n = 3 - int(self.t) if self.t < 3 else 0
        if n != self._last_count:
            self._last_count = n
            if self.on_count:
                self.on_count(n)

    def tick(self, dt: float) -> bool:
        self.t += dt
        self._count_tick()
        if self.t > self.duration:
            self.active = False
        return True

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        c = rect.center()
        alpha = min(1.0, self.t / 0.12, max(0.0, (self.duration - self.t) / 0.35))
        p.save()
        p.setOpacity(alpha)
        if self.mode == "count":
            if self.t < 3:
                n = 3 - int(self.t)
                local = self.t - int(self.t)
                s = ease_out_back(local / 0.3) * (1.0 - 0.15 * local)
                text, color, px = str(n), QColor(255, 255, 255), H * 0.4
            else:
                local = self.t - 3
                s = ease_out_back(local / 0.3)
                text, color, px = "O / X 들어요!", QColor(255, 214, 10), H * 0.14
            r = H * 0.3
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(QColor(20, 24, 36, 210))
            if self.t < 3:
                p.drawEllipse(c, r * 1.05, r * 1.05)
            else:
                draw_panel(p, QRectF(c.x() - H * 0.62, c.y() - H * 0.15, H * 1.24, H * 0.3))
            p.translate(c)
            p.scale(s, s)
            p.setPen(color)
            p.setFont(font(px))
            p.drawText(QRectF(-rect.width() / 2, -H * 0.3, rect.width(), H * 0.6), Qt.AlignmentFlag.AlignCenter,
                       text)
        else:
            ok = self.mode == "o"
            s = ease_out_back(self.t / 0.35)
            r = H * 0.28
            p.translate(c.x(), c.y() - H * 0.04)
            p.scale(s, s)
            color = QColor(60, 200, 110) if ok else QColor(235, 70, 70)
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(QColor(20, 24, 36, 200))
            p.drawEllipse(QPointF(0, 0), r * 1.3, r * 1.3)
            pen = QPen(color)
            pen.setWidthF(H * 0.07)
            pen.setCapStyle(Qt.PenCapStyle.RoundCap)
            p.setPen(pen)
            p.setBrush(Qt.BrushStyle.NoBrush)
            if ok:
                p.drawEllipse(QPointF(0, 0), r, r)
            else:
                d = r * 0.82
                p.drawLine(QPointF(-d, -d), QPointF(d, d))
                p.drawLine(QPointF(-d, d), QPointF(d, -d))
            p.resetTransform()
            draw_bubble(p, QPointF(c.x(), c.y() - H * 0.04 + r * 1.3 * s + H * 0.02), "정답!" if ok else "땡!",
                        H * 0.06, bg=QColor(20, 24, 36, 230), fg=color, scale=s)
        p.restore()


# ---------------------------------------------------------------------------
class SpotlightLayer(Layer):
    """스포트라이트: 화면을 어둡게 하고 마우스 주변만 밝게. 0 끔 → 1 보통 → 2 크게 → 0."""

    SIZES = (0.0, 0.17, 0.28)

    def __init__(self, cursor: Callable[[], QPointF]) -> None:
        self.cursor = cursor          # 오버레이 좌표의 마우스 위치
        self.size = 0
        self.alpha = 0.0
        self.pos = QPointF(-9999, -9999)
        self.prev = QPointF(-9999, -9999)
        self.radius = 0.0
        self.H = 1080.0
        self._full = True

    def cycle(self) -> int:
        self.size = (self.size + 1) % len(self.SIZES)
        self.active = True
        self._full = True
        return self.size

    def stop(self) -> None:
        self.size = 0
        self.alpha = 0.0
        self.active = False

    def tick(self, dt: float) -> bool:
        target = 1.0 if self.size else 0.0
        self._full = False
        if self.alpha != target:
            self.alpha = min(target, self.alpha + dt / 0.25) if target > self.alpha \
                else max(target, self.alpha - dt / 0.25)
            self._full = True
        if self.size == 0 and self.alpha <= 0:
            self.active = False
            return True
        if self.size:
            want = self.SIZES[self.size]
            if abs(self.radius - want) > 1e-4:
                self.radius = want if abs(self.radius - want) < 0.005 else self.radius + (want - self.radius) * 0.3
                self._full = True
        pos = self.cursor()
        moved = (pos - self.pos).manhattanLength() > 0.5
        if moved:
            self.prev = self.pos
            self.pos = pos
        return self._full or moved

    def dirty_rect(self) -> QRectF | None:
        if self._full:
            return None
        r = self.radius * self.H * 1.25 + 4
        a = QRectF(self.pos.x() - r, self.pos.y() - r, 2 * r, 2 * r)
        b = QRectF(self.prev.x() - r, self.prev.y() - r, 2 * r, 2 * r)
        return a.united(b)

    def paint(self, p: QPainter, rect: QRectF) -> None:
        self.H = rect.height()
        r = max(1.0, self.radius * self.H)
        g = QRadialGradient(self.pos, r * 1.2)
        g.setColorAt(0.0, QColor(0, 0, 0, 0))
        g.setColorAt(0.8, QColor(0, 0, 0, 0))
        g.setColorAt(1.0, QColor(0, 0, 0, int(215 * self.alpha)))
        p.save()
        p.fillRect(rect, QBrush(g))
        pen = QPen(QColor(255, 255, 255, int(90 * self.alpha)))
        pen.setWidthF(2)
        p.setPen(pen)
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawEllipse(self.pos, r * 0.98, r * 0.98)
        p.restore()


# ---------------------------------------------------------------------------
class QRLayer(Layer):
    """클립보드의 주소를 큰 QR 코드로 (토글)."""

    def __init__(self) -> None:
        self.matrix: list[list[bool]] = []
        self.text = ""
        self.t = 0.0
        self.closing = False

    def show(self, text: str) -> bool:
        try:
            import qrcode
        except ImportError:
            return False
        qr = qrcode.QRCode(border=2, error_correction=qrcode.constants.ERROR_CORRECT_M)
        qr.add_data(text)
        qr.make(fit=True)
        self.matrix = qr.get_matrix()
        self.text = text
        self.t = 0.0
        self.closing = False
        self.active = True
        return True

    def close(self) -> None:
        if self.active and not self.closing:
            self.closing = True
            self.t = 0.0

    def tick(self, dt: float) -> bool:
        self.t += dt
        if self.closing and self.t > 0.25:
            self.active = False
            return True
        return self.t < 0.4 or self.closing

    def paint(self, p: QPainter, rect: QRectF) -> None:
        if not self.matrix:
            return
        H = rect.height()
        alpha = max(0.0, 1 - self.t / 0.25) if self.closing else min(1.0, self.t / 0.2)
        n = len(self.matrix)
        side = H * 0.62
        cell = side / n
        panel = QRectF(0, 0, side + H * 0.08, side + H * 0.16)
        panel.moveCenter(rect.center())
        p.save()
        p.setOpacity(alpha)
        draw_panel(p, panel)
        box = QRectF(panel.left() + H * 0.04, panel.top() + H * 0.04, side, side)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QColor(255, 255, 255))
        p.drawRoundedRect(box, 8, 8)
        p.setBrush(QColor(0, 0, 0))
        p.setRenderHint(QPainter.RenderHint.Antialiasing, False)
        for y, row in enumerate(self.matrix):
            for x, on in enumerate(row):
                if on:
                    p.drawRect(QRectF(box.left() + x * cell, box.top() + y * cell, cell + 0.6, cell + 0.6))
        p.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        f = font(H * 0.03, bold=False)
        p.setFont(f)
        p.setPen(QColor(230, 235, 245))
        text = QFontMetricsF(f).elidedText(self.text, Qt.TextElideMode.ElideMiddle, panel.width() - H * 0.06)
        p.drawText(QRectF(panel.left(), box.bottom() + H * 0.015, panel.width(), H * 0.07),
                   Qt.AlignmentFlag.AlignCenter, text)
        p.restore()


# ---------------------------------------------------------------------------
class NoiseLayer(Layer):
    """소음 신호등: 왼쪽 아래 작은 패널 (신호등 3칸 + 글자 + 최근 1분 그래프)."""

    COLORS = (QColor(60, 200, 110), QColor(255, 196, 40), QColor(235, 70, 70))
    TEXTS = ("좋아요", "조금만 작게", "너무 시끄러워요")

    def __init__(self, meter) -> None:
        self.meter = meter
        self.dirty = True
        self.t = 0.0
        self.closing = False
        self.alpha = 0.0
        self.rect = QRectF()
        meter.updated.connect(self._mark)

    def _mark(self) -> None:
        self.dirty = True

    def show(self) -> None:
        self.closing = False
        self.active = True
        self.dirty = True

    def close(self) -> None:
        self.closing = True

    def tick(self, dt: float) -> bool:
        self.t += dt
        target = 0.0 if self.closing else 1.0
        if self.alpha != target:
            self.alpha = min(target, self.alpha + dt / 0.25) if target > self.alpha \
                else max(target, self.alpha - dt / 0.25)
            self.dirty = True
        if self.closing and self.alpha <= 0:
            self.active = False
            return True
        if self.meter.state == 2:  # 빨강일 때 테두리 깜빡임
            self.dirty = True
        d, self.dirty = self.dirty, False
        return d

    def dirty_rect(self) -> QRectF | None:
        return self.rect.adjusted(-4, -4, 4, 4) if not self.rect.isEmpty() else None

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        m = self.meter
        w, h = H * 0.42, H * 0.2
        panel = QRectF(rect.left() + H * 0.03, rect.bottom() - H * 0.03 - h, w, h)
        self.rect = panel
        p.save()
        p.setOpacity(self.alpha)
        draw_panel(p, panel)
        state = m.state
        pad = h * 0.1
        # 신호등 3칸
        r = h * 0.13
        lx = panel.left() + pad + r
        for i in range(3):
            cy = panel.top() + pad + r + i * (2 * r + h * 0.035)
            on = (2 - i) == state and not m.calibrating
            color = QColor(self.COLORS[2 - i])
            if not on:
                color.setAlpha(45)
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(color)
            p.drawEllipse(QPointF(lx, cy), r, r)
        tx = lx + r + pad
        tw = panel.right() - pad - tx
        p.setPen(QColor(255, 255, 255))
        p.setFont(font(h * 0.15))
        if m.calibrating:
            title = f"조용히… 기준 재는 중 {math.ceil(m.calibrate_left())}"
            color = QColor(200, 210, 235)
        else:
            title = self.TEXTS[state]
            color = self.COLORS[state]
        p.setPen(color)
        p.drawText(QRectF(tx, panel.top() + pad * 0.6, tw, h * 0.24), Qt.AlignmentFlag.AlignLeft
                   | Qt.AlignmentFlag.AlignVCenter, title)
        p.setPen(QColor(170, 180, 205))
        p.setFont(font(h * 0.095, bold=False))
        p.drawText(QRectF(tx, panel.top() + pad * 0.6 + h * 0.22, tw, h * 0.14),
                   Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter, f"소음 신호등 · {m.mode_name} 모드")
        # 최근 1분 그래프
        gx, gy = tx, panel.top() + h * 0.52
        gw, gh = tw, panel.bottom() - pad - gy
        y_lvl, r_lvl = m.thresholds
        top = r_lvl * 1.5
        p.setBrush(QColor(255, 255, 255, 18))
        p.setPen(Qt.PenStyle.NoPen)
        p.drawRect(QRectF(gx, gy, gw, gh))
        for lvl, col in ((y_lvl, self.COLORS[1]), (r_lvl, self.COLORS[2])):
            c = QColor(col)
            c.setAlpha(110)
            pen = QPen(c)
            pen.setStyle(Qt.PenStyle.DashLine)
            p.setPen(pen)
            yy = gy + gh * (1 - lvl / top)
            p.drawLine(QPointF(gx, yy), QPointF(gx + gw, yy))
        hist = list(m.history)
        if len(hist) > 1:
            maxn = m.history.maxlen or len(hist)
            path = QPainterPath()
            for i, v in enumerate(hist):
                x = gx + gw * (1 - (len(hist) - 1 - i) / (maxn - 1))
                y = gy + gh * (1 - min(v, top) / top)
                path.moveTo(x, y) if i == 0 else path.lineTo(x, y)
            pen = QPen(self.COLORS[state])
            pen.setWidthF(2)
            p.setPen(pen)
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawPath(path)
        if state == 2 and not m.calibrating:
            pulse = 0.5 + 0.5 * math.sin(self.t * 10)
            pen = QPen(QColor(235, 70, 70, int(120 + 135 * pulse)))
            pen.setWidthF(4)
            p.setPen(pen)
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawRoundedRect(panel.adjusted(2, 2, -2, -2), 22, 22)
        p.restore()


# ---------------------------------------------------------------------------
class StudyLayer(Layer):
    """공부 타이머(뽀모도로) — 오른쪽에 도트 모래시계. 집중 시간 동안 모래가 떨어지고,
    다 떨어지면 모래시계가 뒤집히며 휴식, 휴식이 끝나면 다시 뒤집혀 다음 세트."""

    FLIP_S = 0.9
    SAND = {  # 단계별 모래 색 4가지 (질감)
        "focus": [(250, 196, 90), (240, 176, 70), (255, 214, 120), (226, 160, 60)],
        "break": [(110, 210, 150), (90, 190, 130), (140, 225, 170), (80, 175, 120)],
    }

    def __init__(self) -> None:
        self.glass = Hourglass()
        self.focus_s = 25 * 60
        self.break_s = 5 * 60
        self.phase = "focus"
        self.sets = 1
        self.elapsed = 0.0
        self.paused = False
        self.flip_t: float | None = None
        self.closing = False
        self.alpha = 0.0
        self.rect = QRectF()
        self.on_phase: Callable[[str], None] | None = None   # "focus" / "break" 로 바뀔 때 (효과음·알림)
        self._shown_sec = -1
        self._sub = 0.0
        self._palettes = {k: self._palette(v) for k, v in self.SAND.items()}

    @staticmethod
    def _palette(colors) -> np.ndarray:
        pal = np.zeros((5, 4), dtype=np.uint8)
        for i, (r, g, b) in enumerate(colors, 1):
            pal[i] = (r, g, b, 255)
        return pal

    # --- 조작 ---------------------------------------------------------------
    def start(self, focus_min: float, break_min: float) -> None:
        self.focus_s = max(1.0, focus_min * 60)
        self.break_s = max(1.0, break_min * 60)
        self.phase, self.sets, self.elapsed = "focus", 1, 0.0
        self.paused = False
        self.flip_t = None
        self.closing = False
        self.glass.reset()
        self.active = True

    def toggle_pause(self) -> bool:
        self.paused = not self.paused
        return self.paused

    def close(self) -> None:
        self.closing = True

    @property
    def duration(self) -> float:
        return self.focus_s if self.phase == "focus" else self.break_s

    def remaining(self) -> int:
        return max(0, math.ceil(self.duration - self.elapsed))

    # --- 진행 ---------------------------------------------------------------
    def tick(self, dt: float) -> bool:
        dirty = False
        target = 0.0 if self.closing else 1.0
        if self.alpha != target:
            self.alpha = min(target, self.alpha + dt / 0.3) if target > self.alpha \
                else max(target, self.alpha - dt / 0.3)
            dirty = True
        if self.closing and self.alpha <= 0:
            self.active = False
            return True
        if self.flip_t is not None:
            self.flip_t += dt
            if self.flip_t >= self.FLIP_S:
                self.flip_t = None
                self.glass.flip()
                self.phase = "break" if self.phase == "focus" else "focus"
                if self.phase == "focus":
                    self.sets += 1
                self.elapsed = 0.0
                if self.on_phase:
                    self.on_phase(self.phase)
            return True
        if not self.paused:
            self.elapsed += dt
        if self.elapsed >= self.duration and not self.paused:
            self.flip_t = 0.0
            return True
        # 모래는 30Hz 로 계산 (충분히 부드럽고 그리기 횟수도 절반)
        self._sub += dt
        if self._sub >= 1 / 30:
            self._sub = 0.0
            if self.glass.step(self.elapsed / self.duration):
                dirty = True
        sec = self.remaining()
        if sec != self._shown_sec:
            self._shown_sec = sec
            dirty = True
        return dirty

    def dirty_rect(self) -> QRectF | None:
        return self.rect.adjusted(-6, -6, 6, 6) if not self.rect.isEmpty() else None

    # --- 그리기 -------------------------------------------------------------
    def _glass_path(self, x0: float, y0: float, k: float) -> QPainterPath:
        g = self.glass
        left, right = [], []
        for r, hw in enumerate(g.half_width):
            if hw < 0 and r not in (0, g.h - 1):
                continue
            hw = max(hw, 0) if 0 < r < g.h - 1 else g.half_width[1 if r == 0 else g.h - 2]
            if r == g.neck:
                hw = 0
            left.append(QPointF(x0 + (g.cx - hw) * k, y0 + (r + 0.5) * k))
            right.append(QPointF(x0 + (g.cx + hw + 1) * k, y0 + (r + 0.5) * k))
        path = QPainterPath()
        pts = left + right[::-1]
        path.moveTo(pts[0])
        for pt in pts[1:]:
            path.lineTo(pt)
        path.closeSubpath()
        return path

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        g = self.glass
        k = max(3, int(H * 0.0058))  # 모래알 한 칸 크기(px) — 1080p 에서 6px → 교실 뒤에서도 보이게
        gw, gh = g.w * k, g.h * k
        pad = H * 0.025
        text_h = gw * 0.42
        panel = QRectF(0, 0, gw + pad * 2, gh + pad * 2 + text_h)
        panel.moveTopRight(QPointF(rect.right() - H * 0.03, rect.center().y() - panel.height() / 2))
        self.rect = panel
        p.save()
        p.setOpacity(self.alpha)
        draw_panel(p, panel)
        x0, y0 = panel.left() + pad, panel.top() + pad
        center = QPointF(x0 + gw / 2, y0 + gh / 2)
        p.save()
        if self.flip_t is not None:  # 뒤집기 애니메이션
            ang = 180 * (0.5 - 0.5 * math.cos(math.pi * min(1.0, self.flip_t / self.FLIP_S)))
            p.translate(center)
            p.rotate(ang)
            p.translate(-center)
        glass = self._glass_path(x0, y0, k)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QColor(255, 255, 255, 22))
        p.drawPath(glass)
        # 모래알: 칸마다 (k-1)px 점 + 1px 틈 → 도트 느낌
        rgba = g.rgba(self._palettes[self.phase])
        big = np.repeat(np.repeat(rgba, k, axis=0), k, axis=1)
        if k >= 3:
            big[k - 1::k, :, 3] = 0
            big[:, k - 1::k, 3] = 0
        big = np.ascontiguousarray(big)
        img = QImage(big.data, big.shape[1], big.shape[0], big.strides[0], QImage.Format.Format_RGBA8888)
        p.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform, False)
        p.drawImage(QPointF(x0, y0), img)
        pen = QPen(QColor(220, 230, 250, 200))
        pen.setWidthF(max(2.0, k * 0.6))
        p.setPen(pen)
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawPath(glass)
        # 위아래 나무 받침
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QColor(150, 105, 70))
        p.drawRoundedRect(QRectF(x0 - k, y0 - k * 0.5, gw + 2 * k, k * 1.6), k * 0.6, k * 0.6)
        p.drawRoundedRect(QRectF(x0 - k, y0 + gh - k * 1.1, gw + 2 * k, k * 1.6), k * 0.6, k * 0.6)
        p.restore()
        # 글자: 단계 + 남은 시간 / 세트
        r = self.remaining()
        focus = self.phase == "focus"
        label = "집중" if focus else "휴식"
        color = QColor(255, 205, 110) if focus else QColor(120, 220, 160)
        ty = y0 + gh + pad * 0.4
        p.setPen(color)
        p.setFont(font(gw * 0.155))
        state = " · 일시정지" if self.paused else ""
        p.drawText(QRectF(panel.left(), ty, panel.width(), text_h * 0.5), Qt.AlignmentFlag.AlignCenter,
                   f"{label} {r // 60:02d}:{r % 60:02d}")
        p.setPen(QColor(190, 198, 220))
        p.setFont(font(gw * 0.075, bold=False))
        p.drawText(QRectF(panel.left(), ty + text_h * 0.5, panel.width(), text_h * 0.38),
                   Qt.AlignmentFlag.AlignCenter, f"공부 타이머 {self.sets}세트{state}")
        p.restore()
