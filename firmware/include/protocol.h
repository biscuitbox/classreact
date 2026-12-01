// 리모컨 → PC 키 프로토콜 (PC 앱 classreact/protocol.py 와 동일하게 유지)
//
//   Fn (F13~F16)            반응 1~4
//   Shift + Fn (F13~F16)    반응 1~4 "길게 누르기" (크게 + 색종이)
//   Ctrl + F13~F24          도구 12개 (ToolCmd 순서)
//   F17~F24                 추가 도구 0~7  (ExtraCmd 순서)
//   Shift + F17~F24         추가 도구 8~15
//   Ctrl + Shift + F13~F18  모둠 1~6  +1
//   Ctrl + Shift + F19~F24  모둠 1~6  -1
//
// 발표(프레젠터) 버튼은 PageUp/PageDown·F5·B/W·Ctrl+L 같은 일반 키를 그대로 보내므로
// PC 앱이 아니라 앞에 떠 있는 PowerPoint 가 받는다. 소리 -/+/음소거는 소비자 제어(Consumer) 리포트.
#pragma once
#include <stdint.h>

// HID 키보드 usage ID
#define HID_F13 0x68   // F13..F24 = 0x68..0x73
#define HID_F17 0x6C

#define MOD_NONE   0x00
#define MOD_LCTRL  0x01
#define MOD_LSHIFT 0x02
#define MOD_LALT   0x04

// 일반 키 (발표 탭)
#define KEY_A      0x04
#define KEY_B      0x05
#define KEY_E      0x08
#define KEY_H      0x0B
#define KEY_L      0x0F
#define KEY_P      0x13
#define KEY_W      0x1A
#define KEY_1      0x1E   // 1..9 = 0x1E..0x26
#define KEY_0      0x27
#define KEY_ENTER  0x28
#define KEY_ESC    0x29
#define KEY_F5     0x3E
#define KEY_PGUP   0x4B
#define KEY_PGDN   0x4E

// 소비자 제어 usage (Consumer Page 0x0C)
#define CC_MUTE    0xE2
#define CC_VOL_UP  0xE9
#define CC_VOL_DN  0xEA

#define REACTION_MAX 4

struct KeyCmd { uint8_t mod; uint8_t key; };

static inline KeyCmd cmdReaction(uint8_t idx)     { return { MOD_NONE,   (uint8_t)(HID_F13 + idx) }; }  // idx 0..3
static inline KeyCmd cmdReactionLong(uint8_t idx) { return { MOD_LSHIFT, (uint8_t)(HID_F13 + idx) }; }
static inline KeyCmd cmdTool(uint8_t n)           { return { MOD_LCTRL,  (uint8_t)(HID_F13 + n) }; }    // n 0..11
static inline KeyCmd cmdExtra(uint8_t n)          { return { (uint8_t)(n >= 8 ? MOD_LSHIFT : MOD_NONE), (uint8_t)(HID_F17 + (n & 7)) }; }
static inline KeyCmd cmdTeamPlus(uint8_t t)       { return { (uint8_t)(MOD_LCTRL | MOD_LSHIFT), (uint8_t)(HID_F13 + t) }; }
static inline KeyCmd cmdTeamMinus(uint8_t t)      { return { (uint8_t)(MOD_LCTRL | MOD_LSHIFT), (uint8_t)(HID_F13 + 6 + t) }; }

// protocol.py TOOLS 순서
enum ToolCmd : uint8_t {
  TOOL_COMBO = 0, TOOL_ROULETTE, TOOL_TIMER1, TOOL_TIMER3, TOOL_TIMER_OFF,
  TOOL_QUIET, TOOL_DISMISS, TOOL_SCOREBOARD, TOOL_SCORE_RESET, TOOL_STATS, TOOL_SEASON, TOOL_CAPTION
};

// protocol.py EXTRA_TOOLS 순서
enum ExtraCmd : uint8_t {
  EX_ATTENTION = 0, EX_OX_COUNT, EX_OX_O, EX_OX_X, EX_SPOTLIGHT, EX_QR, EX_BGM, EX_NOISE,
  EX_NOISE_MODE, EX_TIMER5, EX_TIMER10, EX_TIMER_PLUS, EX_TIMER_MINUS, EX_TIMER_PAUSE, EX_STUDY, EX_STUDY_STOP
};
