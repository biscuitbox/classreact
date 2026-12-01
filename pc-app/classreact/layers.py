"""오버레이에 그려지는 레이어들 (움짤, 색종이, 룰렛, 타이머, 점수판, 통계, 조용히, 알림).

각 레이어는 active 상태일 때만 그려지고, tick(dt) 가 True 를 돌려주면 화면을 다시 그린다.
"""
from __future__ import annotations

import logging
import math
import random
import time
from pathlib import Path
from typing import Callable

from PySide6.QtCore import QPointF, QRectF, Qt, QTimer, QUrl
from PySide6.QtGui import QColor, QFont, QFontMetricsF, QImage, QMovie, QPainter
from PySide6.QtMultimedia import QAudioOutput, QMediaPlayer, QVideoSink

FONT_FAMILY = "Malgun Gothic"
log = logging.getLogger(__name__)


def font(px: float, bold: bool = True) -> QFont:
    f = QFont(FONT_FAMILY)
    f.setPixelSize(max(1, int(px)))
    f.setBold(bold)
    return f


def ease_out_back(t: float) -> float:
    t = max(0.0, min(1.0, t))
    c1 = 1.70158
    c3 = c1 + 1
    return 1 + c3 * (t - 1) ** 3 + c1 * (t - 1) ** 2


def draw_bubble(p: QPainter, center: QPointF, text: str, px: float,
                bg: QColor = QColor(255, 255, 255, 240), fg: QColor = QColor(30, 30, 40),
                scale: float = 1.0) -> float:
    """말풍선 모양 자막. 그려진 높이를 돌려준다."""
    f = font(px)
    fm = QFontMetricsF(f)
    w = fm.horizontalAdvance(text) + px * 1.2
    h = fm.height() + px * 0.5
    p.save()
    p.translate(center)
    p.scale(scale, scale)
    rect = QRectF(-w / 2, -h / 2, w, h)
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(QColor(0, 0, 0, 80))
    p.drawRoundedRect(rect.translated(0, px * 0.12), h / 2, h / 2)
    p.setBrush(bg)
    p.drawRoundedRect(rect, h / 2, h / 2)
    p.setPen(fg)
    p.setFont(f)
    p.drawText(rect, Qt.AlignmentFlag.AlignCenter, text)
    p.restore()
    return h * scale


def draw_panel(p: QPainter, rect: QRectF, alpha: float = 1.0) -> None:
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(QColor(20, 24, 36, int(225 * alpha)))
    p.drawRoundedRect(rect, 24, 24)


class Layer:
    active = False

    def tick(self, dt: float) -> bool:
        return False

    def paint(self, p: QPainter, rect: QRectF) -> None:
        pass

    def stop(self) -> None:
        self.active = False

    def dirty_rect(self) -> QRectF | None:
        """tick() 이 True 일 때 다시 그릴 영역. None = 화면 전체."""
        return None


