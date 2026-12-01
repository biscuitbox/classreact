"""효과음 재생.

WAV 는 지연이 짧은 QSoundEffect 로, 그 밖의 형식(MP3 등)은 QMediaPlayer 로 재생한다.
"""
from __future__ import annotations

import logging
from pathlib import Path

from PySide6.QtCore import QUrl
from PySide6.QtMultimedia import QAudioOutput, QMediaPlayer, QSoundEffect

log = logging.getLogger(__name__)


class _StreamSound:
    """QMediaPlayer + QAudioOutput 한 쌍 (MP3 등 압축 형식용)."""

    def __init__(self, path: Path) -> None:
        self.output = QAudioOutput()
        self.player = QMediaPlayer()
        self.player.setAudioOutput(self.output)
        self.player.errorOccurred.connect(
            lambda _e, msg, p=path: log.warning("효과음 재생 실패 %s: %s", p, msg))
        self.player.setSource(QUrl.fromLocalFile(str(path)))

    def play(self, volume: float) -> None:
        self.output.setVolume(volume)
        self.player.stop()
        self.player.setPosition(0)
        self.player.play()

    def stop(self) -> None:
        self.player.stop()


class _WavSound:
    def __init__(self, path: Path) -> None:
        self.effect = QSoundEffect()
        self.effect.setSource(QUrl.fromLocalFile(str(path)))

    def play(self, volume: float) -> None:
        self.effect.setVolume(volume)
        self.effect.stop()
        self.effect.play()

    def stop(self) -> None:
        self.effect.stop()


class SoundPlayer:
    def __init__(self, enabled: bool = True, volume: float = 0.8) -> None:
        self.enabled = enabled
        self.volume = volume
        self._cache: dict[Path, _WavSound | _StreamSound] = {}

    def play(self, path: Path | None) -> None:
        if not self.enabled or path is None:
            return
        try:
            snd = self._cache.get(path)
            if snd is None:
                snd = _WavSound(path) if path.suffix.lower() == ".wav" else _StreamSound(path)
                self._cache[path] = snd
            snd.play(max(0.0, min(1.0, self.volume)))
        except Exception as e:  # noqa: BLE001 — 소리 실패로 앱이 멈추면 안 됨
            log.warning("효과음 재생 실패 %s: %s", path, e)

    def warm_up(self, path: Path | None) -> None:
        """앱 시작 때 소리 없이 한 번 틀어 오디오 장치를 열어 둠 (처음 소리 낼 때 ~1초 멈춤 방지).
        같은 형식(44.1kHz 모노 WAV)의 소리는 이후 멈추지 않는다."""
        if path is None or path.suffix.lower() != ".wav":
            return
        try:
            snd = self._cache.setdefault(path, _WavSound(path))
            snd.play(0.0)
        except Exception as e:  # noqa: BLE001
            log.warning("효과음 준비 실패 %s: %s", path, e)

    def stop(self, path: Path | None) -> None:
        snd = self._cache.get(path) if path is not None else None
        if snd is not None:
            snd.stop()

    def stop_all(self) -> None:
        for snd in self._cache.values():
            snd.stop()
