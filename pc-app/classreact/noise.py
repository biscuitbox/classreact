"""소음 신호등용 마이크 음량 측정 (노트북 기본 마이크).

0.1초마다 음량(dB)을 계산하고, 켤 때 3초 동안 잰 조용한 교실 소리를 기준(0)으로 삼아
기준보다 몇 dB 큰지로 초록/노랑/빨강을 정한다. 절대 데시벨이 아니라 상대값.
"""
from __future__ import annotations

import logging
import math
import time
from collections import deque

import numpy as np
from PySide6.QtCore import QObject, Signal
from PySide6.QtMultimedia import QAudioFormat, QAudioSource, QMediaDevices

log = logging.getLogger(__name__)

# 모드별 (노랑 시작, 빨강 시작) — 기준보다 몇 dB 큰지
MODES: dict[str, tuple[str, float, float]] = {
    "class": ("수업", 10.0, 18.0),
    "group": ("모둠", 15.0, 24.0),
    "test": ("시험", 6.0, 12.0),
}
MODE_ORDER = ["class", "group", "test"]
CALIBRATE_S = 3.0
WINDOW_S = 0.1
HISTORY_S = 60.0


class NoiseMeter(QObject):
    updated = Signal()   # 새 값(0.1초마다)
    failed = Signal(str)

    def __init__(self) -> None:
        super().__init__()
        self.source: QAudioSource | None = None
        self.io = None
        self.fmt: QAudioFormat | None = None
        self.mode = "class"
        self.running = False
        self.calibrating = False
        self.baseline = -50.0
        self.level = 0.0          # 기준보다 몇 dB 큰지 (부드럽게)
        self.state = 0            # 0 초록 1 노랑 2 빨강
        self.history: deque[float] = deque(maxlen=int(HISTORY_S / WINDOW_S))
        self._cal: list[float] = []
        self._cal_until = 0.0
        self._buf = np.zeros(0, dtype=np.float32)
        self._win = 1600

    # --- 켜기/끄기 ------------------------------------------------------------
    def start(self) -> bool:
        if self.running:
            return True
        dev = QMediaDevices.defaultAudioInput()
        if dev.isNull():
            self.failed.emit("마이크를 찾을 수 없어요")
            return False
        fmt = QAudioFormat()
        fmt.setSampleRate(16000)
        fmt.setChannelCount(1)
        fmt.setSampleFormat(QAudioFormat.SampleFormat.Int16)
        if not dev.isFormatSupported(fmt):
            fmt = dev.preferredFormat()
        self.fmt = fmt
        self._win = max(1, int(fmt.sampleRate() * WINDOW_S))
        t0 = time.perf_counter()
        self.source = QAudioSource(dev, fmt)
        self.io = self.source.start()
        log.info("마이크 열기 %.0f ms (%s, %d Hz, %d ch, %s)", (time.perf_counter() - t0) * 1000,
                 dev.description(), fmt.sampleRate(), fmt.channelCount(), fmt.sampleFormat())
        if self.io is None:
            self.failed.emit("마이크를 열 수 없어요 (Windows 설정 → 개인 정보 → 마이크 확인)")
            self.source = None
            return False
        self.io.readyRead.connect(self._read)
        self.running = True
        self.history.clear()
        self.level, self.state = 0.0, 0
        self.calibrate()
        return True

    def stop(self) -> None:
        if not self.running:
            return
        self.running = False
        self.calibrating = False
        if self.source is not None:
            self.source.stop()
            self.source.deleteLater()
        self.source = None
        self.io = None
        self._buf = np.zeros(0, dtype=np.float32)

    def calibrate(self) -> None:
        """지금부터 3초 동안의 소리를 '조용한 상태' 기준으로 삼음."""
        self.calibrating = True
        self._cal = []
        self._cal_until = time.monotonic() + CALIBRATE_S

    def next_mode(self) -> str:
        self.mode = MODE_ORDER[(MODE_ORDER.index(self.mode) + 1) % len(MODE_ORDER)] \
            if self.mode in MODE_ORDER else "class"
        return self.mode

    @property
    def mode_name(self) -> str:
        return MODES.get(self.mode, MODES["class"])[0]

    @property
    def thresholds(self) -> tuple[float, float]:
        _name, y, r = MODES.get(self.mode, MODES["class"])
        return y, r

    def calibrate_left(self) -> float:
        return max(0.0, self._cal_until - time.monotonic()) if self.calibrating else 0.0

    # --- 측정 ---------------------------------------------------------------
    def _samples(self, raw: bytes) -> np.ndarray:
        fmt = self.fmt
        sf = fmt.sampleFormat()
        if sf == QAudioFormat.SampleFormat.Int16:
            a = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
        elif sf == QAudioFormat.SampleFormat.Int32:
            a = np.frombuffer(raw, dtype=np.int32).astype(np.float32) / 2147483648.0
        elif sf == QAudioFormat.SampleFormat.Float:
            a = np.frombuffer(raw, dtype=np.float32)
        else:  # UInt8
            a = (np.frombuffer(raw, dtype=np.uint8).astype(np.float32) - 128.0) / 128.0
        ch = max(1, fmt.channelCount())
        if ch > 1:
            a = a[: len(a) // ch * ch].reshape(-1, ch).mean(axis=1)
        return a

    def _read(self) -> None:
        if self.io is None:
            return
        raw = bytes(self.io.readAll())
        if not raw:
            return
        self._buf = np.concatenate([self._buf, self._samples(raw)])
        while len(self._buf) >= self._win:
            chunk, self._buf = self._buf[: self._win], self._buf[self._win:]
            rms = float(np.sqrt(np.mean(chunk * chunk))) + 1e-7
            self._feed(20 * math.log10(rms))

    def _feed(self, db: float) -> None:
        if self.calibrating:
            self._cal.append(db)
            if time.monotonic() >= self._cal_until:
                self.calibrating = False
                if self._cal:
                    self.baseline = float(np.median(self._cal))
                log.info("소음 기준 %.1f dB (%d개 측정)", self.baseline, len(self._cal))
            self.updated.emit()
            return
        rel = max(0.0, db - self.baseline)
        # 올라갈 땐 빠르게, 내려갈 땐 천천히 (깜빡임 방지)
        k = 0.5 if rel > self.level else 0.12
        self.level += (rel - self.level) * k
        y, r = self.thresholds
        # 경계에서 깜빡이지 않게 1.5dB 히스테리시스
        if self.level >= r or (self.state == 2 and self.level >= r - 1.5):
            self.state = 2
        elif self.level >= y or (self.state >= 1 and self.level >= y - 1.5):
            self.state = 1
        else:
            self.state = 0
        self.history.append(self.level)
        self.updated.emit()