# ---------------------------------------------------------------------------
class ReactionLayer(Layer):
    """움짤/영상 1회 재생(또는 최소/최대 시간) 후 페이드아웃. 파일이 없으면 자막만.

    - GIF/WebP/PNG/JPG: QMovie (소리 없음, 같은 이름 wav 는 컨트롤러가 재생)
    - MP4/WebM/MOV: QMediaPlayer → 프레임을 받아 그리고, 영상 속 소리도 재생
    """

    VIDEO_EXT = {".mp4", ".webm", ".mov", ".m4v"}
    POP_S = 0.3  # 등장 애니메이션(ease_out_back 0.28s) 동안은 매 tick 다시 그림

    def __init__(self, display: dict) -> None:
        self.d = display
        self.on_done: Callable[[], None] | None = None  # 끝까지 재생되어 사라졌을 때만 호출
        self.volume = 0.8
        self.movie: QMovie | None = None
        # 영상 플레이어는 미리 만들어 재사용 (반응마다 새로 만들면 수백 ms 지연).
        # 실측(2026-11-30): QMediaPlayer 에 QAudioOutput 을 붙이면 setSource/stop 때 오디오 정리를 기다리느라
        # GUI 가 0.3~2.7초씩 멈춤(작업 스레드로 옮겨도 동일, FFmpeg/Windows 백엔드 모두).
        # → 영상은 소리 없는 플레이어 2개를 번갈아 쓰고, 소리는 같은 이름의 .wav 를 QSoundEffect 로
        #   (on_sound) 첫 프레임에 맞춰 재생. .wav 가 없는 영상만 소리 있는 플레이어(2번)로 재생(느림).
        #   끝낼 때는 pause() 만(즉시) 하고 STOP_DELAY_MS 뒤 stop().
        self._players = [self._make_player(i, with_audio=i == 2) for i in range(3)]
        self._cur = 0
        self.on_sound: Callable[[Path], None] | None = None       # 짝 소리 재생 (SoundPlayer.play)
        self.on_sound_stop: Callable[[Path], None] | None = None  # 짝 소리 멈춤
        self._sound: Path | None = None          # 지금 반응의 짝 소리
        self._sound_pending = False              # 영상 첫 프레임에 틀 예정
        self._shown_at = 0.0
        self.video_mode = False  # 지금 영상을 재생 중인지
        self.new_frame = False   # 마지막 그리기 이후 새 프레임이 왔는지
        self.bounds: QRectF | None = None       # 마지막으로 그린 영역
        self.prev_bounds: QRectF | None = None  # 그 전 영역 (지울 곳)
        self.frame_img: QImage | None = None
        self.video_waiting = False
        self.video_ended = False
        self.wait_t = 0.0
        self.caption = ""
        self.force_caption = False
        self.big = False
        self.t = 0.0
        self.fade_start: float | None = None
        self.loops = 0
        self.last_frame = -1
        self.frames = 0

    STOP_DELAY_MS = 200

    def _make_player(self, i: int, with_audio: bool) -> tuple[QMediaPlayer, QAudioOutput | None, QVideoSink]:
        player, sink = QMediaPlayer(), QVideoSink()
        audio = QAudioOutput() if with_audio else None
        if audio is not None:
            player.setAudioOutput(audio)
        player.setVideoSink(sink)
        sink.videoFrameChanged.connect(lambda f, i=i: self._on_video_frame(i, f))
        player.mediaStatusChanged.connect(lambda st, i=i: self._on_media_status(i, st))
        player.errorOccurred.connect(lambda *_a, i=i: self._on_video_error(i))
        return player, audio, sink

    @property
    def player(self) -> QMediaPlayer:
        return self._players[self._cur][0]

    def _is_current(self, i: int) -> bool:
        return self.video_mode and i == self._cur

    def _park(self, i: int) -> None:
        """플레이어 i 를 즉시 멈춤(pause) → 잠시 뒤 정지. 그 사이 다시 쓰이면 건드리지 않음."""
        player, audio, _sink = self._players[i]
        if audio is not None:
            audio.setVolume(0.0)
        player.pause()

        def later() -> None:
            if not self._is_current(i):
                player.stop()

        QTimer.singleShot(self.STOP_DELAY_MS, later)

    # --- 시작 ---------------------------------------------------------------
    def show(self, media: Path | None, caption: str, big: bool = False, force_caption: bool = False,
             sound: Path | None = None) -> None:
        """sound: 이 움짤/영상과 짝인 소리. 영상이면 첫 프레임이 나올 때 틀고(영상은 소리 없이), 아니면 바로."""
        self._shown_at = time.perf_counter()
        self._release()
        self.caption = caption
        self.force_caption = force_caption
        self.big = big
        self.t = 0.0
        self.fade_start = None
        self.loops = 0
        self.last_frame = -1
        self._sound = sound
        if media is not None and media.suffix.lower() in self.VIDEO_EXT:
            self._start_video(media, with_audio=sound is None)
            self._sound_pending = sound is not None
        elif media is not None:
            m = QMovie(str(media))
            m.setCacheMode(QMovie.CacheMode.CacheAll)
            if m.isValid():
                self.frames = m.frameCount()
                m.frameChanged.connect(self._on_frame)
                m.finished.connect(self._on_finished)
                m.start()
                self.movie = m
        if not self.video_mode:  # 움짤·자막은 짝 소리를 바로
            self._play_sound()
        self.new_frame = True
        self.active = True

    def warm_up(self, path: Path) -> None:
        """앱 시작 직후 소리 없는 플레이어들을 한 번씩 열어 둠 → 수업 첫 반응도 빨리 뜸."""
        if self.video_mode:
            return
        for i, (player, audio, _sink) in enumerate(self._players):
            if audio is not None:
                continue  # 소리 있는 플레이어는 열기만 해도 GUI 가 멈출 수 있어 건너뜀
            player.setSource(QUrl.fromLocalFile(str(path)))
            player.play()
            QTimer.singleShot(600, lambda i=i: None if self._is_current(i) else self._park(i))

    def _play_sound(self) -> None:
        self._sound_pending = False
        if self._sound is not None and self.on_sound is not None:
            self.on_sound(self._sound)

    def _start_video(self, path: Path, with_audio: bool) -> None:
        # 소리 없는 0·1번을 번갈아(방금 쓰던, 멈추는 중일 수 있는 쪽 말고), 짝 .wav 가 없으면 2번
        self._cur = 2 if with_audio else (1 if self._cur == 0 else 0)
        player, audio, _sink = self._players[self._cur]
        if player.playbackState() != QMediaPlayer.PlaybackState.StoppedState:
            player.pause()  # 대기 중 정지 예약이 아직 안 돌았으면: pause 는 즉시 끝남
        if audio is not None:
            audio.setVolume(max(0.0, min(1.0, self.volume)))
        self.frame_img = None
        self.video_mode = True
        self.video_waiting = True
        self.video_ended = False
        self.wait_t = 0.0
        player.setSource(QUrl.fromLocalFile(str(path)))
        player.play()

    def _on_video_frame(self, i: int, frame) -> None:
        if not self._is_current(i):  # 멈춘 플레이어에서 늦게 도착한 프레임
            return
        img = frame.toImage()
        if img.isNull():
            return
        self.frame_img = img
        self.new_frame = True
        if self.video_waiting:  # 첫 프레임이 나오면 그때부터 등장 애니메이션
            self.video_waiting = False
            self.t = 0.0
            if self._sound_pending:
                self._play_sound()
            log.info("영상 첫 프레임 %.0f ms", (time.perf_counter() - self._shown_at) * 1000)

    def _on_media_status(self, i: int, status) -> None:
        if not self._is_current(i):
            return
        if status == QMediaPlayer.MediaStatus.EndOfMedia:
            self.video_ended = True
        elif status == QMediaPlayer.MediaStatus.InvalidMedia:
            self._on_video_error(i)

    def _on_video_error(self, i: int) -> None:
        if not self._is_current(i):
            return
        self._release()  # 재생 실패 → 자막만 보여주고 끝
        self.t = 0.0
        self.new_frame = True

    def _on_frame(self, n: int) -> None:
        if n < self.last_frame:
            self.loops += 1
        self.last_frame = n
        self.new_frame = True

    def _on_finished(self) -> None:
        self.loops = max(self.loops, 1)

    # --- 정리 ---------------------------------------------------------------
    def _release(self) -> None:
        if self.movie is not None:
            self.movie.stop()
            self.movie.deleteLater()
            self.movie = None
        if self.video_mode:
            self.video_mode = False  # 먼저 꺼야 이후 오는 신호를 무시
            self._park(self._cur)
        if self._sound is not None:
            if not self._sound_pending and self.on_sound_stop is not None:
                self.on_sound_stop(self._sound)
            self._sound = None
            self._sound_pending = False
        self.frame_img = None
        self.video_waiting = False

    def stop(self) -> None:
        self._release()
        self.active = False

    def fade_out(self) -> None:
        if self.active and self.fade_start is None:
            self.fade_start = self.t

    # --- 진행 ---------------------------------------------------------------
    def _done(self) -> bool:
        d = self.d
        extra = 1.0 if self.big else 0.0
        if self.video_mode:
            if self.video_waiting:
                return self.wait_t > 4.0  # 영상이 열리지 않으면 포기
            if self.t >= float(d.get("video_max_seconds", 15)) + extra:
                return True
            return self.video_ended and self.t >= float(d["min_seconds"])
        if self.movie is None:
            return self.t >= float(d["caption_seconds"]) + extra
        if self.frames == 1:
            return self.t >= float(d["still_seconds"]) + extra
        if self.t >= float(d["max_seconds"]) + extra:
            return True
        return self.loops >= 1 and self.t >= float(d["min_seconds"]) + extra

    def tick(self, dt: float) -> bool:
        if self.video_waiting:
            self.wait_t += dt
        else:
            self.t += dt
        if self.fade_start is None and self._done():
            self.fade_start = self.t
            audio = self._players[self._cur][1] if self.video_mode else None
            if audio is not None:  # 영상 속 소리로 재생 중이면 함께 줄이며 끝냄
                audio.setVolume(audio.volume() * 0.5)
        if self.fade_start is not None and self.t - self.fade_start >= float(self.d["fade_ms"]) / 1000:
            self.stop()
            if self.on_done:
                self.on_done()
            return True
        if self.video_waiting:
            return False
        # 등장·퇴장 애니메이션 중이거나 새 프레임이 왔을 때만 다시 그림 (영상 30fps → 60Hz 전체 그리기 방지)
        dirty = self.t < self.POP_S or self.fade_start is not None or self.new_frame
        self.new_frame = False
        return dirty

    def dirty_rect(self) -> QRectF | None:
        if self.t < self.POP_S or self.bounds is None:
            return None  # 커지는 중에는 크기가 계속 바뀌므로 전체
        r = QRectF(self.bounds)
        if self.prev_bounds is not None:
            r = r.united(self.prev_bounds)
        return r

    # --- 그리기 -------------------------------------------------------------
    def _current(self):
        """(그릴 이미지, 종류) — 아직 없으면 (None, None)."""
        if self.video_mode:
            return (self.frame_img, "image") if self.frame_img is not None else (None, None)
        if self.movie is not None:
            pix = self.movie.currentPixmap()
            return (pix, "pixmap") if not pix.isNull() else (None, None)
        return None, None

    def paint(self, p: QPainter, rect: QRectF) -> None:
        W, H = rect.width(), rect.height()
        if self.video_waiting:
            return
        alpha = min(1.0, self.t / 0.12)
        if self.fade_start is not None:
            alpha *= max(0.0, 1 - (self.t - self.fade_start) / (float(self.d["fade_ms"]) / 1000))
        pop = ease_out_back(self.t / 0.28)
        p.save()
        p.setOpacity(alpha)
        cx = rect.center().x()
        src, kind = self._current()
        has_media = self.movie is not None or self.video_mode
        show_caption = bool(self.caption) and (not has_media or self.force_caption
                                              or self.d.get("show_caption_with_gif", True))

        self.prev_bounds = self.bounds
        if not has_media:
            px = H * (0.16 if self.big else 0.11)
            bh = draw_bubble(p, QPointF(cx, rect.center().y()), self.caption, px, scale=pop)
            self.bounds = QRectF(rect.left(), rect.center().y() - bh, W, bh * 2)
            p.restore()
            return
        if src is None:
            p.restore()
            return
        cap_px = H * (0.07 if self.big else 0.055)
        box_h = H * float(self.d["big_scale"] if self.big else self.d["scale"])
        box_w = W * 0.85
        k = min(box_w / src.width(), box_h / src.height())
        dw, dh = src.width() * k, src.height() * k
        total_h = dh + (cap_px * 1.8 if show_caption else 0)
        pos = self.d.get("position", "center")
        if pos == "top":
            top = rect.top() + H * 0.05
        elif pos == "bottom":
            top = rect.bottom() - H * 0.05 - total_h
        else:
            top = rect.center().y() - total_h / 2
        cy = top + dh / 2
        p.translate(cx, cy)
        p.scale(pop, pop)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QColor(0, 0, 0, 70))
        p.drawRoundedRect(QRectF(-dw / 2 + 6, -dh / 2 + 10, dw, dh), 18, 18)
        target = QRectF(-dw / 2, -dh / 2, dw, dh)
        if kind == "image":
            p.drawImage(target, src, QRectF(src.rect()))
        else:
            p.drawPixmap(target, src, QRectF(src.rect()))
        p.resetTransform()
        if show_caption:
            draw_bubble(p, QPointF(cx, top + dh * pop + cap_px * 0.9), self.caption, cap_px, scale=pop)
        # 그림자(+6,+10)·자막·안티에일리어싱 여유를 포함한 가로 띠 (자막 폭은 영상보다 넓을 수 있음)
        m = 24
        self.bounds = QRectF(rect.left(), cy - dh * pop / 2 - m, W, total_h + (dh * pop - dh) + cap_px + 2 * m)
        p.restore()


