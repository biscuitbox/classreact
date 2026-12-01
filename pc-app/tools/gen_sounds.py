"""기본 시스템 효과음(media/_sounds/*.wav)을 직접 합성해서 만든다. 외부 음원 없음 → 저작권 걱정 없음.

    python tools/gen_sounds.py            # 없는 파일만 만듦 (사용자가 넣은 같은 이름 wav/mp3 는 건드리지 않음)
    python tools/gen_sounds.py --force    # 기본 효과음을 다시 만듦 (같은 이름의 .wav 덮어씀)
"""
from __future__ import annotations

import math
import random
import struct
import sys
import wave
from pathlib import Path

RATE = 44100
OUT = Path(__file__).resolve().parent.parent / "media" / "_sounds"


def silence(sec: float) -> list[float]:
    return [0.0] * int(RATE * sec)


def tone(freq: float, sec: float, vol: float = 0.5, attack: float = 0.005, decay: float = 6.0,
         harmonics: tuple[float, ...] = (1.0, 0.35, 0.12)) -> list[float]:
    """종소리 느낌: 빠른 어택 + 지수 감쇠, 배음 몇 개."""
    n = int(RATE * sec)
    out = []
    for i in range(n):
        t = i / RATE
        env = min(1.0, t / attack) * math.exp(-decay * t)
        s = sum(a * math.sin(2 * math.pi * freq * (k + 1) * t) for k, a in enumerate(harmonics))
        out.append(vol * env * s)
    return out


def square(freq: float, sec: float, vol: float = 0.25) -> list[float]:
    n = int(RATE * sec)
    out = []
    for i in range(n):
        t = i / RATE
        env = min(1.0, t / 0.004, (sec - t) / 0.01)
        # 홀수 배음 3개로 부드러운 사각파 (거슬리지 않게)
        s = sum(math.sin(2 * math.pi * freq * k * t) / k for k in (1, 3, 5))
        out.append(vol * env * s)
    return out


def click(vol: float = 0.6) -> list[float]:
    n = int(RATE * 0.012)
    return [vol * math.exp(-i / (RATE * 0.0025)) * (random.random() * 2 - 1 + math.sin(i * 0.9))
            for i in range(n)]


def mix(*tracks: tuple[float, list[float]]) -> list[float]:
    """(시작초, 샘플) 들을 겹쳐 하나로."""
    length = max(int(st * RATE) + len(s) for st, s in tracks)
    out = [0.0] * length
    for st, s in tracks:
        o = int(st * RATE)
        for i, v in enumerate(s):
            out[o + i] += v
    return out


def normalize(s: list[float], peak: float = 0.85) -> list[float]:
    m = max(1e-9, max(abs(v) for v in s))
    return [v * peak / m for v in s]


def write(name: str, samples: list[float], force: bool) -> None:
    path = OUT / f"{name}.wav"
    if not force and any((OUT / f"{name}{ext}").exists() for ext in (".wav", ".mp3")):
        print(f"건너뜀 (이미 있음): {name}")
        return
    samples = normalize(samples)
    fade = int(RATE * 0.01)  # 끝 클릭 방지
    for i in range(min(fade, len(samples))):
        samples[-1 - i] *= i / fade
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, v)) * 32767)) for v in samples))
    print(f"만듦: {path.name} ({len(samples) / RATE:.2f}s)")


# 음 높이 (Hz)
C5, E5, G5, C6, E6, G6, C7 = 523.25, 659.25, 783.99, 1046.5, 1318.5, 1568.0, 2093.0


