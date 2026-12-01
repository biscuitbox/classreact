"""ClassReact 메인: 단축키 → 동작 연결, 트레이 메뉴."""
from __future__ import annotations

import logging
import os
import random
import sys
import time
from functools import partial

from PySide6.QtCore import QObject, QPointF, QRectF, Qt, QTimer
from PySide6.QtGui import QAction, QActionGroup, QColor, QCursor, QFont, QGuiApplication, QIcon, QPainter, QPixmap
from PySide6.QtWidgets import QApplication, QMenu, QMessageBox, QSystemTrayIcon

from . import __version__, config, paths, win32
from .bgm import BgmPlayer
from .extra_layers import AttentionLayer, NoiseLayer, OXLayer, QRLayer, SpotlightLayer, StudyLayer
from .hotkeys import HotkeyManager
from .layers import (ConfettiLayer, CoverLayer, ReactionLayer, RouletteLayer, ScoreLayer, StatsLayer,
                     TimerLayer, ToastLayer)
from .media import MediaLibrary
from .noise import MODE_ORDER, MODES, NoiseMeter
from .overlay import OverlayWindow
from .protocol import Binding, remote_bindings, test_bindings
from .sound import SoundPlayer
from .store import RouletteBag, Scores, StatsLog

log = logging.getLogger("classreact")


def make_icon() -> QIcon:
    pix = QPixmap(64, 64)
    pix.fill(Qt.GlobalColor.transparent)
    p = QPainter(pix)
    p.setRenderHint(QPainter.RenderHint.Antialiasing)
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(QColor("#ffb703"))
    p.drawEllipse(2, 2, 60, 60)
    p.setPen(QColor("#1d1f2b"))
    f = QFont("Malgun Gothic")
    f.setPixelSize(38)
    f.setBold(True)
    p.setFont(f)
    p.drawText(QRectF(0, 0, 64, 62), Qt.AlignmentFlag.AlignCenter, "!")
    p.end()
    return QIcon(pix)