# ---------------------------------------------------------------------------
class ConfettiLayer(Layer):
    COLORS = [QColor(c) for c in ("#ff4d4d", "#ffb703", "#ffd60a", "#06d6a0", "#118ab2",
                                  "#8338ec", "#ff70a6", "#ffffff")]

    def __init__(self) -> None:
        self.parts: list[list] = []

    def burst(self, rect: QRectF, count: int = 180) -> None:
        W, H = rect.width(), rect.height()
        for i in range(count):
            left = i % 2 == 0
            x = rect.left() + (W * 0.02 if left else W * 0.98)
            y = rect.top() + H * 0.98
            ang = math.radians(random.uniform(55, 80))
            speed = random.uniform(H * 1.1, H * 1.9)
            vx = math.cos(ang) * speed * (1 if left else -1)
            vy = -math.sin(ang) * speed
            size = random.uniform(H * 0.008, H * 0.018)
            self.parts.append([x, y, vx, vy, random.uniform(0, 360), random.uniform(-540, 540),
                               size, size * random.uniform(1.4, 2.4), random.choice(self.COLORS),
                               random.uniform(2.6, 3.8), 0.0, H])
        self.active = True

    def stop(self) -> None:
        self.parts.clear()
        self.active = False

    def tick(self, dt: float) -> bool:
        alive = []
        for pt in self.parts:
            pt[10] += dt
            if pt[10] >= pt[9]:
                continue
            g = pt[11] * 1.3
            pt[3] += g * dt
            pt[2] *= 1 - 0.9 * dt
            pt[3] = min(pt[3], pt[11] * 0.35) if pt[3] > 0 else pt[3]
            pt[0] += pt[2] * dt + math.sin(pt[10] * 6 + pt[4]) * 30 * dt
            pt[1] += pt[3] * dt
            pt[4] += pt[5] * dt
            alive.append(pt)
        self.parts = alive
        if not alive:
            self.active = False
        return True

    def paint(self, p: QPainter, rect: QRectF) -> None:
        p.setPen(Qt.PenStyle.NoPen)
        for x, y, _vx, _vy, rot, _vr, w, h, color, life, age, _H in self.parts:
            p.save()
            p.setOpacity(max(0.0, min(1.0, (life - age) / 0.7)))
            p.translate(x, y)
            p.rotate(rot)
            p.scale(1, abs(math.cos(math.radians(rot * 2))) * 0.8 + 0.2)
            p.setBrush(color)
            p.drawRect(QRectF(-w / 2, -h / 2, w, h))
            p.restore()