def build() -> dict[str, list[float]]:
    random.seed(7)
    sounds: dict[str, list[float]] = {}

    # 모둠 +1: 딩-동 (올라가는 두 음)
    sounds["point"] = mix((0.0, tone(E6, 0.25, decay=10)), (0.09, tone(G6, 0.45, decay=7)))

    # 색종이(길게 누르기): 반짝이는 빠른 상행 아르페지오
    notes = [C6, E6, G6, C7, E6 * 2, G6 * 2]
    sounds["confetti"] = mix(*[(i * 0.045, tone(f, 0.5, vol=0.35, decay=8, harmonics=(1.0, 0.2)))
                               for i, f in enumerate(notes)])

    # 대박 콤보: 짧은 팡파르 (빰-빰-빠밤!)
    fan = [(0.00, C5, 0.14), (0.15, C5, 0.14), (0.30, E5, 0.14), (0.45, G5, 0.7)]
    tracks = [(st, square(f, d, vol=0.22)) for st, f, d in fan]
    tracks += [(0.45, tone(f, 1.0, vol=0.3, decay=2.5)) for f in (C6, E6, G6)]
    sounds["combo"] = mix(*tracks)

    # 룰렛 도는 소리: RouletteLayer 의 이름 바뀌는 간격과 같은 감속 틱 (SPIN 2.8초)
    spin, t, ticks = 2.8, 0.0, []
    while t < spin:
        ticks.append((t, click()))
        t += 0.04 + (t / spin) ** 2.2 * 0.38
    sounds["roulette"] = mix(*ticks)

    # 룰렛 결과: 따-단!
    sounds["roulette_done"] = mix((0.0, tone(G5, 0.18, decay=12)),
                                  *[(0.12, tone(f, 0.9, vol=0.35, decay=3.5)) for f in (C6, E6, G6, C7)])

    # 타이머 종료: 삐삐삐 × 2
    beeps = []
    for g in (0.0, 0.7):
        for k in range(3):
            beeps.append((g + k * 0.16, square(1760.0, 0.1, vol=0.25)))
    sounds["timer_end"] = mix(*beeps)

    # 주목!: 학교 안내방송 차임 (딩-동-댕-동 올라가는 4음)
    sounds["attention"] = mix(*[(i * 0.32, tone(f, 1.2, vol=0.4, decay=2.8, harmonics=(1.0, 0.3, 0.08)))
                                for i, f in enumerate((C5 * 2, E5 * 2, G5 * 2, C7))])
    # O 정답: 딩동댕
    sounds["ox_o"] = mix((0.0, tone(C6, 0.5, decay=6)), (0.14, tone(E6, 0.5, decay=6)),
                         (0.28, tone(G6, 1.0, decay=3.5)))
    # X 오답: 낮은 '삐-익' 부저 두 번
    sounds["ox_x"] = mix((0.0, square(220.0, 0.22, vol=0.3)), (0.26, square(185.0, 0.45, vol=0.3)))
    # O/X 카운트다운: 3·2·1 틱, 들어요! 높은 음
    sounds["count_tick"] = tone(880.0, 0.25, vol=0.5, decay=14)
    sounds["count_go"] = mix((0.0, tone(1760.0, 0.6, vol=0.45, decay=5)), (0.0, tone(C6, 0.6, vol=0.3, decay=5)))
    # 소음 신호등 경고: 부드러운 두 음 내려감 (놀라지 않게)
    sounds["noise_alarm"] = mix((0.0, tone(E6, 0.5, vol=0.4, decay=5)), (0.25, tone(C6, 0.8, vol=0.4, decay=4)))
    # 공부 타이머: 집중 시작(올라감) / 휴식 시작(내려감, 편안하게)
    sounds["study_focus"] = mix(*[(i * 0.12, tone(f, 0.8, vol=0.35, decay=4)) for i, f in enumerate((C6, E6, G6))])
    sounds["study_break"] = mix(*[(i * 0.22, tone(f, 1.3, vol=0.35, decay=2.5)) for i, f in enumerate((G6, E6, C6))])
    return sounds


BGM_RATE = 22050


def music_box(seconds: float = 32.0) -> list[float]:
    """배경음악 기본곡: 잔잔한 오르골 아르페지오 (I-vi-IV-V 진행, 72 BPM). 직접 합성 → 저작권 없음."""
    random.seed(3)
    beat = 60 / 72 / 2  # 8분음표
    chords = [(261.63, 329.63, 392.0), (220.0, 261.63, 329.63), (174.61, 220.0, 261.63), (196.0, 246.94, 293.66)]
    n = int(BGM_RATE * seconds)
    out = [0.0] * n
    t, k = 0.0, 0
    while t < seconds - 2:
        chord = chords[int(t / (beat * 8)) % 4]
        pattern = [0, 1, 2, 1, 0, 1, 2, 1]
        f = chord[pattern[k % 8]] * 2
        if k % 8 == 0:
            f2 = chord[0]  # 마디 첫 박에 낮은 음
            _add(out, t, f2, 2.4, 0.22)
        _add(out, t, f, 1.6, 0.18 + random.random() * 0.04)
        t += beat
        k += 1
    return out


def _add(out: list[float], start: float, freq: float, sec: float, vol: float) -> None:
    o = int(start * BGM_RATE)
    for i in range(int(sec * BGM_RATE)):
        if o + i >= len(out):
            break
        tt = i / BGM_RATE
        env = min(1.0, tt / 0.004) * math.exp(-3.2 * tt)
        out[o + i] += vol * env * (math.sin(2 * math.pi * freq * tt) + 0.25 * math.sin(2 * math.pi * freq * 4 * tt)
                                   * math.exp(-6 * tt))


def write_bgm(force: bool) -> None:
    folder = OUT.parent / "_bgm"
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / "기본_오르골.wav"
    if path.exists() and not force:
        print(f"건너뜀 (이미 있음): {path.name}")
        return
    s = normalize(music_box(), 0.6)
    fade = int(BGM_RATE * 1.5)
    for i in range(fade):
        s[-1 - i] *= i / fade
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(BGM_RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, v)) * 32767)) for v in s))
    print(f"만듦: _bgm/{path.name} ({len(s) / BGM_RATE:.0f}s)")


def main() -> None:
    force = "--force" in sys.argv
    OUT.mkdir(parents=True, exist_ok=True)
    for name, s in build().items():
        write(name, s, force)
    write_bgm(force)


if __name__ == "__main__":
    main()
