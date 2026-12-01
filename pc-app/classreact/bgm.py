"""활동 배경음악 (media/_bgm/ 의 mp3·wav 를 섞어서 차례로 반복 재생).

Qt 의 QMediaPlayer+QAudioOutput 은 켜고 끌 때 GUI 를 0.3~2.7초 멈추게 하므로(2026-11-30 실측),
Windows 기본 MCI(winmm.dll)로 재생한다. MCI 는 비동기로 재생되고 볼륨 조절(0~1000)이 된다.
"""
from __future__ import annotations

import ctypes
import logging
import random
from pathlib import Path

from PySide6.QtCore import QObject, QTimer

log = logging.getLogger(__name__)

AUDIO_EXT = {".mp3", ".wav", ".m4a", ".wma"}
ALIAS = "classreact_bgm"


def _mci(cmd: str) -> str:
    buf = ctypes.create_unicode_buffer(256)
    err = ctypes.windll.winmm.mciSendStringW(cmd, buf, 255, 0)
    if err:
        ebuf = ctypes.create_unicode_buffer(256)
        ctypes.windll.winmm.mciGetErrorStringW(err, ebuf, 255)
        raise OSError(f"MCI '{cmd.split(' ')[0]}': {ebuf.value}")
    return buf.value


class BgmPlayer(QObject):
    def __init__(self, folder: Path, volume: float = 0.35) -> None:
        super().__init__()
        self.folder = folder
        self.volume = volume
        self.playing = False
        self.current: Path | None = None
        self._open = False
        self._order: list[Path] = []
        self._vol = 0.0          # 지금 볼륨 (0~1, 페이드용)
        self._target = 0.0
        self._fade_step = 0.0
        self._poll = QTimer(self)
        self._poll.setInterval(1000)
        self._poll.timeout.connect(self._check_end)
        self._fade = QTimer(self)
        self._fade.setInterval(50)
        self._fade.timeout.connect(self._fade_tick)

    def tracks(self) -> list[Path]:
        if not self.folder.exists():
            return []
        return sorted(p for p in self.folder.iterdir() if p.suffix.lower() in AUDIO_EXT)

    # --- 재생 ---------------------------------------------------------------
    def toggle(self) -> bool:
        if self.playing:
            self.fade_out()
            return False
        return self.play()

    def play(self) -> bool:
        track = self._next_track()
        if track is None:
            return False
        if not self._play_file(track):
            return False
        self.playing = True
        self._vol = 0.0
        self._set_volume(0.0)
        self._fade_to(self.volume, 1.5)
        self._poll.start()
        return True

    def _next_track(self) -> Path | None:
        if not self._order:
            self._order = self.tracks()
            random.shuffle(self._order)
            if self.current in self._order and len(self._order) > 1:  # 같은 곡 연속 금지
                self._order.remove(self.current)
                self._order.append(self.current)
        return self._order.pop(0) if self._order else None

    def _play_file(self, path: Path) -> bool:
        self._close()
        try:
            # mpegvideo(DirectShow) 장치는 wav 도 열고 볼륨(setaudio)도 됨 (waveaudio 는 볼륨 불가)
            _mci(f'open "{path}" type mpegvideo alias {ALIAS}')
            self._open = True
            _mci(f"play {ALIAS}")
        except OSError as e:
            log.warning("배경음악 재생 실패 %s: %s", path.name, e)
            self._close()
            return False
        self.current = path
        log.info("배경음악: %s", path.name)
        return True

    def _check_end(self) -> None:
        if not self.playing or not self._open:
            return
        try:
            mode = _mci(f"status {ALIAS} mode")
        except OSError:
            mode = "stopped"
        if mode == "stopped":  # 곡이 끝나면 다음 곡
            track = self._next_track()
            if track is None or not self._play_file(track):
                self.stop()
                return
            self._set_volume(self._vol)

    # --- 볼륨/페이드 ----------------------------------------------------------
    def _set_volume(self, v: float) -> None:
        if not self._open:
            return
        try:
            _mci(f"setaudio {ALIAS} volume to {int(max(0.0, min(1.0, v)) * 1000)}")
        except OSError:
            pass

    def _fade_to(self, target: float, seconds: float) -> None:
        self._target = target
        self._fade_step = abs(target - self._vol) / max(1, seconds / 0.05)
        self._fade.start()

    def _fade_tick(self) -> None:
        if self._vol < self._target:
            self._vol = min(self._target, self._vol + self._fade_step)
        else:
            self._vol = max(self._target, self._vol - self._fade_step)
        self._set_volume(self._vol)
        if self._vol == self._target:
            self._fade.stop()
            if self._target == 0.0 and not self.playing:
                self._close()

    def fade_out(self, seconds: float = 2.0) -> None:
        if not self.playing:
            return
        self.playing = False
        self._poll.stop()
        self._fade_to(0.0, seconds)

    def stop(self) -> None:
        self.playing = False
        self._poll.stop()
        self._fade.stop()
        self._close()

    def _close(self) -> None:
        if self._open:
            try:
                _mci(f"close {ALIAS}")
            except OSError:
                pass
            self._open = False