# ---------------------------------------------------------------------------
class RouletteLayer(Layer):
    SPIN = 2.8
    HOLD = 4.0
    FADE = 0.4

    def __init__(self) -> None:
        self.on_land: Callable[[], None] | None = None
        self.cands: list[str] = []
        self.winner = ""
        self.cur = ""
        self.t = 0.0
        self.next_switch = 0.0
        self.landed = False

    def start(self, candidates: list[str], winner: str) -> None:
        self.cands = candidates or [winner]
        self.winner = winner
        self.cur = random.choice(self.cands)
        self.t = 0.0
        self.next_switch = 0.0
        self.landed = False
        self.active = True

    def tick(self, dt: float) -> bool:
        self.t += dt
        if self.t < self.SPIN:
            if self.t >= self.next_switch:
                options = [c for c in self.cands if c != self.cur] or self.cands
                self.cur = random.choice(options)
                self.next_switch = self.t + 0.04 + (self.t / self.SPIN) ** 2.2 * 0.38
        elif not self.landed:
            self.landed = True
            self.cur = self.winner
            if self.on_land:
                self.on_land()
        if self.t > self.SPIN + self.HOLD + self.FADE:
            self.active = False
        return True

    def paint(self, p: QPainter, rect: QRectF) -> None:
        W, H = rect.width(), rect.height()
        alpha = min(1.0, self.t / 0.2)
        end = self.SPIN + self.HOLD
        if self.t > end:
            alpha *= max(0.0, 1 - (self.t - end) / self.FADE)
        p.save()
        p.setOpacity(alpha)
        panel = QRectF(0, 0, W * 0.5, H * 0.46)
        panel.moveCenter(rect.center())
        draw_panel(p, panel)
        p.setPen(QColor(200, 210, 235))
        p.setFont(font(H * 0.045))
        p.drawText(QRectF(panel.left(), panel.top() + H * 0.03, panel.width(), H * 0.07),
                   Qt.AlignmentFlag.AlignCenter, "오늘의 발표자는?")
        name_rect = QRectF(panel.left(), panel.top() + H * 0.1, panel.width(), panel.height() - H * 0.12)
        scale = 1.0
        color = QColor(255, 255, 255)
        if self.landed:
            scale = ease_out_back((self.t - self.SPIN) / 0.35)
            color = QColor(255, 214, 10)
        p.translate(name_rect.center())
        p.scale(scale, scale)
        p.setPen(color)
        p.setFont(font(H * 0.15))
        p.drawText(QRectF(-name_rect.width() / 2, -name_rect.height() / 2, name_rect.width(), name_rect.height()),
                   Qt.AlignmentFlag.AlignCenter, self.cur)
        p.restore()


