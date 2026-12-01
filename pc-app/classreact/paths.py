"""실행 위치 기준 경로. exe로 배포하면 exe 옆의 config.yaml / media / data 를 사용."""
from __future__ import annotations

import sys
from pathlib import Path


def base_dir() -> Path:
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve().parent
    return Path(__file__).resolve().parent.parent


BASE = base_dir()
CONFIG = BASE / "config.yaml"
DATA = BASE / "data"


def resolve(p: str | Path) -> Path:
    p = Path(p)
    return p if p.is_absolute() else BASE / p
