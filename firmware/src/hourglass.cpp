#include "hourglass.h"

#include <Arduino.h>
#include <string.h>

namespace hourglass {
namespace {

const int8_t WALL = -1, EMPTY = 0;
const int NECK = H / 2, CX = W / 2;

int8_t grid[H][W];
int8_t shown[H][W];       // 마지막으로 그린 상태 (바뀐 칸만 다시 그리기)
int8_t halfW[H];          // 행마다 안쪽 반폭 (-1 = 뚜껑)
int total = 0, passed = 0;
bool dirRight = true;
bool isBreak = false;
int lastX = -1, lastY = -1, lastK = 0;

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
const uint16_t FOCUS_COLORS[4] = {RGB(250, 196, 90), RGB(240, 176, 70), RGB(255, 214, 120), RGB(226, 160, 60)};
const uint16_t BREAK_COLORS[4] = {RGB(110, 210, 150), RGB(90, 190, 130), RGB(140, 225, 170), RGB(80, 175, 120)};
const uint16_t GLASS = RGB(200, 210, 235);
const uint16_t GLASS_FILL = RGB(44, 48, 62);
const uint16_t WOOD = RGB(150, 105, 70);

void buildShape() {
  const int maxHw = W / 2 - 1;
  for (int r = 0; r < H; r++) {
    if (r == 0 || r == H - 1) { halfW[r] = -1; continue; }
    int d = abs(r - NECK);
    int far = H / 2 - d;
    int hw = (int)(0.5f + (d - 1) * 0.95f);  // 목 바로 위·아래는 한 칸 (3칸이면 옆 알이 걸려 멈춤)
    if (hw > maxHw) hw = maxHw;
    if (far < 4 && hw > maxHw - (4 - far)) hw = maxHw - (4 - far);
    halfW[r] = hw < 0 ? 0 : hw;
  }
}

bool inside(int r, int c) {
  if (r == NECK || halfW[r] < 0) return false;
  return abs(c - CX) <= halfW[r];
}

}  // namespace

void reset() {
  static bool shaped = false;
  if (!shaped) { buildShape(); shaped = true; }
  int cells = 0;
  for (int r = 0; r < H; r++)
    for (int c = 0; c < W; c++) {
      grid[r][c] = inside(r, c) ? EMPTY : WALL;
      if (r < NECK && grid[r][c] == EMPTY) cells++;
    }
  int n = cells * 62 / 100;
  total = n;
  passed = 0;
  for (int r = NECK - 1; r > 0 && n > 0; r--)  // 목 쪽(아래)부터 채움
    for (int c = 0; c < W && n > 0; c++)
      if (grid[r][c] == EMPTY) { grid[r][c] = 1 + (int8_t)random(4); n--; }
}

void flip() {
  for (int r = 0; r < H / 2 + 1; r++)
    for (int c = 0; c < W; c++) {
      int r2 = H - 1 - r, c2 = W - 1 - c;
      if (r > r2 || (r == r2 && c >= c2)) continue;
      int8_t t = grid[r][c];
      grid[r][c] = grid[r2][c2];
      grid[r2][c2] = t;
    }
  total = 0;
  for (int r = 0; r < NECK; r++)
    for (int c = 0; c < W; c++)
      if (grid[r][c] > 0) total++;
  passed = 0;
  lastK = 0;  // 다음 그리기는 전체
}

void setBreak(bool b) {
  if (b != isBreak) { isBreak = b; lastK = 0; }
}

bool step(float frac) {
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  int target = (int)(total * frac);
  bool moved = false;
  // 1) 목 통과: 바로 위 알을 바로 아래로 (한 번에 한 알)
  if (passed < target && grid[NECK - 1][CX] > 0 && grid[NECK + 1][CX] == EMPTY) {
    grid[NECK + 1][CX] = grid[NECK - 1][CX];
    grid[NECK - 1][CX] = EMPTY;
    passed++;
    moved = true;
  }
  // 2) 아래로: 아래 행부터 처리하면 한 번에 한 칸씩만 떨어짐
  for (int r = H - 2; r >= 0; r--)
    for (int c = 0; c < W; c++)
      if (grid[r][c] > 0 && grid[r + 1][c] == EMPTY) {
        grid[r + 1][c] = grid[r][c];
        grid[r][c] = EMPTY;
        moved = true;
      }
  // 3) 대각선 아래로 (방향은 매번 번갈아, 약간 무작위)
  int dc = dirRight ? 1 : -1;
  for (int r = H - 2; r >= 0; r--)
    for (int i = 0; i < W; i++) {
      int c = dirRight ? W - 1 - i : i;  // 이동 방향 쪽부터 처리 → 한 번에 두 칸 이동 방지
      int c2 = c + dc;
      if (c2 < 0 || c2 >= W) continue;
      if (grid[r][c] > 0 && grid[r + 1][c] != EMPTY && grid[r + 1][c2] == EMPTY && random(100) < 85) {
        grid[r + 1][c2] = grid[r][c];
        grid[r][c] = EMPTY;
        moved = true;
      }
    }
  dirRight = !dirRight;
  return moved;
}

int pixelW(int k) { return W * k; }
int pixelH(int k) { return H * k; }

void draw(Arduino_GFX *gfx, int x0, int y0, int k, bool full, uint16_t bg) {
  if (k != lastK || x0 != lastX || y0 != lastY) full = true;
  const uint16_t *pal = isBreak ? BREAK_COLORS : FOCUS_COLORS;
  int dot = k >= 3 ? k - 1 : k;  // 칸 사이 1px 틈 → 도트 느낌
  if (full) {
    gfx->fillRect(x0 - k, y0 - k, (W + 2) * k, (H + 2) * k, bg);
    // 유리 안쪽 바탕 + 윤곽
    for (int r = 1; r < H - 1; r++) {
      int hw = r == NECK ? 0 : halfW[r];
      gfx->fillRect(x0 + (CX - hw) * k, y0 + r * k, (2 * hw + 1) * k, k, GLASS_FILL);
    }
    for (int r = 1; r < H - 1; r++) {
      int hw = r == NECK ? 0 : halfW[r];
      int hwN = (r + 1 < H - 1) ? (r + 1 == NECK ? 0 : halfW[r + 1]) : hw;
      int lx = x0 + (CX - hw) * k - 1, rx = x0 + (CX + hw + 1) * k;
      int lxN = x0 + (CX - hwN) * k - 1, rxN = x0 + (CX + hwN + 1) * k;
      gfx->drawLine(lx, y0 + r * k, lxN, y0 + (r + 1) * k, GLASS);
      gfx->drawLine(rx, y0 + r * k, rxN, y0 + (r + 1) * k, GLASS);
    }
    gfx->fillRoundRect(x0 - k, y0, (W + 2) * k, k + 1, 2, WOOD);
    gfx->fillRoundRect(x0 - k, y0 + (H - 1) * k, (W + 2) * k, k + 1, 2, WOOD);
    memset(shown, 0, sizeof(shown));
  }
  for (int r = 1; r < H - 1; r++)
    for (int c = 0; c < W; c++) {
      int8_t v = grid[r][c];
      if (v < 0) continue;
      if (!full && v == shown[r][c]) continue;
      if (full && v == EMPTY) { shown[r][c] = v; continue; }
      gfx->fillRect(x0 + c * k, y0 + r * k, dot, dot, v > 0 ? pal[(v - 1) & 3] : GLASS_FILL);
      shown[r][c] = v;
    }
  lastX = x0;
  lastY = y0;
  lastK = k;
}

}  // namespace hourglass