# ---------------------------------------------------------------------------
class TimerLayer(Layer):
    def __init__(self) -> None:
        self.on_finish: Callable[[], None] | None = None
        self.end = 0.0
        self.total = 1
        self.shown = -1
        self.t = 0.0
        self.paused_left: float | None = None  # 일시정지 중이면 남은 초

    def start(self, seconds: int) -> None:
        self.total = max(1, seconds)
        self.end = time.monotonic() + seconds
        self.shown = -1
        self.paused_left = None
        self.active = True

    def stop(self) -> None:
        self.paused_left = None
        self.active = False

    def _left(self) -> float:
        return self.paused_left if self.paused_left is not None else self.end - time.monotonic()

    def remaining(self) -> int:
        return max(0, math.ceil(self._left()))

    def add(self, seconds: int) -> bool:
        """남은 시간 ±seconds. 0초 이하가 되면 타이머를 끄고 False."""
        left = self._left() + seconds
        if left < 1:
            self.stop()
            return False
        if self.paused_left is not None:
            self.paused_left = left
        else:
            self.end = time.monotonic() + left
        self.total = max(self.total, math.ceil(left))
        self.shown = -1
        return True

    def toggle_pause(self) -> bool:
        """일시정지 ↔ 계속. 일시정지가 되면 True."""
        if self.paused_left is None:
            self.paused_left = max(0.0, self.end - time.monotonic())
        else:
            self.end = time.monotonic() + self.paused_left
            self.paused_left = None
        self.shown = -1
        return self.paused_left is not None

    def tick(self, dt: float) -> bool:
        self.t += dt
        if self.paused_left is not None:
            return int(self.t * 2) != int((self.t - dt) * 2)  # 일시정지 표시 깜빡임 (0.5초마다)
        r = self.remaining()
        if r <= 0:
            self.active = False
            if self.on_finish:
                self.on_finish()
            return True
        if r <= 10:
            return True  # 마지막 10초 깜빡임 애니메이션
        if r != self.shown:
            self.shown = r
            return True
        return False

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        r = self.remaining()
        text = f"{r // 60:02d}:{r % 60:02d}"
        f = font(H * 0.075)
        fm = QFontMetricsF(f)
        w = fm.horizontalAdvance(text) + H * 0.07
        h = H * 0.11
        box = QRectF(rect.right() - w - H * 0.03, rect.top() + H * 0.03, w, h)
        paused = self.paused_left is not None
        urgent = r <= 10 and not paused
        pulse = 0.5 + 0.5 * math.sin(self.t * 8) if urgent else 0
        bg = QColor(220, 50, 50, int(200 + 55 * pulse)) if urgent else QColor(20, 24, 36, 215)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(bg)
        p.drawRoundedRect(box, h / 2.4, h / 2.4)
        frac = r / self.total
        bar = QRectF(box.left() + h * 0.3, box.bottom() - h * 0.16, (box.width() - h * 0.6) * frac, h * 0.06)
        p.setBrush(QColor(255, 255, 255, 170))
        p.drawRoundedRect(bar, 3, 3)
        p.setPen(QColor(255, 255, 255) if not paused or int(self.t * 2) % 2 == 0 else QColor(255, 255, 255, 90))
        p.setFont(f)
        p.drawText(box.adjusted(0, -h * 0.06, 0, -h * 0.06), Qt.AlignmentFlag.AlignCenter, text)


