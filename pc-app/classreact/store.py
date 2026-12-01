"""모둠 점수(data/scores.json)와 반응 통계(data/stats.csv). 학생 개인 정보는 저장하지 않는다."""
from __future__ import annotations

import csv
import datetime as dt
import json
import logging
import random
from collections import Counter
from pathlib import Path

log = logging.getLogger(__name__)


class Scores:
    def __init__(self, path: Path, names: list[str]) -> None:
        self.path = path
        self.names = names
        self.values = [0] * len(names)
        self.load()

    def load(self) -> None:
        try:
            data = json.loads(self.path.read_text(encoding="utf-8"))
            saved = data.get("scores", {})
            self.values = [int(saved.get(n, 0)) for n in self.names]
        except (OSError, ValueError):
            self.values = [0] * len(self.names)

    def save(self) -> None:
        self.path.parent.mkdir(parents=True, exist_ok=True)
        data = {"updated": dt.datetime.now().isoformat(timespec="seconds"),
                "scores": dict(zip(self.names, self.values))}
        self.path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")

    def add(self, team: int, delta: int) -> bool:
        if not 0 <= team < len(self.values):
            return False
        self.values[team] = max(0, self.values[team] + delta)
        self.save()
        return True

    def reset(self) -> None:
        self.values = [0] * len(self.names)
        self.save()


class StatsLog:
    FIELDS = ["date", "time", "kind", "key", "label", "tone", "season"]

    def __init__(self, path: Path, enabled: bool = True) -> None:
        self.path = path
        self.enabled = enabled

    def log(self, kind: str, key: str, label: str, tone: str, season: str) -> None:
        if not self.enabled:
            return
        try:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            new = not self.path.exists()
            now = dt.datetime.now()
            with self.path.open("a", newline="", encoding="utf-8-sig") as f:
                w = csv.writer(f)
                if new:
                    w.writerow(self.FIELDS)
                w.writerow([now.date().isoformat(), now.strftime("%H:%M:%S"), kind, key, label, tone, season])
        except OSError as e:
            log.warning("통계 기록 실패: %s", e)

    def today(self) -> dict:
        today = dt.date.today().isoformat()
        counts: Counter[str] = Counter()
        tones: Counter[str] = Counter()
        team_points = 0
        if self.path.exists():
            with self.path.open(encoding="utf-8-sig", newline="") as f:
                for row in csv.DictReader(f):
                    if row.get("date") != today:
                        continue
                    if row.get("kind") == "team":
                        if row.get("key", "").endswith("+1"):
                            team_points += 1
                        continue
                    counts[row.get("label", "?")] += 1
                    tones[row.get("tone", "neutral")] += 1
        return {"date": today, "counts": counts.most_common(), "tones": dict(tones),
                "team_points": team_points, "total": sum(counts.values())}


class RouletteBag:
    def __init__(self, names_file: Path, class_size: int, no_repeat: bool = True) -> None:
        self.names_file = names_file
        self.class_size = class_size
        self.no_repeat = no_repeat
        self.remaining: list[str] = []

    def candidates(self) -> list[str]:
        if self.names_file.exists():
            names = [ln.strip() for ln in self.names_file.read_text(encoding="utf-8-sig").splitlines()]
            names = [n for n in names if n and not n.startswith("#")]
            if names:
                return names
        return [f"{i}번" for i in range(1, self.class_size + 1)]

    def draw(self) -> tuple[list[str], str]:
        cands = self.candidates()
        if not self.no_repeat:
            return cands, random.choice(cands)
        self.remaining = [c for c in self.remaining if c in cands]
        if not self.remaining:
            self.remaining = cands[:]
            random.shuffle(self.remaining)
        return cands, self.remaining.pop()

    def reset(self) -> None:
        self.remaining = []
