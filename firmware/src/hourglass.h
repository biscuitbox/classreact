// 도트 모래시계 (PC 앱 classreact/hourglass.py 와 같은 규칙)
// 칸 하나 = 모래알 하나. 아래로 떨어지고, 막히면 대각선으로 미끄러져 쌓임.
// 가운데 목은 막혀 있고, 흐른 시간 비율만큼만 한 알씩 통과 → 위 칸이 비는 속도 = 남은 시간.
#pragma once
#include <Arduino_GFX_Library.h>
#include <stdint.h>

namespace hourglass {

const int W = 41, H = 67;  // 리모컨 화면 높이에 맞춤 (PC 는 41x71)

void reset();              // 위 칸에 모래 채움
void flip();               // 180° 뒤집기
bool step(float frac);     // frac = 이번 단계 경과 비율(0~1). 모래가 움직였으면 true
void setBreak(bool b);     // 휴식(초록) / 집중(주황) 색

// (x, y) 왼쪽 위에 칸 크기 k 로 그림. full=true 면 유리·받침까지 다시, 아니면 바뀐 칸만
void draw(Arduino_GFX *gfx, int x, int y, int k, bool full, uint16_t bg);
int pixelW(int k);
int pixelH(int k);

}  // namespace hourglass