# ---------------------------------------------------------------------------
class ScoreLayer(Layer):
    TEAM_COLORS = [QColor(c) for c in ("#e05050", "#e8922a", "#3fa85a", "#3a8ad6", "#8c55d0", "#d0559a")]

    def __init__(self, scores) -> None:
        self.scores = scores
        self.pinned = False
        self.until = 0.0
        self.hl_team = -1
        self.hl_delta = 0
        self.hl_t = 9.0
        self.alpha = 0.0

    def show(self, seconds: float, team: int = -1, delta: int = 0) -> None:
        self.until = max(self.until, time.monotonic() + seconds)
        if team >= 0:
            self.hl_team, self.hl_delta, self.hl_t = team, delta, 0.0
        self.active = True

    def toggle_pin(self) -> bool:
        self.pinned = not self.pinned
        if self.pinned:
            self.active = True
        else:
            self.until = time.monotonic() + 1.0
        return self.pinned

    def tick(self, dt: float) -> bool:
        visible = self.pinned or time.monotonic() < self.until
        target = 1.0 if visible else 0.0
        changed = False
        if self.alpha != target:
            step = dt / 0.3
            self.alpha = min(target, self.alpha + step) if target > self.alpha else max(target, self.alpha - step)
            changed = True
        if self.hl_t < 1.5:
            self.hl_t += dt
            changed = True
        if not visible and self.alpha <= 0:
            self.active = False
        return changed

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        names, values = self.scores.names, self.scores.values
        n = len(names)
        row = H * 0.065
        w = H * 0.55
        panel = QRectF(rect.left() + H * 0.03, rect.top() + H * 0.03, w, row * (n + 1.4))
        p.save()
        p.setOpacity(self.alpha)
        draw_panel(p, panel)
        p.setPen(QColor(220, 225, 240))
        p.setFont(font(row * 0.55))
        p.drawText(QRectF(panel.left(), panel.top() + row * 0.15, panel.width(), row),
                   Qt.AlignmentFlag.AlignCenter, "모둠 점수")
        top_score = max(values + [1])
        for i, (name, v) in enumerate(zip(names, values)):
            y = panel.top() + row * (1.15 + i)
            color = self.TEAM_COLORS[i % len(self.TEAM_COLORS)]
            hl = i == self.hl_team and self.hl_t < 1.5
            if hl:
                p.setPen(Qt.PenStyle.NoPen)
                p.setBrush(QColor(255, 214, 10, int(120 * (1 - self.hl_t / 1.5))))
                p.drawRoundedRect(QRectF(panel.left() + 8, y, panel.width() - 16, row * 0.92), 10, 10)
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(color)
            p.drawEllipse(QPointF(panel.left() + row * 0.6, y + row * 0.46), row * 0.2, row * 0.2)
            p.setPen(QColor(255, 255, 255))
            p.setFont(font(row * 0.48))
            p.drawText(QRectF(panel.left() + row, y, row * 2.4, row * 0.92),
                       Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft, name)
            bar_x = panel.left() + row * 3.4
            bar_w = panel.width() - row * 5.0
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(QColor(255, 255, 255, 30))
            p.drawRoundedRect(QRectF(bar_x, y + row * 0.3, bar_w, row * 0.32), 6, 6)
            p.setBrush(color)
            p.drawRoundedRect(QRectF(bar_x, y + row * 0.3, bar_w * v / top_score, row * 0.32), 6, 6)
            p.setPen(QColor(255, 255, 255))
            p.setFont(font(row * 0.52))
            p.drawText(QRectF(panel.right() - row * 1.5, y, row * 1.3, row * 0.92),
                       Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignRight, str(v))
            if hl:
                rise = self.hl_t * row * 0.8
                p.setOpacity(self.alpha * max(0.0, 1 - self.hl_t / 1.5))
                p.setPen(QColor(255, 214, 10) if self.hl_delta > 0 else QColor(255, 120, 120))
                p.setFont(font(row * 0.6))
                p.drawText(QPointF(panel.right() + 8, y + row * 0.7 - rise),
                           "+1" if self.hl_delta > 0 else "-1")
                p.setOpacity(self.alpha)
        p.restore()


