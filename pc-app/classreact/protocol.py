"""리모컨 키 프로토콜 (firmware/include/protocol.h 와 동일하게 유지).

    Fn (F13~F16)            반응 1~4
    Shift + Fn (F13~F16)    반응 1~4 길게 누르기 (크게 + 색종이)
    Ctrl + F13              두 손가락 콤보 "대박"
    Ctrl + F14              발표자 룰렛
    Ctrl + F15 / F16        타이머 프리셋 1 / 2 (기본 1분 / 3분)
    Ctrl + F17              타이머 끄기
    Ctrl + F18              "조용히" 화면 가림 (토글)
    Ctrl + F19              모두 닫기
    Ctrl + F20              모둠 점수판 고정 (토글)
    Ctrl + F21              모둠 점수 초기화
    Ctrl + F22              오늘 반응 통계
    Ctrl + F23              움짤 시즌 바꾸기
    Ctrl + F24              움짤 아래 자막 켜기/끄기
    F17~F24 / Shift+F17~F24 추가 도구 16개 (EXTRA_TOOLS 순서, 펌웨어 ExtraCmd 와 같음)
    Ctrl + Shift + F13~F18  모둠 1~6  +1
    Ctrl + Shift + F19~F24  모둠 1~6  -1

발표(프레젠터) 버튼은 화살표·F5·B/W 같은 일반 키를 그대로 보내므로 이 앱이 받지 않고 PowerPoint 가 받는다.
"""
from __future__ import annotations

from dataclasses import dataclass

VK_F13 = 0x7C
MOD_ALT = 0x0001
MOD_CONTROL = 0x0002
MOD_SHIFT = 0x0004
MOD_NOREPEAT = 0x4000

MAX_REACTIONS = 4


@dataclass(frozen=True)
class Binding:
    mods: int
    vk: int
    action: str
    arg: int = 0
    desc: str = ""


TOOLS = [
    "combo", "roulette", "timer1", "timer2", "timer_off", "quiet",
    "dismiss", "scoreboard", "score_reset", "stats", "season", "caption_toggle",
]

# F17~F24 = 0~7, Shift+F17~F24 = 8~15
EXTRA_TOOLS = [
    "attention", "ox_count", "ox_o", "ox_x", "spotlight", "qr", "bgm", "noise",
    "noise_mode", "timer3", "timer4", "timer_plus", "timer_minus", "timer_pause", "study", "study_stop",
]


def remote_bindings(reaction_count: int, team_count: int) -> list[Binding]:
    out: list[Binding] = []
    for i in range(min(reaction_count, MAX_REACTIONS)):
        out.append(Binding(0, VK_F13 + i, "reaction", i, f"F{13 + i}"))
        out.append(Binding(MOD_SHIFT, VK_F13 + i, "reaction_big", i, f"Shift+F{13 + i}"))
    for n, name in enumerate(TOOLS):
        out.append(Binding(MOD_CONTROL, VK_F13 + n, name, 0, f"Ctrl+F{13 + n}"))
    for n, name in enumerate(EXTRA_TOOLS):
        mods = MOD_SHIFT if n >= 8 else 0
        f = 17 + n % 8
        out.append(Binding(mods, VK_F13 + 4 + n % 8, name, 0, f"{'Shift+' if mods else ''}F{f}"))
    for t in range(team_count):
        out.append(Binding(MOD_CONTROL | MOD_SHIFT, VK_F13 + t, "team", t * 2, f"Ctrl+Shift+F{13 + t}"))
        out.append(Binding(MOD_CONTROL | MOD_SHIFT, VK_F13 + 6 + t, "team", t * 2 + 1, f"Ctrl+Shift+F{19 + t}"))
    return out


def test_bindings(reaction_count: int) -> list[Binding]:
    """리모컨 없이 키보드로 테스트하는 단축키 (Ctrl+Alt+…)."""
    m = MOD_CONTROL | MOD_ALT
    out = [Binding(m, 0x31 + i, "reaction", i, f"Ctrl+Alt+{i + 1}") for i in range(min(MAX_REACTIONS, reaction_count))]
    keys = [
        (0x30, "dismiss", "0"), ("B", "combo", "B"), ("R", "roulette", "R"), ("T", "timer1", "T"),
        ("Q", "quiet", "Q"), ("S", "stats", "S"), ("P", "scoreboard", "P"), ("V", "preview", "V"),
        ("C", "caption_toggle", "C"), ("A", "attention", "A"), ("O", "ox_o", "O"), ("X", "ox_x", "X"),
        ("K", "ox_count", "K"), ("L", "spotlight", "L"), ("U", "qr", "U"), ("J", "bgm", "J"),
        ("N", "noise", "N"), ("W", "study", "W"), ("H", "study_stop", "H"), ("Y", "timer_pause", "Y"),
    ]
    for key, action, name in keys:
        vk = key if isinstance(key, int) else ord(key)
        out.append(Binding(m, vk, action, 0, f"Ctrl+Alt+{name}"))
    return out