class Controller(QObject):
    def __init__(self, app: QApplication) -> None:
        super().__init__()
        self.app = app
        self.cfg = config.load(paths.CONFIG)
        self.media = MediaLibrary(paths.resolve(self.cfg.media["folder"]), str(self.cfg.media["season"]))
        self.media.ensure_folders([r.id for r in self.cfg.reactions] + ["combo"])
        self.sound = SoundPlayer(bool(self.cfg.sound["enabled"]), float(self.cfg.sound["volume"]))
        self.scores = Scores(paths.DATA / "scores.json", self.cfg.teams)
        self.stats = StatsLog(paths.DATA / "stats.csv", self.cfg.stats_enabled)
        self.roulette_bag = self._make_roulette_bag()

        # 레이어 (아래 → 위 순서로 그려짐)
        self.cover = CoverLayer()
        self.reaction = ReactionLayer(self.cfg.display)
        self.roulette = RouletteLayer()
        self.stats_layer = StatsLayer()
        self.score_layer = ScoreLayer(self.scores)
        self.timer = TimerLayer()
        self.toast = ToastLayer()
        self.confetti = ConfettiLayer()
        self.roulette.on_land = self._on_roulette_land
        self.reaction.on_done = self._preview_next
        self.reaction.on_sound = self.sound.play
        self.reaction.on_sound_stop = self.sound.stop
        self.reaction.volume = self._video_volume()
        self._preview: list[tuple[str, int, int, object]] | None = None
        self._preview_i = 0
        self.timer.on_finish = self._on_timer_finish
        # 추가 도구 (2026-12-01)
        self.spotlight = SpotlightLayer(self._cursor_pos)
        self.qr = QRLayer()
        self.ox = OXLayer()
        self.ox.on_count = self._on_ox_count
        self.attention = AttentionLayer()
        self.noise = NoiseMeter()
        self.noise.mode = str(self.cfg.noise.get("mode", "class"))
        self.noise.updated.connect(self._on_noise)
        self.noise.failed.connect(self._on_noise_failed)
        self.noise_layer = NoiseLayer(self.noise)
        self._red_since: float | None = None
        self._alarm_rest_until = 0.0
        self.study = StudyLayer()
        self.study.on_phase = self._on_study_phase
        self.bgm = BgmPlayer(paths.resolve(self.cfg.bgm.get("folder", "media/_bgm")),
                             float(self.cfg.bgm.get("volume", 0.35)))
        # 그리는 순서(아래 → 위): 스포트라이트는 맨 아래(반응은 그 위에 밝게), "조용히" 가림막은 반응·점수판·통계 위,
        # 소음 신호등·공부 타이머·타이머·알림은 가림막 위
        self.overlay = OverlayWindow([self.spotlight, self.reaction, self.roulette, self.score_layer,
                                      self.stats_layer, self.qr, self.cover, self.ox, self.attention,
                                      self.noise_layer, self.study, self.timer, self.toast, self.confetti])
        self._apply_monitor()

        self.hotkeys = HotkeyManager(app)
        self.hotkeys.triggered.connect(self.on_binding)
        self._register_hotkeys()

        self.tray = QSystemTrayIcon(make_icon(), app)
        self.tray.setToolTip(f"ClassReact {__version__} — 수업 리액션 움짤")
        self._build_menu()
        self.tray.show()
        # 프로젝터를 나중에 꽂거나 빼도 저장된 모니터로 다시 맞춤
        app.screenAdded.connect(self._on_screens_changed)
        app.screenRemoved.connect(self._on_screens_changed)
        if self.hotkeys.failed:
            self.tray.showMessage("ClassReact", f"단축키 {len(self.hotkeys.failed)}개 등록 실패 — 로그 확인",
                                  QSystemTrayIcon.MessageIcon.Warning)
        QTimer.singleShot(800, self._warm_up_video)

    def _warm_up_video(self) -> None:
        """첫 반응 지연 줄이기: 오디오 장치와 영상 디코더를 미리 열어 둠."""
        self.sound.warm_up(self.media.system_sound("point"))
        root = self.media.root
        clip = next((p for ext in ReactionLayer.VIDEO_EXT for p in root.rglob(f"*{ext}")), None) \
            if root.exists() else None
        if clip is not None:
            self.reaction.warm_up(clip)

    # --- 설정 ---------------------------------------------------------------
    def _make_roulette_bag(self) -> RouletteBag:
        r = self.cfg.roulette
        return RouletteBag(paths.resolve(r.get("names_file", "data/students.txt")),
                           int(r.get("class_size", 25)), bool(r.get("no_repeat", True)))

    def _register_hotkeys(self) -> None:
        bindings = remote_bindings(len(self.cfg.reactions), len(self.cfg.teams))
        if self.cfg.test_hotkeys:
            bindings += test_bindings(len(self.cfg.reactions))
        self.hotkeys.register(bindings)

    def _apply_monitor(self) -> None:
        mon = self.cfg.display.get("monitor", "auto")
        screens = QGuiApplication.screens()
        screen = QGuiApplication.primaryScreen()
        if isinstance(mon, int) and 0 <= mon < len(screens):
            screen = screens[mon]
        self.overlay.set_screen(screen)

    def reload(self) -> None:
        self.dismiss()
        self.cfg = config.load(paths.CONFIG)
        self.media.root = paths.resolve(self.cfg.media["folder"])
        self.media.season = str(self.cfg.media["season"])
        self.media.ensure_folders([r.id for r in self.cfg.reactions] + ["combo"])
        self.sound.enabled = bool(self.cfg.sound["enabled"])
        self.sound.volume = float(self.cfg.sound["volume"])
        self.reaction.d = self.cfg.display
        self.reaction.volume = self._video_volume()
        self.scores.names = self.cfg.teams
        self.scores.load()
        self.stats.enabled = self.cfg.stats_enabled
        self.roulette_bag = self._make_roulette_bag()
        self.noise.mode = str(self.cfg.noise.get("mode", self.noise.mode))
        self.bgm.folder = paths.resolve(self.cfg.bgm.get("folder", "media/_bgm"))
        self.bgm.volume = float(self.cfg.bgm.get("volume", 0.35))
        self._apply_monitor()
        self._register_hotkeys()
        self._build_menu()
        self.toast.show("설정을 다시 읽었어요")
        self.overlay.wake()

    def _video_volume(self) -> float:
        return float(self.cfg.sound["volume"]) if self.cfg.sound["enabled"] else 0.0

    # --- 동작 연결 ------------------------------------------------------------
    def on_binding(self, b: Binding) -> None:
        log.info("키 %s → %s %s", b.desc, b.action, b.arg)
        a = b.action
        if a == "reaction":
            self.show_reaction(b.arg, big=False)
        elif a == "reaction_big":
            self.show_reaction(b.arg, big=True)
        elif a == "combo":
            self.show_combo()
        elif a == "roulette":
            self.start_roulette()
        elif a == "timer1":
            self.start_timer(self.cfg.timer_presets[0])
        elif a == "timer2":
            self.start_timer(self.cfg.timer_presets[1])
        elif a == "timer_off":
            self.stop_timer()
        elif a == "quiet":
            self.toggle_quiet()
        elif a == "dismiss":
            self.dismiss()
        elif a == "scoreboard":
            self.toggle_scoreboard()
        elif a == "score_reset":
            self.reset_scores()
        elif a == "stats":
            self.show_stats()
        elif a == "season":
            self.next_season()
        elif a == "team":
            self.team_point(b.arg // 2, -1 if b.arg % 2 else +1)
        elif a == "preview":
            self.start_preview()
        elif a == "caption_toggle":
            self.toggle_caption()
        elif a == "attention":
            self.show_attention()
        elif a in ("ox_count", "ox_o", "ox_x"):
            self.show_ox(a[3:])
        elif a == "spotlight":
            self.cycle_spotlight()
        elif a == "qr":
            self.toggle_qr()
        elif a == "bgm":
            self.toggle_bgm()
        elif a == "noise":
            self.toggle_noise()
        elif a == "noise_mode":
            self.next_noise_mode()
        elif a == "timer3":
            self.start_timer(self.cfg.timer_presets[2])
        elif a == "timer4":
            self.start_timer(self.cfg.timer_presets[3])
        elif a == "timer_plus":
            self.adjust_timer(+60)
        elif a == "timer_minus":
            self.adjust_timer(-60)
        elif a == "timer_pause":
            self.pause_timer()
        elif a == "study":
            self.study_start_or_pause()
        elif a == "study_stop":
            self.stop_study()

    # --- 움짤 미리보기 (폴더 순서대로 전부 한 번씩) -------------------------------
    def start_preview(self, category: str | None = None) -> None:
        cats = [(r.id, r.label) for r in self.cfg.reactions if r.type != "caption"] + [("combo", "대박")]
        if category:
            cats = [c for c in cats if c[0] == category]
        items = []
        for cid, label in cats:
            files = self.media.images(cid)
            items += [(label, n, len(files), f) for n, f in enumerate(files, 1)]
        if not items:
            self.toast.show("미리볼 움짤이 없어요")
            self.overlay.wake()
            return
        self.dismiss()
        self._preview, self._preview_i = items, 0
        self.toast.show(f"움짤 미리보기 {len(items)}개 — 멈추려면 모두 닫기(Ctrl+Alt+0)", 3.0)
        self._preview_next()

    def _preview_next(self) -> None:
        if self._preview is None:
            return
        if self._preview_i >= len(self._preview):
            self._preview = None
            self.toast.show("미리보기 끝")
            self.overlay.wake()
            return
        label, n, total, path = self._preview[self._preview_i]
        self._preview_i += 1
        self.reaction.show(path, f"{label} {n}/{total} · {path.stem[:24]}", force_caption=True,
                           sound=self.media.paired_sound(path) if path.suffix.lower() in ReactionLayer.VIDEO_EXT
                           else None)
        self.overlay.wake()

    def _show_media(self, category: str, image, caption: str, big: bool) -> bool:
        """움짤/영상 표시 + 소리. 같은 이름의 짝 소리는 레이어가 맞춰 틀고(영상은 첫 프레임에), 짝 없는 소리는 바로.
        소리를 하나라도 틀었으면 True."""
        snd = self.media.sound_for(category, image)
        paired = snd is not None and image is not None and snd.stem == image.stem
        self.reaction.show(image, caption, big=big, sound=snd if paired else None)
        if not paired:
            self.sound.play(snd)
        return snd is not None

    def show_reaction(self, index: int, big: bool = False) -> None:
        self._preview = None
        if not 0 <= index < len(self.cfg.reactions):
            return
        r = self.cfg.reactions[index]
        image = None if r.type == "caption" else self.media.pick_image(r.id)
        caption = r.caption or (r.label if image is None else "")
        self._show_media(r.id, image, caption, big)
        if big:
            self.confetti.burst(QRectF(self.overlay.rect()))
            self.sound.play(self.media.system_sound("confetti"))
        self.stats.log("reaction_big" if big else "reaction", r.id, r.label, r.tone, self.media.season)
        self.overlay.wake()

    def show_combo(self) -> None:
        self._preview = None
        image = self.media.pick_image("combo")
        cat = "combo"
        if image is None:
            positives = [r for r in self.cfg.reactions if r.tone == "positive" and r.type != "caption"
                         and self.media.has_images(r.id)]
            if positives:
                cat = random.choice(positives).id
                image = self.media.pick_image(cat)
        caption = str(self.cfg.combo.get("caption", "대박!!"))
        self.confetti.burst(QRectF(self.overlay.rect()), count=260)
        if not self._show_media(cat, image, caption, big=True) or cat != "combo":
            self.sound.play(self.media.system_sound("combo") or self.media.system_sound("confetti"))
        self.stats.log("combo", "combo", "대박", "positive", self.media.season)
        self.overlay.wake()

    def start_roulette(self) -> None:
        self._preview = None
        cands, winner = self.roulette_bag.draw()
        self.reaction.stop()
        self.stats_layer.stop()
        self.roulette.start(cands, winner)
        self.sound.play(self.media.system_sound("roulette"))
        self.overlay.wake()

    def _on_roulette_land(self) -> None:
        self.sound.play(self.media.system_sound("roulette_done"))
        self.confetti.burst(QRectF(self.overlay.rect()), count=90)

    def start_timer(self, seconds: int) -> None:
        self.timer.start(seconds)
        self.toast.show(f"{seconds // 60}분 {seconds % 60}초 타이머 시작" if seconds % 60 else f"{seconds // 60}분 타이머 시작")
        self.overlay.wake()

    def stop_timer(self) -> None:
        if self.timer.active:
            self.timer.stop()
            self.toast.show("타이머를 껐어요")
            self.overlay.wake()

    def adjust_timer(self, seconds: int) -> None:
        """남은 시간 ±1분. 타이머가 없을 때 +1분이면 1분 타이머 시작."""
        if not self.timer.active:
            if seconds > 0:
                self.start_timer(seconds)
            return
        if self.timer.add(seconds):
            r = self.timer.remaining()
            self.toast.show(f"{'+' if seconds > 0 else '-'}{abs(seconds) // 60}분 → 남은 시간 {r // 60}:{r % 60:02d}")
        else:
            self.toast.show("타이머를 껐어요")
        self.overlay.wake()

    def pause_timer(self) -> None:
        if not self.timer.active:
            return
        self.toast.show("타이머 일시정지" if self.timer.toggle_pause() else "타이머 계속")
        self.overlay.wake()

    def _on_timer_finish(self) -> None:
        if self.bgm.playing and self.cfg.bgm.get("fade_on_timer_end", True):
            self.bgm.fade_out(3.0)
        self._preview = None
        self.reaction.show(None, str(self.cfg.timer.get("end_caption", "시간 끝!")), big=True)
        snd = self.media.system_sound("timer_end")
        if snd:
            self.sound.play(snd)
        else:
            QApplication.beep()

    def toggle_caption(self, on: bool | None = None) -> None:
        """움짤/영상 아래 자막 켜기·끄기 (config.yaml 에 저장). 자막형 반응은 항상 자막 표시."""
        if on is None:
            on = not bool(self.cfg.display.get("show_caption_with_gif", True))
        self.cfg.display["show_caption_with_gif"] = on
        config.save_show_caption(paths.CONFIG, on)
        self._build_menu()
        self.toast.show("움짤 자막 켬" if on else "움짤 자막 끔")
        self.overlay.wake()

    def toggle_quiet(self) -> None:
        self.cover.toggle()
        self.overlay.wake()

    def dismiss(self) -> None:
        """잠깐 뜨는 것들을 모두 닫음. 타이머·공부 타이머·소음 신호등·배경음악처럼 계속 켜 두는 도구는 그대로."""
        self._preview = None
        for layer in (self.reaction, self.roulette, self.stats_layer, self.confetti, self.toast,
                      self.attention, self.ox):
            layer.stop()
        self.spotlight.size = 0
        self.qr.close()
        self.cover.hide()
        if self.score_layer.pinned:
            self.score_layer.toggle_pin()
        self.sound.stop_all()
        self.overlay.wake()

    def team_point(self, team: int, delta: int) -> None:
        if not self.scores.add(team, delta):
            return
        name = self.scores.names[team]
        self.stats.log("team", f"{name}{'+1' if delta > 0 else '-1'}", name, "positive" if delta > 0 else "neutral",
                       self.media.season)
        self.score_layer.show(self.cfg.team_show_seconds, team, delta)
        if delta > 0:
            self.sound.play(self.media.system_sound("point"))
        self.overlay.wake()

    def toggle_scoreboard(self) -> None:
        pinned = self.score_layer.toggle_pin()
        if not pinned:
            self.score_layer.show(0.5)
        self.overlay.wake()

    def reset_scores(self) -> None:
        self.scores.reset()
        self.score_layer.show(self.cfg.team_show_seconds)
        self.toast.show("모둠 점수를 초기화했어요")
        self.overlay.wake()

    def show_stats(self) -> None:
        self._preview = None
        tone_of = {r.label: r.tone for r in self.cfg.reactions}
        tone_of["대박"] = "positive"
        self.reaction.stop()
        self.stats_layer.show(self.stats.today(), tone_of)
        self.overlay.wake()

    def next_season(self) -> None:
        season = self.media.next_season()
        config.save_season(paths.CONFIG, season)
        self.toast.show(f"움짤 시즌: {season}")
        self._build_menu()
        self.overlay.wake()

    def set_season(self, season: str) -> None:
        self.media.season = season
        config.save_season(paths.CONFIG, season)
        self.toast.show(f"움짤 시즌: {season}")
        self.overlay.wake()

    # --- 추가 도구 (주목!, O/X, 스포트라이트, QR, 배경음악, 소음 신호등, 공부 타이머) ----------
    def _cursor_pos(self) -> QPointF:
        return QPointF(QCursor.pos() - self.overlay.geometry().topLeft())

    def show_attention(self) -> None:
        self.attention.show(str(self.cfg.attention.get("caption", "주목!")), str(self.cfg.attention.get("sub", "")))
        self.sound.play(self.media.system_sound("attention"))
        self.overlay.wake()

    def show_ox(self, mode: str) -> None:
        """mode: count(3·2·1 카운트다운) / o(정답) / x(오답)"""
        self.reaction.stop()
        self.ox.show(mode)
        if mode in ("o", "x"):
            self.sound.play(self.media.system_sound("ox_o" if mode == "o" else "ox_x"))
            if mode == "o":
                self.confetti.burst(QRectF(self.overlay.rect()), count=80)
        self.overlay.wake()

    def _on_ox_count(self, n: int) -> None:
        self.sound.play(self.media.system_sound("count_go" if n == 0 else "count_tick"))

    def cycle_spotlight(self) -> None:
        size = self.spotlight.cycle()
        self.toast.show(("스포트라이트 끔", "스포트라이트 — 마우스를 움직이세요", "스포트라이트 크게")[size], 1.5)
        self.overlay.wake()

    def toggle_qr(self) -> None:
        if self.qr.active and not self.qr.closing:
            self.qr.close()
            self.overlay.wake()
            return
        text = (QGuiApplication.clipboard().text() or "").strip()
        if not text:
            self.toast.show("먼저 주소(링크)를 복사(Ctrl+C)하세요", 2.5)
        elif len(text) > 1200:
            self.toast.show("복사한 글이 너무 길어요 (주소만 복사하세요)", 2.5)
        elif not self.qr.show(text):
            self.toast.show("QR 기능을 쓸 수 없어요 (qrcode 설치 필요)", 2.5)
        self.overlay.wake()

    def toggle_bgm(self) -> None:
        if self.bgm.playing:
            self.bgm.fade_out()
            self.toast.show("배경음악 끔")
        elif self.bgm.play():
            self.toast.show(f"배경음악: {self.bgm.current.stem if self.bgm.current else ''}")
        else:
            self.bgm.folder.mkdir(parents=True, exist_ok=True)
            self.toast.show("media/_bgm 폴더에 음악(mp3·wav)을 넣어 주세요", 3.0)
        self._build_menu()
        self.overlay.wake()

    def toggle_noise(self) -> None:
        if self.noise.running:
            self.noise.stop()
            self.noise_layer.close()
            self.toast.show("소음 신호등 끔")
        elif self.noise.start():
            self._red_since = None
            self.noise_layer.show()
            self.toast.show(f"소음 신호등 켬 ({self.noise.mode_name} 모드) — 3초 동안 조용히!", 2.5)
        self._build_menu()
        self.overlay.wake()

    def next_noise_mode(self, mode: str | None = None) -> None:
        if mode is None:
            mode = self.noise.next_mode()
        self.noise.mode = mode
        self.cfg.noise["mode"] = mode
        config.save_value(paths.CONFIG, "noise", "mode", mode)
        if not self.noise.running:
            self.toggle_noise()
        self.toast.show(f"소음 신호등: {self.noise.mode_name} 모드")
        self._build_menu()
        self.overlay.wake()

    def _on_noise(self) -> None:
        m = self.noise
        if m.calibrating or m.state != 2 or not self.cfg.noise.get("alarm", True):
            self._red_since = None
            return
        now = time.monotonic()
        if self._red_since is None:
            self._red_since = now
        if now - self._red_since >= float(self.cfg.noise.get("red_hold_seconds", 2.0)) \
                and now >= self._alarm_rest_until:
            self.sound.play(self.media.system_sound("noise_alarm"))
            self._alarm_rest_until = now + float(self.cfg.noise.get("alarm_rest_seconds", 10.0))

    def _on_noise_failed(self, msg: str) -> None:
        log.warning("소음 신호등: %s", msg)
        self.toast.show(msg, 3.0)
        self.overlay.wake()

    def study_start_or_pause(self) -> None:
        """공부 타이머: 꺼져 있으면 시작, 켜져 있으면 일시정지/계속."""
        if self.study.active and not self.study.closing:
            self.toast.show("공부 타이머 일시정지" if self.study.toggle_pause() else "공부 타이머 계속")
        else:
            st = self.cfg.study
            self.study.start(float(st.get("focus_minutes", 25)), float(st.get("break_minutes", 5)))
            self.sound.play(self.media.system_sound("study_focus"))
            self.toast.show(f"공부 타이머 시작 — 집중 {st.get('focus_minutes', 25)}분 / 휴식 {st.get('break_minutes', 5)}분")
        self.overlay.wake()

    def stop_study(self) -> None:
        if self.study.active and not self.study.closing:
            self.study.close()
            self.toast.show(f"공부 타이머 끝 — {self.study.sets}세트")
            self.overlay.wake()

    def _on_study_phase(self, phase: str) -> None:
        self.sound.play(self.media.system_sound("study_break" if phase == "break" else "study_focus"))
        self.toast.show("휴식 시간! 잠깐 쉬어요" if phase == "break" else f"다시 집중! {self.study.sets}세트", 3.0)

    # --- 트레이 메뉴 ----------------------------------------------------------
    def _build_menu(self) -> None:
        menu = QMenu()
        self._menu = menu  # 참조 유지

        react = menu.addMenu("반응 테스트")
        for i, r in enumerate(self.cfg.reactions):
            react.addAction(f"{i + 1}. {r.label}  (F{13 + i})", partial(self.show_reaction, i, False))
        react.addSeparator()
        big = react.addMenu("크게 + 색종이")
        for i, r in enumerate(self.cfg.reactions):
            big.addAction(r.label, partial(self.show_reaction, i, True))
        react.addAction("대박! (콤보)", self.show_combo)

        preview = menu.addMenu("움짤 미리보기 (순서대로)")
        preview.addAction("전체  (Ctrl+Alt+V)", self.start_preview)
        preview.addSeparator()
        for r in self.cfg.reactions:
            if r.type != "caption":
                preview.addAction(r.label, partial(self.start_preview, r.id))
        preview.addAction("대박", partial(self.start_preview, "combo"))

        tools = menu.addMenu("수업 도구")
        tools.addAction("발표자 룰렛", self.start_roulette)
        p1, p2 = self.cfg.timer_presets[:2]
        tools.addAction(f"{p1 // 60}분 타이머" if p1 % 60 == 0 else f"{p1}초 타이머", partial(self.start_timer, p1))
        tools.addAction(f"{p2 // 60}분 타이머" if p2 % 60 == 0 else f"{p2}초 타이머", partial(self.start_timer, p2))
        for sec in self.cfg.timer_presets[2:4]:
            tools.addAction(f"{sec // 60}분 타이머" if sec % 60 == 0 else f"{sec}초 타이머", partial(self.start_timer, sec))
        tools.addAction("타이머 +1분", partial(self.adjust_timer, 60))
        tools.addAction("타이머 -1분", partial(self.adjust_timer, -60))
        tools.addAction("타이머 일시정지/계속  (Ctrl+Alt+Y)", self.pause_timer)
        tools.addAction("타이머 끄기", self.stop_timer)
        tools.addAction("조용히! 화면 가림", self.toggle_quiet)
        tools.addAction("모두 닫기", self.dismiss)
        tools.addSeparator()
        tools.addAction("룰렛 기록 초기화 (모두 다시 뽑기)", self.roulette_bag.reset)

        more = menu.addMenu("수업 도구 2")
        more.addAction("주목!  (Ctrl+Alt+A)", self.show_attention)
        more.addAction("O/X 카운트다운  (Ctrl+Alt+K)", partial(self.show_ox, "count"))
        more.addAction("O 정답  (Ctrl+Alt+O)", partial(self.show_ox, "o"))
        more.addAction("X 오답  (Ctrl+Alt+X)", partial(self.show_ox, "x"))
        more.addAction("스포트라이트 (끔→보통→크게)  (Ctrl+Alt+L)", self.cycle_spotlight)
        more.addAction("복사한 주소 QR 띄우기/닫기  (Ctrl+Alt+U)", self.toggle_qr)
        more.addSeparator()
        bgm = QAction("배경음악  (Ctrl+Alt+J)", more, checkable=True)
        bgm.setChecked(self.bgm.playing)
        bgm.triggered.connect(lambda _c: self.toggle_bgm())
        more.addAction(bgm)
        more.addAction("배경음악 폴더 열기", self._open_bgm)
        more.addSeparator()
        noise = QAction("소음 신호등  (Ctrl+Alt+N)", more, checkable=True)
        noise.setChecked(self.noise.running)
        noise.triggered.connect(lambda _c: self.toggle_noise())
        more.addAction(noise)
        nm = more.addMenu(f"소음 모드: {self.noise.mode_name}")
        ngroup = QActionGroup(nm)
        for key in MODE_ORDER:
            name, y, r = MODES[key]
            act = QAction(f"{name} (노랑 +{y:.0f} · 빨강 +{r:.0f} dB)", nm, checkable=True)
            act.setChecked(key == self.noise.mode)
            act.triggered.connect(partial(self._pick_noise_mode, key))
            ngroup.addAction(act)
            nm.addAction(act)
        more.addAction("소음 기준 다시 재기 (3초 조용히)", self._recalibrate_noise)
        more.addSeparator()
        more.addAction("공부 타이머 시작/일시정지  (Ctrl+Alt+W)", self.study_start_or_pause)
        more.addAction("공부 타이머 끝  (Ctrl+Alt+H)", self.stop_study)

        teams = menu.addMenu("모둠 점수")
        teams.addAction("점수판 고정/해제", self.toggle_scoreboard)
        for t, name in enumerate(self.scores.names):
            teams.addAction(f"{name} +1", partial(self.team_point, t, +1))
        teams.addSeparator()
        teams.addAction("점수 초기화…", self._confirm_reset)

        menu.addAction("오늘 반응 통계", self.show_stats)
        cap = QAction("움짤 아래 자막 표시  (Ctrl+Alt+C)", menu, checkable=True)
        cap.setChecked(bool(self.cfg.display.get("show_caption_with_gif", True)))
        cap.triggered.connect(lambda checked: self.toggle_caption(checked))
        menu.addAction(cap)

        seasons = menu.addMenu(f"움짤 시즌: {self.media.season}")
        group = QActionGroup(seasons)
        for s in self.media.seasons():
            act = QAction(s, seasons, checkable=True)
            act.setChecked(s == self.media.season)
            act.triggered.connect(partial(self._pick_season, s))
            group.addAction(act)
            seasons.addAction(act)

        mon = menu.addMenu("표시 모니터")
        mon_group = QActionGroup(mon)
        current = self.cfg.display.get("monitor", "auto")
        options: list[tuple[str, int | str]] = [("자동 (주 모니터)", "auto")]
        for i, scr in enumerate(QGuiApplication.screens()):
            g = scr.geometry()
            primary = " · 주 모니터" if scr == QGuiApplication.primaryScreen() else ""
            options.append((f"{i}: {scr.name()} ({g.width()}x{g.height()}){primary}", i))
        for text, value in options:
            act = QAction(text, mon, checkable=True)
            act.setChecked(value == current)
            act.triggered.connect(partial(self._pick_monitor, value))
            mon_group.addAction(act)
            mon.addAction(act)

        menu.addSeparator()
        menu.addAction("움짤 폴더 열기", lambda: os.startfile(self.media.season_folder()))
        menu.addAction("데이터 폴더 열기 (통계·점수)", self._open_data)
        menu.addAction("설정 파일 열기", lambda: os.startfile(paths.CONFIG))
        menu.addAction("설정 다시 읽기", self.reload)
        auto = QAction("윈도우 시작 시 자동 실행", menu, checkable=True)
        auto.setChecked(win32.autostart_enabled())
        auto.toggled.connect(win32.set_autostart)
        menu.addAction(auto)
        menu.addSeparator()
        menu.addAction("종료", self.quit)
        self.tray.setContextMenu(menu)

    def _pick_season(self, season: str) -> None:
        self.set_season(season)
        self._build_menu()

    def _pick_monitor(self, value: int | str) -> None:
        """트레이에서 고른 모니터를 바로 적용하고 config.yaml 에 저장 (다음 실행 때도 유지)."""
        self.cfg.display["monitor"] = value
        config.save_monitor(paths.CONFIG, value)
        self._apply_monitor()
        self._build_menu()
        self.toast.show("주 모니터에 표시합니다" if value == "auto" else f"{value}번 모니터에 표시합니다 (저장됨)")
        self.overlay.wake()

    def _on_screens_changed(self, *_args) -> None:
        self._apply_monitor()
        self._build_menu()

    def _open_bgm(self) -> None:
        self.bgm.folder.mkdir(parents=True, exist_ok=True)
        os.startfile(self.bgm.folder)

    def _pick_noise_mode(self, mode: str, _checked: bool = False) -> None:
        self.next_noise_mode(mode)

    def _recalibrate_noise(self) -> None:
        if not self.noise.running:
            self.toggle_noise()
        else:
            self.noise.calibrate()
            self.toast.show("3초 동안 조용히 — 소음 기준을 다시 재요", 2.5)
            self.overlay.wake()

    def _open_data(self) -> None:
        paths.DATA.mkdir(parents=True, exist_ok=True)
        os.startfile(paths.DATA)

    def _confirm_reset(self) -> None:
        if QMessageBox.question(None, "ClassReact", "모둠 점수를 모두 0으로 초기화할까요?") \
                == QMessageBox.StandardButton.Yes:
            self.reset_scores()

    def quit(self) -> None:
        self.bgm.stop()
        self.noise.stop()
        self.hotkeys.unregister_all()
        self.tray.hide()
        self.app.quit()


def setup_logging() -> None:
    paths.DATA.mkdir(parents=True, exist_ok=True)
    handlers: list[logging.Handler] = [logging.FileHandler(paths.DATA / "app.log", encoding="utf-8")]
    if sys.stderr is not None:
        handlers.append(logging.StreamHandler())
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s",
                        handlers=handlers)


def main() -> int:
    setup_logging()
    app = QApplication(sys.argv)
    app.setQuitOnLastWindowClosed(False)
    app.setApplicationName("ClassReact")
    if not win32.single_instance():
        QMessageBox.information(None, "ClassReact", "ClassReact 가 이미 실행 중입니다.\n작업 표시줄 오른쪽 아이콘을 확인하세요.")
        return 0
    controller = Controller(app)  # noqa: F841 — 앱 수명 동안 유지
    log.info("ClassReact %s 시작 (base=%s)", __version__, paths.BASE)
    return app.exec()