# ---------------------------------------------------------------------------
class StatsLayer(Layer):
    DURATION = 8.0
    TONE_COLOR = {"positive": QColor("#3fbf6f"), "corrective": QColor("#f08a2c"), "neutral": QColor("#4a90d9")}

    def __init__(self) -> None:
        self.data: dict = {}
        self.tone_of: dict[str, str] = {}
        self.t = 0.0

    def show(self, data: dict, tone_of: dict[str, str]) -> None:
        self.data = data
        self.tone_of = tone_of
        self.t = 0.0
        self.active = True

    def tick(self, dt: float) -> bool:
        self.t += dt
        if self.t > self.DURATION:
            self.active = False
        return self.t < 0.3 or self.t > self.DURATION - 0.4

    def paint(self, p: QPainter, rect: QRectF) -> None:
        W, H = rect.width(), rect.height()
        alpha = min(1.0, self.t / 0.25, max(0.0, (self.DURATION - self.t) / 0.4))
        p.save()
        p.setOpacity(alpha)
        panel = QRectF(0, 0, max(W * 0.5, H * 0.9), H * 0.74)
        panel.moveCenter(rect.center())
        draw_panel(p, panel)
        pad = H * 0.035
        x0, y = panel.left() + pad, panel.top() + pad
        inner_w = panel.width() - pad * 2
        p.setPen(QColor(255, 255, 255))
        p.setFont(font(H * 0.045))
        date = self.data.get("date", "")[5:].replace("-", "/")
        p.drawText(QRectF(x0, y, inner_w, H * 0.06), Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter,
                   f"오늘의 반응 통계  {date}")
        y += H * 0.08
        tones = self.data.get("tones", {})
        pos, cor, neu = tones.get("positive", 0), tones.get("corrective", 0), tones.get("neutral", 0)
        total = max(1, pos + cor + neu)
        bar_h = H * 0.035
        xx = x0
        for key, n in (("positive", pos), ("neutral", neu), ("corrective", cor)):
            w = inner_w * n / total
            if w > 0:
                p.setPen(Qt.PenStyle.NoPen)
                p.setBrush(self.TONE_COLOR[key])
                p.drawRect(QRectF(xx, y, w, bar_h))
                xx += w
        y += bar_h + H * 0.012
        p.setPen(QColor(210, 215, 230))
        p.setFont(font(H * 0.03, bold=False))
        p.drawText(QRectF(x0, y, inner_w, H * 0.045), Qt.AlignmentFlag.AlignLeft,
                   f"칭찬 {pos}  ·  보통 {neu}  ·  다시 생각 {cor}  ·  모둠 점수 +{self.data.get('team_points', 0)}")
        y += H * 0.065
        counts = self.data.get("counts", [])[:9]
        if not counts:
            p.setFont(font(H * 0.04))
            p.drawText(QRectF(x0, y, inner_w, H * 0.2), Qt.AlignmentFlag.AlignCenter, "아직 기록이 없어요")
        top = max([c for _, c in counts] + [1])
        row = min(H * 0.052, (panel.bottom() - pad - y) / max(1, len(counts)))
        for label, c in counts:
            p.setPen(QColor(255, 255, 255))
            p.setFont(font(row * 0.62))
            p.drawText(QRectF(x0, y, inner_w * 0.28, row), Qt.AlignmentFlag.AlignVCenter, label)
            bx = x0 + inner_w * 0.3
            bw = inner_w * 0.6 * c / top
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.TONE_COLOR.get(self.tone_of.get(label, "neutral"), QColor("#4a90d9")))
            p.drawRoundedRect(QRectF(bx, y + row * 0.22, bw, row * 0.56), 5, 5)
            p.setPen(QColor(255, 255, 255))
            p.drawText(QRectF(bx + bw + 8, y, inner_w * 0.1, row), Qt.AlignmentFlag.AlignVCenter, str(c))
            y += row
        p.restore()


