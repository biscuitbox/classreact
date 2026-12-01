"""투명 전체화면 오버레이 창. 레이어가 하나라도 활성일 때만 보이고, 포커스·클릭을 가져가지 않는다."""
from __future__ import annotations

import time

from PySide6.QtCore import QRectF, Qt, QTimer
from PySide6.QtGui import QGuiApplication, QPainter, QScreen
from PySide6.QtWidgets import QWidget

from . import win32
from .layers import Layer


class OverlayWindow(QWidget):
    def __init__(self, layers: list[Layer]) -> None:
        super().__init__(None)
        self.layers = layers
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
            | Qt.WindowType.Tool
            | Qt.WindowType.WindowTransparentForInput
            | Qt.WindowType.WindowDoesNotAcceptFocus
        )
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.setAttribute(Qt.WidgetAttribute.WA_ShowWithoutActivating)
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self.setWindowTitle("ClassReact Overlay")
        self._hwnd = int(self.winId())
        win32.make_overlay(self._hwnd)

        self._timer = QTimer(self)
        self._timer.setInterval(16)
        self._timer.setTimerType(Qt.TimerType.PreciseTimer)
        self._timer.timeout.connect(self._tick)
        self._last = time.monotonic()
        self._prev_active: list[bool] = []

    def set_screen(self, screen: QScreen | None) -> None:
        screen = screen or QGuiApplication.primaryScreen()
        self.setGeometry(screen.geometry())

    def wake(self) -> None:
        """레이어를 켠 뒤 호출 → 창 표시 + 애니메이션 시작."""
        if not self.isVisible():
            self.show()
            win32.make_overlay(self._hwnd)
        win32.bring_topmost(self._hwnd)
        if not self._timer.isActive():
            self._last = time.monotonic()
            self._timer.start()
        self.update()

    def _tick(self) -> None:
        now = time.monotonic()
        dt = min(0.1, now - self._last)
        self._last = now
        before = [layer.active for layer in self.layers]
        region: QRectF | None = QRectF()  # 빈 사각형 = 다시 그릴 것 없음, None = 전체
        for layer, was_active in zip(self.layers, before):
            if was_active and layer.tick(dt):
                r = layer.dirty_rect() if layer.active else None
                region = None if (region is None or r is None) else region.united(r)
        if not any(layer.active for layer in self.layers):
            self._timer.stop()
            self.hide()
            self._prev_active = []
            return
        now_active = [layer.active for layer in self.layers]
        if now_active != self._prev_active:
            region = None  # 레이어가 꺼지거나 켜지면(모두 닫기 등 tick 밖 포함) 남은 자국이 없게 전체
        self._prev_active = now_active
        # 전체화면 반투명 창은 다시 그린 영역만큼 Windows 로 올라가므로, 바뀐 부분만 갱신해 CPU 부담을 줄임
        if region is None:
            self.update()
        elif not region.isEmpty():
            self.update(region.toAlignedRect().adjusted(-2, -2, 2, 2))

    def paintEvent(self, event) -> None:  # noqa: N802 (Qt API)
        p = QPainter(self)
        p.setRenderHints(QPainter.RenderHint.Antialiasing
                         | QPainter.RenderHint.SmoothPixmapTransform
                         | QPainter.RenderHint.TextAntialiasing)
        rect = QRectF(self.rect())
        for layer in self.layers:
            if layer.active:
                layer.paint(p, rect)
        p.end()
