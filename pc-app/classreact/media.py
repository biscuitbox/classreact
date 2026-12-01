"""움짤 폴더 관리: 시즌, 카테고리, 중복 없는 랜덤(셔플백), 효과음 찾기.

폴더 구조
    media/<시즌>/<반응id>/*.gif|webp|png|jpg   움짤
    media/<시즌>/<반응id>/*.wav|mp3            효과음 (움짤과 같은 이름이면 짝으로, 아니면 랜덤)
    media/_sounds/*.wav|mp3                    시스템 효과음 (timer_end, roulette, combo …)
현재 시즌에 해당 폴더가 비어 있으면 default 시즌에서 찾는다.
"""
from __future__ import annotations

import random
from pathlib import Path

IMAGE_EXT = {".gif", ".webp", ".png", ".jpg", ".jpeg", ".mp4", ".webm", ".mov", ".m4v"}  # 움짤 + 소리 있는 영상
SOUND_EXT = {".wav", ".mp3"}
_SOUND_ORDER = (".wav", ".mp3")  # 같은 이름이 둘 다 있으면 WAV 우선 (지연이 더 짧음)


def _find_sound(base: Path) -> Path | None:
    """확장자 없는 경로 base 에 대해 base.wav → base.mp3 순으로 존재하는 파일 (Windows 는 대소문자 무시)."""
    for ext in _SOUND_ORDER:  # 파일명에 [ ] 등이 있을 수 있어 glob 대신 직접 비교
        p = base.with_name(base.name + ext)
        if p.is_file():
            return p
    return None


class ShuffleBag:
    """모두 한 번씩 나올 때까지 중복 없이, 직전 항목은 연속으로 나오지 않게."""

    def __init__(self) -> None:
        self.items: list = []
        self.pool: list = []
        self.last = None

    def set_items(self, items: list) -> None:
        if set(items) != set(self.items):
            self.items = list(items)
            self.pool = []

    def pick(self):
        if not self.items:
            return None
        if not self.pool:
            self.pool = self.items[:]
            random.shuffle(self.pool)
            if len(self.pool) > 1 and self.pool[-1] == self.last:
                self.pool[0], self.pool[-1] = self.pool[-1], self.pool[0]
        self.last = self.pool.pop()
        return self.last

    def reset(self) -> None:
        self.pool = []
        self.last = None


class MediaLibrary:
    def __init__(self, root: Path, season: str = "default") -> None:
        self.root = root
        self.season = season
        self._bags: dict[tuple[str, str, str], ShuffleBag] = {}

    # --- 시즌 -------------------------------------------------------------
    def seasons(self) -> list[str]:
        if not self.root.exists():
            return ["default"]
        names = sorted(p.name for p in self.root.iterdir() if p.is_dir() and not p.name.startswith("_"))
        return names or ["default"]

    def next_season(self) -> str:
        seasons = self.seasons()
        if self.season in seasons:
            self.season = seasons[(seasons.index(self.season) + 1) % len(seasons)]
        else:
            self.season = seasons[0]
        return self.season

    # --- 파일 찾기 ---------------------------------------------------------
    def _folder_files(self, season: str, category: str, exts: set[str]) -> list[Path]:
        folder = self.root / season / category
        if not folder.is_dir():
            return []
        return sorted(p for p in folder.iterdir() if p.is_file() and p.suffix.lower() in exts)

    def _files(self, category: str, exts: set[str]) -> list[Path]:
        files = self._folder_files(self.season, category, exts)
        if not files and self.season != "default":
            files = self._folder_files("default", category, exts)
        return files

    def _bag(self, kind: str, category: str) -> ShuffleBag:
        key = (kind, self.season, category)
        if key not in self._bags:
            self._bags[key] = ShuffleBag()
        return self._bags[key]

    def pick_image(self, category: str) -> Path | None:
        bag = self._bag("img", category)
        bag.set_items(self._files(category, IMAGE_EXT))
        return bag.pick()

    def images(self, category: str) -> list[Path]:
        """현재 시즌(없으면 default)의 움짤 목록, 파일 이름 순."""
        return self._files(category, IMAGE_EXT)

    def has_images(self, category: str) -> bool:
        return bool(self._files(category, IMAGE_EXT))

    def sound_for(self, category: str, image: Path | None) -> Path | None:
        """움짤과 같은 이름의 wav/mp3 → 없으면 그 폴더의 '짝 없는' 효과음 중 랜덤."""
        if image is not None:
            pair = self.paired_sound(image)
            if pair is not None:
                return pair
        sounds = self._files(category, SOUND_EXT)
        image_stems = {p.stem for p in self._files(category, IMAGE_EXT)}
        loose = [s for s in sounds if s.stem not in image_stems]
        if not loose:
            return None
        bag = self._bag("snd", category)
        bag.set_items(loose)
        return bag.pick()

    def paired_sound(self, image: Path) -> Path | None:
        """움짤/영상과 같은 이름의 wav/mp3 (영상의 소리를 tools/extract_audio.py 로 뽑아 둔 것 포함)."""
        return _find_sound(image.with_suffix(""))

    def system_sound(self, name: str) -> Path | None:
        return _find_sound(self.root / "_sounds" / name)

    def season_folder(self) -> Path:
        return self.root / self.season

    def ensure_folders(self, categories: list[str]) -> None:
        """처음 실행 시 폴더 뼈대 만들기."""
        for c in categories:
            (self.root / "default" / c).mkdir(parents=True, exist_ok=True)
        (self.root / "_sounds").mkdir(parents=True, exist_ok=True)