# ---------------------------------------------------------------------------
class CoverLayer(Layer):
    """'조용히!' 화면 가림 (토글)."""

    def __init__(self) -> None:
        self.on = False
        self.alpha = 0.0
        self.t = 0.0

    def toggle(self) -> bool:
        self.on = not self.on
        self.active = True
        return self.on

    def hide(self) -> None:
        if self.on:
            self.on = False

    def tick(self, dt: float) -> bool:
        self.t += dt
        target = 1.0 if self.on else 0.0
        if self.alpha < target:
            self.alpha = min(target, self.alpha + dt / 0.3)
        elif self.alpha > target:
            self.alpha = max(target, self.alpha - dt / 0.3)
        if not self.on and self.alpha <= 0:
            self.active = False
        return True

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        p.save()
        p.setOpacity(self.alpha)
        p.fillRect(rect, QColor(12, 14, 22, 238))
        breathe = 1 + 0.03 * math.sin(self.t * 2.2)
        p.translate(rect.center())
        p.scale(breathe, breathe)
        p.setPen(QColor(255, 255, 255))
        p.setFont(font(H * 0.17))
        p.drawText(QRectF(-rect.width() / 2, -H * 0.2, rect.width(), H * 0.22), Qt.AlignmentFlag.AlignCenter, "조용히!")
        p.setPen(QColor(170, 180, 205))
        p.setFont(font(H * 0.05, bold=False))
        p.drawText(QRectF(-rect.width() / 2, H * 0.05, rect.width(), H * 0.08), Qt.AlignmentFlag.AlignCenter,
                   "잠시 선생님을 봐주세요")
        p.restore()


# ---------------------------------------------------------------------------
class ToastLayer(Layer):
    """화면 아래쪽 짧은 알림 (시즌 변경, 점수 초기화 등)."""

    def __init__(self) -> None:
        self.text = ""
        self.t = 0.0
        self.duration = 2.0

    def show(self, text: str, seconds: float = 2.0) -> None:
        self.text, self.t, self.duration = text, 0.0, seconds
        self.active = True

    def tick(self, dt: float) -> bool:
        self.t += dt
        if self.t > self.duration:
            self.active = False
        return True

    def paint(self, p: QPainter, rect: QRectF) -> None:
        H = rect.height()
        alpha = min(1.0, self.t / 0.2, max(0.0, (self.duration - self.t) / 0.3))
        p.save()
        p.setOpacity(alpha)
        draw_bubble(p, QPointF(rect.center().x(), rect.bottom() - H * 0.1), self.text, H * 0.04,
                    bg=QColor(20, 24, 36, 230), fg=QColor(255, 255, 255))
        p.restore()
