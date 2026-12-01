"""모래시계 모래알 시뮬레이션 (공부 타이머용).

작은 격자(기본 41×71)의 칸 하나가 모래알 하나. 중력 방향(아래)으로 한 칸씩 떨어지고,
바로 아래가 막혀 있으면 대각선 아래로 미끄러져 45° 경사로 쌓인다 (falling-sand 셀룰러 오토마타).
가운데 목(neck)은 평소 막혀 있고, 흐른 시간 비율만큼만 모래알을 한 알씩 통과시킨다
→ 위 칸이 비는 속도 = 남은 시간. 뒤집기(flip)는 격자를 180° 돌린다.

numpy 로 격자 전체를 한 번에 계산하므로 60Hz 로 돌려도 CPU 부담이 거의 없다.
"""
from __future__ import annotations

import numpy as np

WALL = -1
EMPTY = 0


class Hourglass:
    def __init__(self, w: int = 41, h: int = 71, fill: float = 0.62, seed: int | None = None) -> None:
        self.w, self.h = w, h
        self.neck = h // 2
        self.cx = w // 2
        self.rng = np.random.default_rng(seed)
        self.half_width = self._shape()
        inside = np.zeros((h, w), dtype=bool)
        for r in range(h):
            hw = self.half_width[r]
            if hw >= 0:
                inside[r, self.cx - hw:self.cx + hw + 1] = True
        inside[self.neck, :] = False  # 목 칸은 막고, 모래는 아래 tick 에서 직접 옮김
        self.inside = inside
        self.grid = np.where(inside, EMPTY, WALL).astype(np.int8)
        self.fill = fill
        self.total = 0      # 이번 단계에서 흘려야 할 모래알 수
        self.passed = 0     # 목을 통과한 수
        self._dir = 1
        self.reset()

    def _shape(self) -> list[int]:
        """행마다 안쪽 반폭(-1 = 유리 밖). 목 근처는 좁고 위아래로 갈수록 둥글게 넓어진다."""
        max_hw = self.w // 2 - 1
        out = []
        for r in range(self.h):
            if r == 0 or r == self.h - 1:
                out.append(-1)  # 위아래 뚜껑
                continue
            d = abs(r - self.neck)
            far = (self.h // 2) - d  # 뚜껑까지 남은 행 수
            hw = min(max_hw, int(0.5 + (d - 1) * 0.95))  # 목 바로 위·아래는 한 칸
            if far < 4:  # 뚜껑 쪽 모서리를 살짝 둥글게
                hw = min(hw, max_hw - (4 - far))
            out.append(max(0, hw))
        return out

    # --- 상태 ---------------------------------------------------------------
    def reset(self) -> None:
        """위 칸에 모래를 채움 (아래쪽부터 fill 비율만큼)."""
        g = np.where(self.inside, EMPTY, WALL).astype(np.int8)
        top_cells = [(r, c) for r in range(self.neck - 1, 0, -1) for c in range(self.w) if self.inside[r, c]]
        n = int(len(top_cells) * self.fill)
        for r, c in top_cells[:n]:
            g[r, c] = 1 + int(self.rng.integers(0, 4))  # 1~4 = 모래 색 4가지 (질감)
        self.grid = g
        self.total = n
        self.passed = 0

    def flip(self) -> None:
        """모래시계를 180° 뒤집음. 아래에 쌓인 모래가 위로 가서 다시 흐른다."""
        self.grid = self.grid[::-1, ::-1].copy()
        self.total = int((self.grid[: self.neck] > 0).sum())
        self.passed = 0

    def top_count(self) -> int:
        return int((self.grid[: self.neck] > 0).sum())

    # --- 시뮬레이션 -----------------------------------------------------------
    def step(self, frac: float, substeps: int = 2) -> bool:
        """frac = 이번 단계에서 흐른 시간 비율(0~1). 모래가 하나라도 움직였으면 True."""
        target = int(self.total * max(0.0, min(1.0, frac)))
        moved = False
        g = self.grid
        n, c = self.neck, self.cx
        for _ in range(substeps):
            # 1) 목 통과: 목 바로 위 알을 목 바로 아래로 (아래가 비어 있을 때만, 한 번에 한 알)
            if self.passed < target and g[n - 1, c] > 0 and g[n + 1, c] == EMPTY:
                g[n + 1, c] = g[n - 1, c]
                g[n - 1, c] = EMPTY
                self.passed += 1
                moved = True
            # 2) 바로 아래로 떨어짐
            sand = g > 0
            empty = g == EMPTY
            mv = sand[:-1] & empty[1:]
            if mv.any():
                src = g[:-1][mv]
                g[:-1][mv] = EMPTY
                g[1:][mv] = src
                moved = True
            # 3) 대각선 아래로 미끄러짐 (방향은 매번 번갈아 → 한 칸에 두 알이 겹치지 않음, 약간의 무작위)
            sand = g > 0
            empty = g == EMPTY
            luck = self.rng.random((self.h - 1, self.w - 1)) < 0.85
            if self._dir > 0:   # (r, c) → (r+1, c+1)
                mv = sand[:-1, :-1] & empty[1:, 1:] & luck
                if mv.any():
                    src = g[:-1, :-1][mv]
                    g[:-1, :-1][mv] = EMPTY
                    g[1:, 1:][mv] = src
                    moved = True
            else:               # (r, c) → (r+1, c-1)
                mv = sand[:-1, 1:] & empty[1:, :-1] & luck
                if mv.any():
                    src = g[:-1, 1:][mv]
                    g[:-1, 1:][mv] = EMPTY
                    g[1:, :-1][mv] = src
                    moved = True
            self._dir = -self._dir
        return moved

    def rgba(self, palette: np.ndarray) -> np.ndarray:
        """palette[0] = 빈칸/벽(투명), palette[1..4] = 모래 색 → (h, w, 4) uint8."""
        return palette[np.clip(self.grid, 0, len(palette) - 1)]
