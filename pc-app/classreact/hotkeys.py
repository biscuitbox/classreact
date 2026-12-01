"""전역 단축키: Win32 RegisterHotKey + Qt 네이티브 이벤트 필터.

관리자 권한이 필요 없고, PPT 슬라이드쇼 등 어떤 프로그램이 앞에 있어도 키를 받는다.
"""
from __future__ import annotations

import logging
from ctypes import wintypes

from PySide6.QtCore import QAbstractNativeEventFilter, QObject, Signal
from PySide6.QtWidgets import QApplication, QWidget

from . import win32
from .protocol import MOD_NOREPEAT, Binding

log = logging.getLogger(__name__)


class _Filter(QAbstractNativeEventFilter):
    def __init__(self, callback):
        super().__init__()
        self._callback = callback

    def nativeEventFilter(self, eventType, message):  # noqa: N802 (Qt API)
        et = eventType.data() if hasattr(eventType, "data") else eventType
        if et == b"windows_generic_MSG":
            msg = wintypes.MSG.from_address(int(message))
            if msg.message == win32.WM_HOTKEY:
                self._callback(int(msg.wParam))
                return True, 0
        return False, 0


class HotkeyManager(QObject):
    triggered = Signal(object)  # Binding

    def __init__(self, app: QApplication):
        super().__init__()
        self._sink = QWidget()                 # 단축키 메시지를 받을 숨은 창
        self._hwnd = int(self._sink.winId())
        self._filter = _Filter(self._on_hotkey)
        app.installNativeEventFilter(self._filter)
        self._bindings: dict[int, Binding] = {}
        self.failed: list[Binding] = []

    def register(self, bindings: list[Binding]) -> None:
        self.unregister_all()
        self.failed = []
        for i, b in enumerate(bindings, start=1):
            if win32.register_hotkey(self._hwnd, i, b.mods | MOD_NOREPEAT, b.vk):
                self._bindings[i] = b
            else:
                self.failed.append(b)
                log.warning("단축키 등록 실패 (다른 프로그램이 사용 중?): %s", b.desc)
        log.info("단축키 %d개 등록", len(self._bindings))

    def unregister_all(self) -> None:
        for i in list(self._bindings):
            win32.unregister_hotkey(self._hwnd, i)
        self._bindings.clear()

    def _on_hotkey(self, hotkey_id: int) -> None:
        b = self._bindings.get(hotkey_id)
        if b:
            self.triggered.emit(b)
