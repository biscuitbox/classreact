"""config.yaml 읽기 (빠진 값은 기본값으로 채움)."""
from __future__ import annotations

import copy
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import yaml

DEFAULTS: dict[str, Any] = {
    "display": {
        "monitor": "auto",
        "scale": 0.55,
        "big_scale": 0.85,
        "position": "center",
        "min_seconds": 2.0,
        "max_seconds": 6.0,
        "video_max_seconds": 15.0,
        "still_seconds": 3.0,
        "caption_seconds": 2.2,
        "fade_ms": 350,
        "show_caption_with_gif": True,
    },
    "sound": {"enabled": True, "volume": 0.8},
    "media": {"folder": "media", "season": "default"},
    "reactions": [],
    "combo": {"caption": "대박!!"},
    "roulette": {"class_size": 25, "names_file": "data/students.txt", "no_repeat": True},
    "timer": {"presets": [60, 180, 300, 600], "end_caption": "시간 끝!"},
    "study": {"focus_minutes": 25, "break_minutes": 5},
    "noise": {"mode": "class", "alarm": True, "red_hold_seconds": 2.0, "alarm_rest_seconds": 10.0},
    "attention": {"caption": "주목!", "sub": "선생님을 봐 주세요"},
    "bgm": {"folder": "media/_bgm", "volume": 0.35, "fade_on_timer_end": True},
    "teams": {"names": [f"{i}모둠" for i in range(1, 7)], "show_seconds": 4},
    "stats": {"enabled": True},
    "test_hotkeys": True,
}

MAX_REACTIONS = 4   # 리모컨 반응 타일 수 (protocol.MAX_REACTIONS)
MAX_TEAMS = 6


@dataclass
class Reaction:
    id: str
    label: str
    caption: str
    tone: str = "neutral"      # positive / corrective / neutral
    type: str = "gif"          # gif / caption


def _merge(base: dict, override: dict) -> dict:
    out = copy.deepcopy(base)
    for k, v in (override or {}).items():
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            out[k] = _merge(out[k], v)
        else:
            out[k] = v
    return out


class Config:
    def __init__(self, data: dict[str, Any]):
        self.raw = data
        self.display = data["display"]
        self.sound = data["sound"]
        self.media = data["media"]
        self.combo = data["combo"]
        self.roulette = data["roulette"]
        self.timer = data["timer"]
        self.study = data["study"]
        self.noise = data["noise"]
        self.attention = data["attention"]
        self.bgm = data["bgm"]
        self.teams: list[str] = list(data["teams"]["names"])[:MAX_TEAMS]
        self.team_show_seconds = float(data["teams"].get("show_seconds", 4))
        self.stats_enabled = bool(data["stats"]["enabled"])
        self.test_hotkeys = bool(data["test_hotkeys"])
        self.reactions: list[Reaction] = []
        for i, r in enumerate(data["reactions"][:MAX_REACTIONS]):
            rid = str(r.get("id") or f"reaction{i + 1}")
            self.reactions.append(
                Reaction(
                    id=rid,
                    label=str(r.get("label", rid)),
                    caption=str(r.get("caption", "")),
                    tone=str(r.get("tone", "neutral")),
                    type=str(r.get("type", "gif")),
                )
            )

    @property
    def timer_presets(self) -> list[int]:
        presets = [int(x) for x in self.timer.get("presets", [60, 180, 300, 600])]
        for default in (60, 180, 300, 600)[len(presets):]:
            presets.append(default)
        return presets


def load(path: Path) -> Config:
    data: dict[str, Any] = {}
    if path.exists():
        with path.open(encoding="utf-8") as f:
            data = yaml.safe_load(f) or {}
    return Config(_merge(DEFAULTS, data))


def save_value(path: Path, section: str, key: str, value: object) -> bool:
    """config.yaml 의 <section>.<key> 한 줄만 바꿔 저장 (주석 보존). 성공하면 True."""
    if not path.exists():
        return False
    lines = path.read_text(encoding="utf-8").splitlines(keepends=True)
    in_section = False
    for i, line in enumerate(lines):
        stripped = line.strip()
        if not line.startswith((" ", "\t")) and stripped:
            in_section = stripped.startswith(f"{section}:")
            continue
        if in_section and stripped.startswith(f"{key}:"):
            indent = line[: len(line) - len(line.lstrip())]
            comment = ""
            if "#" in line:
                comment = "  " + line[line.index("#"):].rstrip("\r\n")
            lines[i] = f"{indent}{key}: {value}{comment}\n"
            path.write_text("".join(lines), encoding="utf-8")
            return True
    return False


def save_season(path: Path, season: str) -> None:
    save_value(path, "media", "season", season)


def save_monitor(path: Path, monitor: int | str) -> None:
    save_value(path, "display", "monitor", monitor)


def save_show_caption(path: Path, on: bool) -> None:
    save_value(path, "display", "show_caption_with_gif", "true" if on else "false")
