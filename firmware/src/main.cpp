// ClassReact 리모컨 — Guition JC4827W543 (ESP32-S3 + 4.3" 터치)
// 터치 타일을 누르면 BLE 키보드로 F13~F24(+Ctrl/Shift) 키나 발표용 키를 노트북에 보냅니다.
//
// 탭: ★(즐겨찾기) / 반응 / 도구 / 시간 / 발표 / 모둠   (+ 설정, 번호 이동, 배터리 점검, 공부 타이머 크게,
//      탁상시계, Wi-Fi 설정, 날씨 지역 화면)
// 모든 버튼은 ITEMS 표의 "항목" 하나 → 즐겨찾기는 항목 번호만 저장(NVS "favs").
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Preferences.h>
#include <TAMC_GT911.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include "ble_keyboard.h"
#include "config.h"
#include "hourglass.h"
#include "netclock.h"
#include "labels.h"
#define NO_LABEL 0xFFFF
#include "protocol.h"

// ---------------------------------------------------------------------------
// 하드웨어 객체
// ---------------------------------------------------------------------------
Arduino_DataBus *bus = new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_D0,
                                             PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3);
Arduino_GFX *gfx = new Arduino_NV3041A(bus, GFX_NOT_DEFINED, LCD_ROTATION, LCD_IPS);
TAMC_GT911 touch(PIN_TOUCH_SDA, PIN_TOUCH_SCL, PIN_TOUCH_INT, PIN_TOUCH_RST, LCD_W, LCD_H);

// ---------------------------------------------------------------------------
// 색상 (RGB565)
// ---------------------------------------------------------------------------
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
// 화면 모양(설정 → 화면 모양, NVS "theme"): 0 어둡게 / 1 밝게. 아래 변수들은 applyTheme() 가 바꿈
uint16_t C_BG = RGB(18, 20, 28);         // 바탕
uint16_t C_BAR = RGB(34, 38, 52);        // 위 탭 줄·제목 줄
uint16_t C_INK = RGB(255, 255, 255);     // 바탕 위 글자
uint16_t C_DIM_TEXT = RGB(150, 156, 175);
uint16_t C_PRESSED = RGB(255, 255, 255); // 누른 타일
uint16_t C_PRESSED_FG = RGB(18, 20, 28);
uint16_t C_PANEL = RGB(26, 30, 42);      // 시간 탭 오른쪽 칸
uint16_t C_ACCENT = RGB(255, 205, 40);   // 알림 글자
const uint16_t C_TAB_ON = RGB(74, 98, 220);
const uint16_t C_TEXT = RGB(255, 255, 255);  // 색 타일 위 글자 (항상 흰색)
const uint16_t C_DARK = RGB(18, 20, 28);     // 밝은 키·노란 칸 위 글자 (항상 검정)
const uint16_t C_LONG = RGB(255, 205, 40);
const uint16_t C_OK = RGB(60, 210, 110);
const uint16_t C_WAIT = RGB(140, 140, 150);
const uint16_t C_WARN = RGB(255, 90, 80);
const uint16_t C_STAR = RGB(255, 214, 10);
uint16_t C_FOCUS = RGB(255, 196, 90);
uint16_t C_BREAK = RGB(110, 210, 150);
uint8_t uiTheme = 0;

void applyTheme(uint8_t t) {
  uiTheme = t & 1;
  if (uiTheme) {  // 밝게
    C_BG = RGB(236, 238, 244); C_BAR = RGB(212, 216, 228); C_INK = RGB(24, 26, 36);
    C_DIM_TEXT = RGB(92, 98, 116); C_PRESSED = RGB(40, 44, 60); C_PRESSED_FG = RGB(255, 255, 255);
    C_PANEL = RGB(218, 222, 234); C_ACCENT = RGB(196, 118, 0);
    C_FOCUS = RGB(214, 120, 0); C_BREAK = RGB(30, 150, 80);
  } else {        // 어둡게
    C_BG = RGB(18, 20, 28); C_BAR = RGB(34, 38, 52); C_INK = RGB(255, 255, 255);
    C_DIM_TEXT = RGB(150, 156, 175); C_PRESSED = RGB(255, 255, 255); C_PRESSED_FG = RGB(18, 20, 28);
    C_PANEL = RGB(26, 30, 42); C_ACCENT = RGB(255, 205, 40);
    C_FOCUS = RGB(255, 196, 90); C_BREAK = RGB(110, 210, 150);
  }
}

const uint16_t TONE_COLOR[4] = {
  RGB(36, 150, 90),   // 칭찬
  RGB(220, 120, 40),  // 다시 생각
  RGB(130, 80, 200),  // 자막
  RGB(40, 120, 200),  // 재미/수업
};
const uint16_t TOOL_COLOR = RGB(60, 70, 100);
const uint16_t TOOL2_COLOR = RGB(70, 60, 110);
const uint16_t TIME_COLOR = RGB(30, 120, 130);
const uint16_t STUDY_COLOR = RGB(170, 110, 30);
const uint16_t PRES_BIG = RGB(74, 98, 220);
const uint16_t PRES_COLOR = RGB(52, 60, 86);
const uint16_t PRES_PEN = RGB(90, 60, 120);
const uint16_t TEAM_COLOR[6] = {RGB(210, 70, 70),  RGB(220, 140, 30), RGB(60, 160, 80),
                                RGB(50, 130, 210), RGB(140, 80, 200), RGB(200, 80, 150)};

// ---------------------------------------------------------------------------
// 항목 표 (순서 = 즐겨찾기에 저장되는 번호 → 새 항목은 맨 뒤에만 추가할 것)
// ---------------------------------------------------------------------------
enum Act : uint8_t { A_REACT, A_TOOL, A_EXTRA, A_TEAM, A_KEY, A_CONS, A_GOTO, A_CLOCK, A_SLEEP };
struct Item {
  Act act;
  uint8_t arg;     // 반응 번호 / ToolCmd / ExtraCmd / 모둠 번호 / 소비자 usage
  uint8_t mod;     // A_KEY: 수정키
  uint8_t key;     // A_KEY: 키
  uint16_t label;
  uint16_t color;
};

enum ItemId : uint8_t {
  I_R1, I_R2, I_R3, I_R4, I_COMBO, I_STATS, I_SEASON, I_CAPTION,
  I_ROULETTE, I_ATTN, I_QUIET, I_DISMISS, I_OX_COUNT, I_OX_O, I_OX_X, I_SPOT, I_QR, I_BGM, I_NOISE, I_NOISE_MODE,
  I_T1, I_T3, I_T5, I_T10, I_TPLUS, I_TMINUS, I_TPAUSE, I_TOFF, I_STUDY, I_STUDY_STOP,
  I_P_PREV, I_P_NEXT, I_P_START, I_P_HERE, I_P_END, I_P_GOTO, I_P_BLACK, I_P_WHITE,
  I_P_LASER, I_P_PEN, I_P_ERASER, I_P_CLEAR, I_P_ARROW, I_P_CURSOR, I_P_VIDEO, I_P_VOLDN, I_P_MUTE, I_P_VOLUP,
  I_G1, I_G2, I_G3, I_G4, I_G5, I_G6, I_SCOREBOARD, I_SCORE_RESET,
  I_CLOCK,  // v0.7
  I_SLEEP,  // v0.8
  I_COUNT
};

const Item ITEMS[I_COUNT] = {
  // 반응 탭
  {A_REACT, 0, 0, 0, L_R1, TONE_COLOR[REACTION_TONE[0]]},
  {A_REACT, 1, 0, 0, L_R2, TONE_COLOR[REACTION_TONE[1]]},
  {A_REACT, 2, 0, 0, L_R3, TONE_COLOR[REACTION_TONE[2]]},
  {A_REACT, 3, 0, 0, L_R4, TONE_COLOR[REACTION_TONE[3]]},
  {A_TOOL, TOOL_COMBO, 0, 0, L_T_COMBO, C_WARN},
  {A_TOOL, TOOL_STATS, 0, 0, L_T_STATS, TOOL_COLOR},
  {A_TOOL, TOOL_SEASON, 0, 0, L_T_SEASON, TOOL_COLOR},
  {A_TOOL, TOOL_CAPTION, 0, 0, L_T_CAPTION, TOOL_COLOR},
  // 도구 탭
  {A_TOOL, TOOL_ROULETTE, 0, 0, L_T_ROULETTE, TOOL_COLOR},
  {A_EXTRA, EX_ATTENTION, 0, 0, L_T_ATTN, RGB(200, 150, 20)},
  {A_TOOL, TOOL_QUIET, 0, 0, L_T_QUIET, TOOL_COLOR},
  {A_TOOL, TOOL_DISMISS, 0, 0, L_T_DISMISS, RGB(90, 96, 120)},
  {A_EXTRA, EX_OX_COUNT, 0, 0, L_T_OX_COUNT, TOOL2_COLOR},
  {A_EXTRA, EX_OX_O, 0, 0, L_T_OX_O, RGB(40, 140, 80)},
  {A_EXTRA, EX_OX_X, 0, 0, L_T_OX_X, RGB(180, 60, 60)},
  {A_EXTRA, EX_SPOTLIGHT, 0, 0, L_T_SPOT, TOOL2_COLOR},
  {A_EXTRA, EX_QR, 0, 0, L_T_QR, TOOL2_COLOR},
  {A_EXTRA, EX_BGM, 0, 0, L_T_BGM, TOOL2_COLOR},
  {A_EXTRA, EX_NOISE, 0, 0, L_T_NOISE, TOOL_COLOR},
  {A_EXTRA, EX_NOISE_MODE, 0, 0, L_T_NOISE_MODE, TOOL_COLOR},
  // 시간 탭
  {A_TOOL, TOOL_TIMER1, 0, 0, L_TM_1, TIME_COLOR},
  {A_TOOL, TOOL_TIMER3, 0, 0, L_TM_3, TIME_COLOR},
  {A_EXTRA, EX_TIMER5, 0, 0, L_TM_5, TIME_COLOR},
  {A_EXTRA, EX_TIMER10, 0, 0, L_TM_10, TIME_COLOR},
  {A_EXTRA, EX_TIMER_PLUS, 0, 0, L_TM_PLUS, TOOL_COLOR},
  {A_EXTRA, EX_TIMER_MINUS, 0, 0, L_TM_MINUS, TOOL_COLOR},
  {A_EXTRA, EX_TIMER_PAUSE, 0, 0, L_TM_PAUSE, TOOL_COLOR},
  {A_TOOL, TOOL_TIMER_OFF, 0, 0, L_TM_OFF, RGB(90, 96, 120)},
  {A_EXTRA, EX_STUDY, 0, 0, L_ST_STUDY, STUDY_COLOR},
  {A_EXTRA, EX_STUDY_STOP, 0, 0, L_ST_STOP, RGB(110, 80, 40)},
  // 발표 탭 (PowerPoint 슬라이드 쇼)
  {A_KEY, 0, MOD_NONE, KEY_PGUP, L_P_PREV, PRES_BIG},
  {A_KEY, 0, MOD_NONE, KEY_PGDN, L_P_NEXT, PRES_BIG},
  {A_KEY, 0, MOD_NONE, KEY_F5, L_P_START, PRES_COLOR},
  {A_KEY, 0, MOD_LSHIFT, KEY_F5, L_P_HERE, PRES_COLOR},
  {A_KEY, 0, MOD_NONE, KEY_ESC, L_P_END, PRES_COLOR},
  {A_GOTO, 0, 0, 0, L_P_GOTO, PRES_COLOR},
  {A_KEY, 0, MOD_NONE, KEY_B, L_P_BLACK, RGB(30, 30, 36)},
  {A_KEY, 0, MOD_NONE, KEY_W, L_P_WHITE, RGB(120, 124, 136)},
  {A_KEY, 0, MOD_LCTRL, KEY_L, L_P_LASER, RGB(170, 50, 60)},
  {A_KEY, 0, MOD_LCTRL, KEY_P, L_P_PEN, PRES_PEN},
  {A_KEY, 0, MOD_LCTRL, KEY_E, L_P_ERASER, PRES_PEN},
  {A_KEY, 0, MOD_NONE, KEY_E, L_P_CLEAR, PRES_PEN},
  {A_KEY, 0, MOD_LCTRL, KEY_A, L_P_ARROW, PRES_COLOR},
  {A_KEY, 0, MOD_LCTRL, KEY_H, L_P_CURSOR, PRES_COLOR},
  {A_KEY, 0, MOD_LALT, KEY_P, L_P_VIDEO, PRES_COLOR},
  {A_CONS, CC_VOL_DN, 0, 0, L_P_VOLDN, TIME_COLOR},
  {A_CONS, CC_MUTE, 0, 0, L_P_MUTE, TIME_COLOR},
  {A_CONS, CC_VOL_UP, 0, 0, L_P_VOLUP, TIME_COLOR},
  // 모둠 탭
  {A_TEAM, 0, 0, 0, L_G1, TEAM_COLOR[0]},
  {A_TEAM, 1, 0, 0, L_G2, TEAM_COLOR[1]},
  {A_TEAM, 2, 0, 0, L_G3, TEAM_COLOR[2]},
  {A_TEAM, 3, 0, 0, L_G4, TEAM_COLOR[3]},
  {A_TEAM, 4, 0, 0, L_G5, TEAM_COLOR[4]},
  {A_TEAM, 5, 0, 0, L_G6, TEAM_COLOR[5]},
  {A_TOOL, TOOL_SCOREBOARD, 0, 0, L_T_SCOREBOARD, TOOL_COLOR},
  {A_TOOL, TOOL_SCORE_RESET, 0, 0, L_T_RESET, TOOL_COLOR},
  // v0.7
  {A_CLOCK, 0, 0, 0, L_TM_CLOCK, RGB(60, 90, 140)},
  // v0.8
  {A_SLEEP, 0, 0, 0, L_T_SLEEP, RGB(50, 54, 70)},
};

// 탭별 항목 (발표·시간 탭은 배치가 달라 아래에서 따로 처리)
const uint8_t REACT_PAGE[] = {I_R1, I_R2, I_R3, I_R4, I_COMBO, I_STATS, I_SEASON, I_CAPTION};
const uint8_t TOOLS_PAGE[] = {I_ROULETTE, I_ATTN, I_QUIET, I_DISMISS, I_OX_COUNT, I_OX_O,
                              I_OX_X, I_SPOT, I_QR, I_BGM, I_NOISE, I_NOISE_MODE};
const uint8_t TIME_PAGE[] = {I_T1, I_T3, I_T5, I_T10, I_TPLUS, I_TMINUS, I_TPAUSE, I_TOFF, I_STUDY, I_STUDY_STOP,
                             I_CLOCK, I_SLEEP};
const uint8_t PRES_SMALL[] = {I_P_START, I_P_HERE, I_P_END, I_P_GOTO, I_P_BLACK, I_P_WHITE, I_P_LASER, I_P_PEN,
                              I_P_ERASER, I_P_CLEAR, I_P_ARROW, I_P_CURSOR, I_P_VIDEO, I_P_VOLDN, I_P_MUTE, I_P_VOLUP};
const uint8_t TEAMS_PAGE[] = {I_G1, I_G2, I_G3, I_G4, I_G5, I_G6, I_SCOREBOARD, I_SCORE_RESET};

// ---------------------------------------------------------------------------
// 화면 배치
// ---------------------------------------------------------------------------
const int BAR_H = 36;
// 아래 안내 줄은 위 탭 줄과 같은 높이 → 오른쪽 위 "설정" 칸을 180° 돌린 자리(왼쪽 아래)가 버튼과 겹치지 않음
const int HINT_Y = LCD_H - BAR_H;
const int CONTENT_Y = BAR_H + 4;
const int CONTENT_H = HINT_Y - CONTENT_Y - 2;
const int GAP = 4;
const int TAB_COUNT = 6;
const int TAB_W = 56;
const int STATUS_X = 4 + TAB_COUNT * TAB_W;
const int HINT_X = LCD_W - STATUS_X + 6;    // 안내 글자 시작 (왼쪽 아래 = 뒤집힌 설정 칸이라 비워 둠)
const int FAVBTN_W = 78;
const int MAX_FAVS = 12;

// 설정 진입 칸 = 위 오른쪽 상태 칸. 터치가 뒤집혀 있으면 같은 손가락이 왼쪽 아래로 읽히므로 그쪽도 인정
bool inSettingsZone(int x, int y) {
  return (x >= STATUS_X && y < BAR_H) || (x < LCD_W - STATUS_X && y >= LCD_H - BAR_H);
}

enum Page : uint8_t {
  PAGE_FAV, PAGE_REACT, PAGE_TOOLS, PAGE_TIME, PAGE_PRES, PAGE_TEAMS,  // 탭 순서
  PAGE_SETTINGS, PAGE_NUMPAD, PAGE_BATPROBE, PAGE_STUDY, PAGE_CLOCK, PAGE_WIFI, PAGE_CITY,
  PAGE_KEYBOARD, PAGE_CLOCKSET, PAGE_CLOCKMENU, PAGE_CLOCKDIR, PAGE_WIFISCAN
};
const uint16_t TAB_LABEL[TAB_COUNT] = {L_TAB_FAV, L_TAB_REACT, L_TAB_TOOLS, L_TAB_TIME, L_TAB_PRES, L_TAB_TEAMS};
bool isTabPage(Page p) { return p <= PAGE_TEAMS; }

enum Kind : uint8_t { K_TAB, K_ITEM, K_SET, K_NUM, K_FAVBTN, K_PANEL, K_WIFI, K_CITY, K_SCAN, K_KEY, K_CSET, K_MENU };
enum SetCmd : uint8_t { SET_FLIP, SET_EXIT, SET_BRIGHT, SET_DIM, SET_BT, SET_BAT, SET_WIFI, SET_CITY, SET_THEME };
// 와이파이·날씨 화면 / 와이파이 고르기 화면 버튼 (20~22 = 저장된 와이파이 지우기)
enum WifiCmd : uint8_t { WF_ADD, WF_LOC, WF_SYNC, WF_CLOCKSET, WF_BACK, WF_RESCAN, WF_MANUAL, WF_SCANCANCEL, WF_DEL = 20 };
enum KeyCmdId : uint8_t { KK_SHIFT = 40, KK_SYM, KK_SPACE, KK_BKSP, KK_CANCEL, KK_CONNECT };
enum CsetCmd : uint8_t { CS_NET_BTN = 10, CS_SAVE_BTN, CS_CANCEL_BTN };  // 0~4 = 년월일시분 +, 5~9 = -
enum MenuCmd : uint8_t { MN_SET, MN_WIFI, MN_THEME, MN_SEC, MN_DIR, MN_CLOSE, MN_EXIT,
                         SM_TOGGLE = 20, SM_RESTART, SM_P25, SM_P50, SM_P15, SM_ADD5, SM_DIR, SM_CLOSE, SM_EXIT };
enum NumKey : uint8_t { NK_DEL = 10, NK_GO, NK_CANCEL };

struct Target {
  int16_t x, y, w, h;
  Kind kind;
  uint8_t idx;     // 탭 번호 / 항목 번호 / SetCmd / 숫자 키
};

Target targets[64];  // 화면 키보드 = 46개
uint8_t targetCount = 0;
Page page = PAGE_REACT;
Page returnPage = PAGE_REACT;    // 설정·번호 이동에서 돌아갈 탭

// ---------------------------------------------------------------------------
// 상태
// ---------------------------------------------------------------------------
Preferences prefs;
bool lastConnected = false;
uint32_t lastActivity = 0;
bool dimmed = false;
bool touchFlip = false;   // 터치 180° 뒤집기 (설정 화면, NVS "flip")
uint8_t brightIdx = 2;    // BL_LEVELS 번호 (NVS "bright")
uint8_t dimIdx = 0;       // DIM_OPTIONS_MS 번호 (NVS "dim")
uint8_t cityIdx = 0;      // CITIES 번호 (NVS "city")
uint8_t orient = 0;       // 시계·모래시계 화면 방향 0 기본 / 1 오른쪽 90° / 2 180° / 3 왼쪽 90° (NVS "orient")

// Wi-Fi 고르기 / 화면 키보드 / 시계 맞추기
const int WIFI_ROWS = 5;
char selSsid[33] = "";
char pwBuf[64] = "";
uint8_t kbMode = 0;       // 0 소문자 1 대문자 2 기호
bool kbForSsid = false;   // 직접 입력: 먼저 와이파이 이름, 다음 비밀번호
int8_t delArmed = -1;     // 저장된 와이파이 지우기: 한 번 더 누르면 지움
uint32_t delArmedAt = 0;
Page wifiBack = PAGE_SETTINGS;   // 와이파이·날씨 화면에서 나가면 돌아갈 곳
Page csetBack = PAGE_CLOCK;      // 시간 맞추기에서 나가면
Page cityBack = PAGE_SETTINGS;   // 날씨 위치에서 나가면
uint8_t clockTheme = 1;   // 시계 색 0 밝게(남색) / 1 어둡게(검정) — 전체 화면 모양을 따라감 (applyTheme)
bool clockSec = true;     // 초침 (NVS "csec")
int lastTouchX = 0, lastTouchY = 0;
// 시계·모래시계 화면 위에 뜨는 메뉴 (스터디패드처럼): 0 없음 / 1 시계 메뉴 / 2 공부 타이머 메뉴
uint8_t popup = 0;
uint32_t popupAt = 0;
bool popupTouch = false;
uint8_t studyOrient = 0;  // 모래시계 화면 방향 (NVS "sorient")
uint8_t dirFor = 0;       // 방향 바꾸기: 0 시계 / 1 모래시계
uint8_t studyFocusMin = POMO_FOCUS_MIN, studyBreakMin = POMO_BREAK_MIN;  // 리모컨에서 고른 공부 시간 (NVS "pomoF"/"pomoB")
uint32_t studyTotalMs = 1;  // 지금 단계 전체 길이 (+5분 하면 늘어남)
bool wifiTried = false;   // 이번에 키보드로 연결을 시도했는지 (결과 표시)
struct tm editTm;
bool standaloneTouch = false;  // 시계·모래시계 화면: 짧게/길게 구분
uint32_t repeatAt = 0;         // 시계 맞추기 +/- 길게 누르면 반복
uint32_t btArmUntil = 0;  // BT 기억 지우기: 3초 안에 한 번 더

uint8_t favs[MAX_FAVS];
uint8_t favCount = 0;
bool favEdit = false;

char numBuf[4] = "";      // 번호 이동 입력

bool touching = false;
bool touchConsumed = false;
bool fired = false;
int8_t downTarget = -1;
bool settingsHold = false;
uint32_t downAt = 0;

uint16_t toastA = NO_LABEL, toastB = NO_LABEL;
uint16_t toastColor = C_TEXT;
uint32_t toastUntil = 0;
bool toastShown = false;

// 배터리
int batMv = 0;
int batPct = -1;          // -1 = 모름
bool batCharging = false;
int batHist[30];          // 2초마다 → 60초 추세
uint8_t batHistN = 0, batHistI = 0;

// ---------------------------------------------------------------------------
// 남은 시간 (PC 타이머와 같은 규칙으로 리모컨이 따로 셈 — 화면 표시용)
// ---------------------------------------------------------------------------
struct Countdown {
  bool on = false, paused = false;
  uint32_t endAt = 0;
  int32_t pausedLeft = 0;
  int32_t leftMs() const {
    if (!on) return 0;
    return paused ? pausedLeft : (int32_t)(endAt - millis());
  }
  void start(uint32_t ms) { on = true; paused = false; endAt = millis() + ms; }
  void add(int32_t ms) {
    if (!on) return;
    int32_t l = leftMs() + ms;
    if (l < 1000) { on = false; return; }
    if (paused) pausedLeft = l; else endAt = millis() + l;
  }
  void togglePause() {
    if (!on) return;
    if (paused) { endAt = millis() + pausedLeft; paused = false; }
    else { pausedLeft = leftMs(); paused = true; }
  }
};
Countdown timer;
uint32_t timerDoneAt = 0;     // "끝!" 잠깐 표시
Countdown study;
bool studyFocus = true;
uint8_t studySets = 1;
int32_t shownTimerSec = -2, shownStudySec = -2;

// ---------------------------------------------------------------------------
// 그리기 도우미
// ---------------------------------------------------------------------------
void drawLabel(uint16_t id, int cx, int cy, uint16_t color) {
  if (id >= L_COUNT) return;
  const Label &l = LABELS[id];
  gfx->drawBitmap(cx - l.w / 2, cy - l.h / 2, l.data, l.w, l.h, color);
}

void drawLabelLeft(uint16_t id, int x, int cy, uint16_t color) {
  if (id >= L_COUNT) return;
  const Label &l = LABELS[id];
  gfx->drawBitmap(x, cy - l.h / 2, l.data, l.w, l.h, color);
}

// 기본 영문 글꼴(6x8 × size) 로 숫자·영문 쓰기. bg 를 주면 배경을 덮어 깜빡임 없이 갱신
void drawAscii(const char *s, int x, int cy, uint8_t size, uint16_t fg, int32_t bg = -1) {
  gfx->setTextSize(size);
  if (bg >= 0) gfx->setTextColor(fg, (uint16_t)bg); else gfx->setTextColor(fg);
  gfx->setCursor(x, cy - (size * 7) / 2);
  gfx->print(s);
}
int asciiW(const char *s, uint8_t size) { return (int)strlen(s) * 6 * size - size; }

void fmtTime(char *out, int32_t ms) {
  int32_t s = ms <= 0 ? 0 : (ms + 999) / 1000;
  snprintf(out, 8, "%02d:%02d", (int)(s / 60), (int)(s % 60));
}

void backlight(uint8_t level) { ledcWrite(0, level); }

// 시계·모래시계 화면만 사용자가 고른 방향으로 돌림 (나머지 화면은 항상 기본 방향)
uint8_t curRot = 255;
uint8_t pageOrient() { return page == PAGE_STUDY ? studyOrient : (page == PAGE_CLOCK ? orient : 0); }
void applyRot(bool standalone) {
  uint8_t r = (uint8_t)((LCD_ROTATION + (standalone ? pageOrient() : 0)) & 3);
  if (r != curRot) {
    gfx->setRotation(r);
    curRot = r;
  }
}
// 기본 방향 터치 좌표 → 지금 돌아간 화면 좌표 (Arduino_GFX setRotation 과 같은 규칙)
void toRot(int &x, int &y) {
  int px = x, py = y;
  switch (pageOrient()) {
    case 1: x = py; y = LCD_W - 1 - px; break;
    case 2: x = LCD_W - 1 - px; y = LCD_H - 1 - py; break;
    case 3: x = LCD_H - 1 - py; y = px; break;
  }
}

// NVS "theme": bit0 = 밝게, bit1 = 패널 색 반전 (2026-12-02: LCD_IPS false 인데 색이 반전돼 보인 적이 있어 설정에서 고르게 함)
bool lcdInvert = true;
uint8_t themeValue() { return uiTheme | (lcdInvert ? 2 : 0); }
void setTheme(uint8_t t, bool save = true) {
  applyTheme(t);
  lcdInvert = (t >> 1) & 1;
  clockTheme = uiTheme ? 0 : 1;  // 전체가 밝게면 시계도 밝게(남색 바탕·흰 판), 어둡게면 어둡게
  if (save) {
    prefs.putUChar("theme", themeValue());
    gfx->invertDisplay(lcdInvert);
  }
}

bool isFav(uint8_t item) {
  for (uint8_t i = 0; i < favCount; i++)
    if (favs[i] == item) return true;
  return false;
}

void drawStar(int x, int y) {  // 타일 오른쪽 위 ★ 표시
  gfx->fillCircle(x, y, 10, C_BG);
  drawLabel(L_STAR, x, y, C_STAR);
}

// 화면 키보드 글자 36개: 숫자 10 / 10 / 9 / 7 (스터디패드 키보드 배치)
char kbChar(uint8_t i) {
  static const char *LOWER = "1234567890qwertyuiopasdfghjklzxcvbnm";
  static const char *UPPER = "1234567890QWERTYUIOPASDFGHJKLZXCVBNM";
  static const char *SYM = "1234567890!@#$%^&*()-_=+[]{};:'\",.?/";
  const char *set = kbMode == 2 ? SYM : (kbMode == 1 ? UPPER : LOWER);
  return i < 36 ? set[i] : ' ';
}

void drawTarget(uint8_t i, uint8_t state /*0 보통 1 누름 2 길게*/) {
  const Target &t = targets[i];
  uint16_t fg = state ? C_PRESSED_FG : C_TEXT;
  switch (t.kind) {
    case K_TAB: {
      bool on = (t.idx == page);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 8, state ? C_PRESSED : (on ? C_TAB_ON : C_BAR));
      uint16_t c = state ? C_PRESSED_FG : (on ? C_TEXT : C_DIM_TEXT);
      if (t.idx == PAGE_FAV && !state) c = on ? C_STAR : RGB(200, 170, 60);
      drawLabel(TAB_LABEL[t.idx], t.x + t.w / 2, t.y + t.h / 2, c);
      return;
    }
    case K_FAVBTN:
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 8, state ? C_PRESSED : (favEdit ? C_STAR : C_BAR));
      drawLabel(favEdit ? L_FAV_DONE : L_FAV_EDIT, t.x + t.w / 2, t.y + t.h / 2,
                state ? C_PRESSED_FG : (favEdit ? C_DARK : C_STAR));
      return;
    case K_NUM: {
      uint16_t bg = t.idx == NK_GO ? C_TAB_ON : (t.idx >= NK_DEL ? TOOL_COLOR : PRES_COLOR);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 10, state ? C_PRESSED : bg);
      int cx = t.x + t.w / 2, cy = t.y + t.h / 2;
      if (t.idx < 10) {
        char d[2] = {(char)('0' + t.idx), 0};
        drawAscii(d, cx - asciiW(d, 4) / 2, cy, 4, fg);
      } else {
        drawLabel(t.idx == NK_DEL ? L_NP_DEL : (t.idx == NK_GO ? L_NP_GO : L_NP_CANCEL), cx, cy, fg);
      }
      return;
    }
    case K_SET: {
      uint16_t bg = t.idx == SET_FLIP ? C_TAB_ON : (t.idx == SET_BT ? RGB(120, 50, 50) : TOOL_COLOR);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 10, state ? C_PRESSED : bg);
      int cx = t.x + t.w / 2, cy = t.y + t.h / 2;
      uint16_t lab = L_SET_EXIT, val = NO_LABEL;
      switch (t.idx) {
        case SET_FLIP: lab = L_SET_FLIP; break;
        case SET_EXIT: lab = L_SET_EXIT; break;
        case SET_BRIGHT: lab = L_SET_BRIGHT; val = L_V_B1 + brightIdx; break;
        case SET_DIM: lab = L_SET_DIM; val = dimIdx == DIM_CLOCK_IDX ? L_V_DCLOCK : (dimIdx == 4 ? L_V_DOFF : L_V_D1 + dimIdx); break;
        case SET_BT: lab = L_SET_BT; break;
        case SET_BAT: lab = L_SET_BAT; break;
        case SET_WIFI: lab = L_SET_WIFI; break;
        case SET_THEME:
          lab = L_SET_THEME;
          val = lcdInvert ? (uiTheme ? L_V_TH_LI : L_V_TH_DI) : (uiTheme ? L_V_B3 : L_V_B1);
          break;
        case SET_CITY: lab = L_SET_CITY; val = L_CITY0 + cityIdx; break;
      }
      if (val != NO_LABEL) {
        drawLabel(lab, cx, cy - 9, fg);
        drawLabel(val, cx, cy + 11, state ? C_PRESSED_FG : C_LONG);
      } else {
        drawLabel(lab, cx, cy, fg);
      }
      return;
    }
    case K_PANEL:
      if (state) gfx->drawRoundRect(t.x, t.y, t.w, t.h, 10, C_PRESSED);
      return;
    case K_WIFI: {
      bool del = t.idx >= WF_DEL;
      uint16_t bg = t.idx == WF_ADD ? C_TAB_ON : (del ? (delArmed == t.idx - WF_DEL ? C_WARN : RGB(90, 50, 56)) : TOOL_COLOR);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 8, state ? C_PRESSED : bg);
      int cx = t.x + t.w / 2, cy = t.y + t.h / 2;
      if (del) { drawLabel(delArmed == t.idx - WF_DEL ? L_W_SURE : L_W_DEL, cx, cy, fg); return; }
      switch (t.idx) {
        case WF_ADD: drawLabel(L_W_ADD, cx, cy, fg); break;
        case WF_LOC:
          drawLabel(L_W_LOC, cx, cy - 10, fg);
          drawLabel(L_CITY0 + cityIdx, cx, cy + 11, state ? C_PRESSED_FG : C_LONG);
          break;
        case WF_SYNC: drawLabel(L_W_SYNC, cx, cy, fg); break;
        case WF_CLOCKSET: drawLabel(L_M_SET, cx, cy, fg); break;
        case WF_BACK: drawLabel(L_SET_EXIT, cx, cy, fg); break;
        case WF_RESCAN: drawLabel(L_W_RESCAN, cx, cy, fg); break;
        case WF_MANUAL: drawLabel(L_W_MANUAL, cx, cy, fg); break;
        case WF_SCANCANCEL: drawLabel(L_KB_CANCEL, cx, cy, fg); break;
      }
      return;
    }
    case K_SCAN: {  // 주변 와이파이 한 줄: 이름 / 저장됨 / 자물쇠 / 신호 막대
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 8, state ? C_PRESSED : PRES_COLOR);
      const char *src = netclock::scanSsid(t.idx);
      char name[24];
      int j = 0;
      for (int i = 0; src[i] && j < 22; i++) name[j++] = (uint8_t)src[i] < 0x80 ? src[i] : '?';  // 한글 이름은 ?
      name[j] = 0;
      bool saved = netclock::isSaved(src);
      if (!j) strcpy(name, "(hidden)");
      drawAscii(name, t.x + 10, t.y + t.h / 2, 2, fg);
      int rssi = netclock::scanRssi(t.idx);
      int bars = rssi > -55 ? 4 : (rssi > -67 ? 3 : (rssi > -78 ? 2 : 1));
      int bx = t.x + t.w - 36;
      for (int b = 0; b < 4; b++)
        gfx->fillRect(bx + b * 7, t.y + t.h - 6 - (b + 1) * 4, 5, (b + 1) * 4, b < bars ? (state ? C_PRESSED_FG : C_TEXT) : C_BAR);
      int lx = bx - 22;
      if (netclock::scanLocked(t.idx)) {  // 자물쇠
        uint16_t lc = state ? C_PRESSED_FG : RGB(150, 156, 175);
        gfx->drawRoundRect(lx + 2, t.y + t.h / 2 - 9, 8, 9, 3, lc);
        gfx->fillRoundRect(lx, t.y + t.h / 2 - 3, 12, 10, 2, lc);
      }
      if (saved) drawLabelLeft(L_W_SAVED_TAG, lx - 8 - LABELS[L_W_SAVED_TAG].w, t.y + t.h / 2, state ? C_PRESSED_FG : RGB(90, 170, 255));
      return;
    }
    case K_KEY: {
      bool special = t.idx >= KK_SHIFT;
      uint16_t bg = t.idx == KK_CONNECT ? C_TAB_ON : (special ? RGB(70, 76, 96) : RGB(232, 234, 240));
      if (t.idx == KK_SHIFT && kbMode == 1) bg = C_LONG;
      if (t.idx == KK_SYM && kbMode == 2) bg = C_LONG;
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 6, state ? C_LONG : bg);
      int cx = t.x + t.w / 2, cy = t.y + t.h / 2;
      uint16_t kfg = (special && !(t.idx == KK_SHIFT && kbMode == 1) && !(t.idx == KK_SYM && kbMode == 2)) ? C_TEXT : C_DARK;
      if (t.idx == KK_CONNECT) drawLabel(L_KB_OK, cx, cy, C_TEXT);
      else if (t.idx == KK_CANCEL) drawLabel(L_KB_CANCEL, cx, cy, C_TEXT);
      else if (t.idx == KK_SPACE) drawLabel(L_KB_SPACE, cx, cy, kfg);
      else if (t.idx == KK_SHIFT) drawLabel(L_KB_UPPER, cx, cy, kfg);
      else if (t.idx == KK_BKSP) drawLabel(L_KB_DEL, cx, cy, kfg);
      else if (t.idx == KK_SYM) drawAscii(kbMode == 2 ? "abc" : "#+=", cx - asciiW(kbMode == 2 ? "abc" : "#+=", 2) / 2, cy, 2, kfg);
      else {
        char k[2] = {kbChar(t.idx), 0};
        drawAscii(k, cx - asciiW(k, 3) / 2, cy, 3, C_DARK);
      }
      return;
    }
    case K_CSET: {
      uint16_t bg = t.idx == CS_SAVE_BTN ? RGB(40, 160, 90) : (t.idx == CS_CANCEL_BTN ? RGB(90, 96, 120) : PRES_COLOR);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 8, state ? C_PRESSED : bg);
      int cx = t.x + t.w / 2, cy = t.y + t.h / 2;
      if (t.idx < 10) drawAscii(t.idx < 5 ? "+" : "-", cx - 8, cy, 3, fg);
      else drawLabel(t.idx == CS_SAVE_BTN ? L_CS_SAVE : (t.idx == CS_NET_BTN ? L_CS_NET : L_KB_CANCEL), cx, cy, fg);
      return;
    }
    case K_MENU: {
      bool presetOn = (t.idx == SM_P25 && studyFocusMin == 25 && studyBreakMin == 5) ||
                      (t.idx == SM_P50 && studyFocusMin == 50 && studyBreakMin == 10) ||
                      (t.idx == SM_P15 && studyFocusMin == 15 && studyBreakMin == 3);
      uint16_t bg = (t.idx == MN_CLOSE || t.idx == SM_CLOSE) ? RGB(40, 120, 200)
                    : (t.idx == MN_EXIT || t.idx == SM_EXIT) ? RGB(90, 96, 120)
                    : t.idx == SM_TOGGLE ? RGB(240, 160, 30) : presetOn ? RGB(130, 80, 200) : RGB(70, 76, 92);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 10, state ? C_PRESSED : bg);
      uint16_t lab = L_M_CLOSE;
      switch (t.idx) {
        case MN_SET: lab = L_M_SET; break;
        case MN_WIFI: lab = L_M_WIFI; break;
        case MN_THEME: lab = clockTheme ? L_M_DARK : L_M_LIGHT; break;
        case MN_SEC: lab = clockSec ? L_M_SEC_ON : L_M_SEC_OFF; break;
        case MN_DIR: case SM_DIR: lab = L_M_DIR; break;
        case MN_EXIT: lab = L_M_EXIT; break;
        case SM_EXIT: lab = L_SP_EXIT; break;
        case SM_TOGGLE: lab = !study.on ? L_SP_START : (study.paused ? L_SP_RESUME : L_SP_PAUSE); break;
        case SM_RESTART: lab = L_SP_RESTART; break;
        case SM_P25: lab = L_SP_P25; break;
        case SM_P50: lab = L_SP_P50; break;
        case SM_P15: lab = L_SP_P15; break;
        case SM_ADD5: lab = L_SP_ADD5; break;
      }
      drawLabel(lab, t.x + t.w / 2, t.y + t.h / 2, fg);
      return;
    }
    case K_CITY:
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 10, state ? C_PRESSED : (t.idx == cityIdx ? C_TAB_ON : PRES_COLOR));
      drawLabel(L_CITY0 + t.idx, t.x + t.w / 2, t.y + t.h / 2, fg);
      return;
    case K_ITEM: {
      const Item &it = ITEMS[t.idx];
      uint16_t bg = state == 2 ? C_LONG : (state == 1 ? C_PRESSED : it.color);
      gfx->fillRoundRect(t.x, t.y, t.w, t.h, 10, bg);
      int cx = t.x + t.w / 2, cy = t.y + t.h / 2;
      if (t.idx == I_SCORE_RESET) {
        drawLabel(it.label, cx, cy - 8, fg);
        drawLabel(L_H_LONG_SMALL, cx, cy + 14, fg);
      } else {
        drawLabel(it.label, cx, cy, fg);
      }
      if (favEdit && isFav(t.idx)) drawStar(t.x + t.w - 11, t.y + 11);
      return;
    }
  }
}

void drawBattery(int x, int cy) {
  // 26x14 아이콘 + 단자
  const int w = 26, h = 14;
  int y = cy - h / 2;
  gfx->drawRoundRect(x, y, w, h, 3, C_DIM_TEXT);
  gfx->fillRect(x + w, cy - 3, 3, 6, C_DIM_TEXT);
  if (batPct < 0) {
    drawAscii("?", x + w / 2 - 2, cy, 1, C_DIM_TEXT);
    return;
  }
  uint16_t c = batPct <= 15 ? C_WARN : (batPct <= 35 ? C_LONG : C_OK);
  int fw = (w - 4) * batPct / 100;
  if (fw > 0) gfx->fillRect(x + 2, y + 2, fw, h - 4, c);
  if (batCharging) {  // 번개 모양
    int bx = x + w / 2;
    gfx->fillTriangle(bx + 2, y - 1, bx - 4, cy + 1, bx, cy + 1, C_STAR);
    gfx->fillTriangle(bx - 2, y + h + 1, bx + 4, cy - 1, bx, cy - 1, C_STAR);
  }
}

void drawStatus() {
  gfx->fillRect(STATUS_X, 0, LCD_W - STATUS_X, BAR_H, C_BAR);
  int cy = BAR_H / 2;
  bool c = blekb::connected();
  int x = STATUS_X + 4;
  gfx->fillCircle(x + 6, cy, 6, c ? C_OK : C_WAIT);  // 블루투스 연결 (초록 = 연결됨)
  x += 18;
  drawBattery(x, cy);
  x += 33;
  if (batPct >= 0) {
    char s[6];
    snprintf(s, sizeof(s), "%d%%", batPct);
    drawAscii(s, x, cy, 1, C_INK);
  }
  if (page != PAGE_SETTINGS) drawLabelLeft(L_SET_CORNER, LCD_W - 6 - LABELS[L_SET_CORNER].w, cy, C_DIM_TEXT);
}

bool showFavBtn() { return (page == PAGE_FAV || favEdit) && isTabPage(page); }

// 안내 줄 오른쪽: 남은 시간 (시간 탭에서는 큰 표시가 있으므로 생략)
int timerAreaRight() { return showFavBtn() ? LCD_W - 4 - FAVBTN_W - 6 : LCD_W - 6; }

void drawHintTimer() {
  if (!isTabPage(page) || page == PAGE_TIME) return;
  int right = timerAreaRight();
  int cy = HINT_Y + BAR_H / 2;
  gfx->fillRect(right - 118, HINT_Y + 2, 118, BAR_H - 4, C_BG);
  char s[8];
  if (timer.on || (timerDoneAt && millis() - timerDoneAt < 3000)) {
    fmtTime(s, timer.leftMs());
    uint16_t col = timer.on ? (timer.paused ? C_DIM_TEXT : (timer.leftMs() <= 10000 ? C_WARN : C_INK)) : C_WARN;
    drawAscii(s, right - asciiW(s, 2), cy, 2, col);
    drawLabelLeft(timer.on ? L_L_TIMER : L_L_DONE, right - asciiW(s, 2) - 6 - LABELS[L_L_TIMER].w, cy, col);
  } else if (study.on) {
    fmtTime(s, study.leftMs());
    uint16_t col = study.paused ? C_DIM_TEXT : (studyFocus ? C_FOCUS : C_BREAK);
    drawAscii(s, right - asciiW(s, 2), cy, 2, col);
    drawLabelLeft(studyFocus ? L_L_FOCUS : L_L_BREAK, right - asciiW(s, 2) - 6 - LABELS[L_L_FOCUS].w, cy, col);
  }
}

void drawHint() {
  if (page >= PAGE_STUDY) return;  // 시계·모래시계·Wi-Fi·키보드 등 독립 화면에는 안내 줄 없음
  int cy = HINT_Y + BAR_H / 2;
  int right = showFavBtn() ? LCD_W - 4 - FAVBTN_W - 4 : LCD_W;
  gfx->fillRect(0, HINT_Y, right, BAR_H, C_BG);
  if (toastShown) {
    drawLabelLeft(toastA, HINT_X, cy, toastColor);
    if (toastB != NO_LABEL) drawLabelLeft(toastB, HINT_X + 6 + LABELS[toastA].w, cy, toastColor);
  } else if (favEdit && isTabPage(page)) {
    drawLabelLeft(L_H_FAV_EDITING, HINT_X, cy, C_STAR);
  } else if (page == PAGE_REACT) {
    drawLabelLeft(L_H_REACT, HINT_X, cy, C_DIM_TEXT);
  } else if (page == PAGE_TEAMS) {
    drawLabelLeft(L_H_TEAM, HINT_X, cy, C_DIM_TEXT);
  } else if (page == PAGE_PRES) {
    drawLabelLeft(L_H_PRES, HINT_X, cy, C_DIM_TEXT);
  } else if (page == PAGE_SETTINGS) {
    drawLabelLeft(L_H_SETTINGS, 8, cy, C_DIM_TEXT);
  } else if (page == PAGE_BATPROBE) {
    drawLabelLeft(L_BAT_EXIT, 8, cy, C_DIM_TEXT);
  }
  if (!toastShown) drawHintTimer();
}

void toast(uint16_t a, uint16_t b = NO_LABEL, uint16_t color = C_ACCENT) {
  toastA = a;
  toastB = b;
  toastColor = color;
  toastUntil = millis() + TOAST_MS;
  toastShown = true;
  if (page != PAGE_NUMPAD) drawHint();
}

void addTarget(int x, int y, int w, int h, Kind k, uint8_t idx) {
  if (targetCount >= sizeof(targets) / sizeof(targets[0])) return;
  targets[targetCount++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, k, idx};
}

// cols x rows 격자의 i 번째 칸 (내용 영역 안)
void cell(int cols, int rows, int i, int &x, int &y, int &w, int &h, int top = CONTENT_Y, int height = CONTENT_H) {
  w = (LCD_W - GAP * (cols + 1)) / cols;
  h = (height - GAP * (rows - 1)) / rows;
  x = GAP + (i % cols) * (w + GAP);
  y = top + (i / cols) * (h + GAP);
}

void gridItems(const uint8_t *items, int count, int cols, int rows) {
  for (int i = 0; i < count; i++) {
    int x, y, w, h;
    cell(cols, rows, i, x, y, w, h);
    addTarget(x, y, w, h, K_ITEM, items[i]);
  }
}

// 시간 탭 오른쪽 패널 (남은 시간 + 모래시계)
const int PANEL_W = 124;
void timeDisplayRect(int &x, int &y, int &w, int &h) {
  x = LCD_W - GAP - PANEL_W;
  y = CONTENT_Y;
  w = PANEL_W;
  h = CONTENT_H;
}

// 설정 화면: 뒤집기 버튼은 화면 정중앙(180° 돌려도 같은 자리) → 터치가 뒤집혀 있어도 눌림
const int SET_BTN_W = 300, SET_BTN_H = 70;

// 시계·모래시계 위에 뜨는 메뉴 상자 (돌아간 화면 좌표)
void popupBox(int &x, int &y, int &w, int &h) {
  int W = gfx->width(), H = gfx->height();
  w = min(W - 20, 360);
  h = min(H - 20, popup == 1 ? 206 : 250);
  x = (W - w) / 2;
  y = (H - h) / 2;
}

void buildPopup() {
  int x, y, w, h;
  popupBox(x, y, w, h);
  static const uint8_t CLOCK_IDS[6] = {MN_SET, MN_WIFI, MN_THEME, MN_SEC, MN_DIR, MN_CLOSE};
  static const uint8_t STUDY_IDS[8] = {SM_TOGGLE, SM_RESTART, SM_P25, SM_P50, SM_P15, SM_ADD5, SM_DIR, SM_CLOSE};
  const uint8_t *ids = popup == 1 ? CLOCK_IDS : STUDY_IDS;
  int n = popup == 1 ? 6 : 8, rows = n / 2;
  const int top = 40, pad = 8;
  int bw = (w - pad * 3) / 2, bh = (h - top - pad - (rows - 1) * 6) / rows;
  for (int i = 0; i < n; i++)
    addTarget(x + pad + (i % 2) * (bw + pad), y + top + (i / 2) * (bh + 6), bw, bh, K_MENU, ids[i]);
  addTarget(x + w - pad - 100, y + 6, 100, 28, K_MENU, popup == 1 ? MN_EXIT : SM_EXIT);
}

void drawPopup() {
  int x, y, w, h;
  popupBox(x, y, w, h);
  const uint16_t BG = RGB(36, 40, 52);
  gfx->fillRoundRect(x, y, w, h, 12, BG);
  gfx->drawRoundRect(x, y, w, h, 12, RGB(110, 118, 140));
  drawLabelLeft(popup == 1 ? L_MENU_TITLE : L_SP_TITLE, x + 14, y + 20, C_TEXT);
  for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
}

void buildPage() {
  targetCount = 0;
  if (page == PAGE_SETTINGS) {
    addTarget((LCD_W - SET_BTN_W) / 2, (LCD_H - SET_BTN_H) / 2, SET_BTN_W, SET_BTN_H, K_SET, SET_FLIP);
    const int topY = CONTENT_Y, rowH = 46, w4t = (LCD_W - GAP * 5) / 4;
    const uint8_t top[4] = {SET_BRIGHT, SET_DIM, SET_THEME, SET_BT};
    for (int i = 0; i < 4; i++) addTarget(GAP + i * (w4t + GAP), topY, w4t, rowH, K_SET, top[i]);
    const int botY = (LCD_H + SET_BTN_H) / 2 + 6, w4 = (LCD_W - GAP * 5) / 4, bh = HINT_Y - 2 - botY;
    const uint8_t bottom[4] = {SET_WIFI, SET_CITY, SET_BAT, SET_EXIT};
    for (int i = 0; i < 4; i++) addTarget(GAP + i * (w4 + GAP), botY, w4, bh, K_SET, bottom[i]);
    return;
  }
  if (page == PAGE_STUDY || page == PAGE_CLOCK) {
    if (popup) buildPopup();
    return;
  }
  if (page == PAGE_BATPROBE) return;
  if (page == PAGE_WIFI) {  // 와이파이·날씨: 저장된 와이파이(지우기), 추가, 아래 버튼 4개
    for (int i = 0; i < netclock::savedCount(); i++) addTarget(LCD_W - GAP - 84, 44 + i * 36, 84, 32, K_WIFI, WF_DEL + i);
    addTarget(GAP, 152, LCD_W - 2 * GAP, 38, K_WIFI, WF_ADD);
    const int w4 = (LCD_W - GAP * 5) / 4, y = 196;
    const uint8_t ids[4] = {WF_LOC, WF_SYNC, WF_CLOCKSET, WF_BACK};
    for (int i = 0; i < 4; i++) addTarget(GAP + i * (w4 + GAP), y, w4, LCD_H - y - GAP, K_WIFI, ids[i]);
    return;
  }
  if (page == PAGE_WIFISCAN) {  // 와이파이 고르기: 목록 5줄 + 다시 찾기 / 직접 입력 / 취소
    int n = netclock::scanResult();
    for (int i = 0; i < n && i < WIFI_ROWS; i++) addTarget(GAP, 40 + i * 34, LCD_W - 2 * GAP, 31, K_SCAN, i);
    const int w3 = (LCD_W - GAP * 4) / 3, y = 232;
    const uint8_t ids[3] = {WF_RESCAN, WF_MANUAL, WF_SCANCANCEL};
    for (int i = 0; i < 3; i++) addTarget(GAP + i * (w3 + GAP), y, w3, LCD_H - y - 3, K_WIFI, ids[i]);
    return;
  }
  if (page == PAGE_KEYBOARD) {  // 숫자 / qwertyuiop / asdfghjkl / 대문자 zxcvbnm 지움 / #+= 띄어쓰기 확인
    const int top = 78, kh = (LCD_H - top - GAP * 5) / 5, unit = (LCD_W - GAP * 11) / 10;
    auto key = [&](int col10, int row, float span, uint8_t id, int offset = 0) {
      int x = GAP + offset + col10 * (unit + GAP);
      int w = (int)(span * unit + (span - 1) * GAP);
      addTarget(x, top + row * (kh + GAP), w, kh, K_KEY, id);
    };
    for (int i = 0; i < 10; i++) key(i, 0, 1, i);
    for (int i = 0; i < 10; i++) key(i, 1, 1, 10 + i);
    for (int i = 0; i < 9; i++) key(i, 2, 1, 20 + i, (unit + GAP) / 2);
    // 넷째 줄: 대문자(1.5) z x c v b n m 지움(1.5)
    const int half = (unit + GAP) / 2;
    addTarget(GAP, top + 3 * (kh + GAP), unit + half, kh, K_KEY, KK_SHIFT);
    for (int i = 0; i < 7; i++) key(i + 1, 3, 1, 29 + i, half);
    addTarget(GAP + 8 * (unit + GAP) + half, top + 3 * (kh + GAP), LCD_W - GAP - (GAP + 8 * (unit + GAP) + half), kh, K_KEY, KK_BKSP);
    key(0, 4, 2, KK_SYM);
    key(2, 4, 5, KK_SPACE);
    key(7, 4, 3, KK_CONNECT);
    addTarget(LCD_W - GAP - 80, 3, 80, 28, K_KEY, KK_CANCEL);
    return;
  }
  if (page == PAGE_CLOCKSET) {  // 년 월 일 시 분: 위 +, 가운데 숫자, 아래 - / 인터넷 시간 · 취소 · 저장
    const int cw = (LCD_W - GAP * 6) / 5;
    for (int i = 0; i < 5; i++) {
      int x = GAP + i * (cw + GAP);
      addTarget(x, 58, cw, 44, K_CSET, i);
      addTarget(x, 150, cw, 44, K_CSET, 5 + i);
    }
    const int bw = (LCD_W - GAP * 4) / 3, by = 202;
    addTarget(GAP, by, bw, LCD_H - by - GAP, K_CSET, CS_NET_BTN);
    addTarget(GAP * 2 + bw, by, bw, LCD_H - by - GAP, K_CSET, CS_CANCEL_BTN);
    addTarget(GAP * 3 + bw * 2, by, bw, LCD_H - by - GAP, K_CSET, CS_SAVE_BTN);
    return;
  }
  if (page == PAGE_CLOCKMENU) {  // 시계 메뉴: 3x2 + 제목 줄 오른쪽 '시계 나가기'
    const int w2 = (LCD_W - GAP * 3) / 2, h3 = (LCD_H - 44 - GAP * 3) / 3;
    const uint8_t ids[6] = {MN_SET, MN_WIFI, MN_THEME, MN_SEC, MN_DIR, MN_CLOSE};
    for (int i = 0; i < 6; i++) addTarget(GAP + (i % 2) * (w2 + GAP), 44 + (i / 2) * (h3 + GAP), w2, h3, K_MENU, ids[i]);
    addTarget(LCD_W - GAP - 110, 4, 110, 32, K_MENU, MN_EXIT);
    return;
  }
  if (page == PAGE_CLOCKDIR) return;
  if (page == PAGE_CITY) {
    for (int i = 0; i < CITY_COUNT; i++) {
      int x, y, w, h;
      cell(5, 4, i, x, y, w, h, CONTENT_Y, LCD_H - CONTENT_Y - GAP);
      addTarget(x, y, w, h, K_CITY, i);
    }
    return;
  }
  if (page == PAGE_NUMPAD) {
    static const uint8_t ORDER[12] = {1, 2, 3, NK_DEL, 4, 5, 6, 0, 7, 8, 9, NK_GO};
    for (int i = 0; i < 12; i++) {
      int x, y, w, h;
      cell(4, 3, i, x, y, w, h, CONTENT_Y, LCD_H - CONTENT_Y - GAP);
      addTarget(x, y, w, h, K_NUM, ORDER[i]);
    }
    addTarget(LCD_W - 4 - 90, 3, 90, BAR_H - 6, K_NUM, NK_CANCEL);
    return;
  }
  for (int i = 0; i < TAB_COUNT; i++) addTarget(4 + i * TAB_W, 3, TAB_W - 4, BAR_H - 6, K_TAB, i);
  switch (page) {
    case PAGE_FAV:
      gridItems(favs, favCount, 4, 3);
      break;
    case PAGE_REACT: {  // 위 줄: 반응 4개 (크게), 아래 줄: 대박·통계·시즌·자막
      const int h1 = 112, h2 = CONTENT_H - h1 - GAP;
      for (int i = 0; i < 8; i++) {
        int x, y, w, h;
        cell(4, 1, i % 4, x, y, w, h);
        if (i < 4) addTarget(x, CONTENT_Y, w, h1, K_ITEM, REACT_PAGE[i]);
        else addTarget(x, CONTENT_Y + h1 + GAP, w, h2, K_ITEM, REACT_PAGE[i]);
      }
      break;
    }
    case PAGE_TOOLS:
      gridItems(TOOLS_PAGE, sizeof(TOOLS_PAGE), 4, 3);
      break;
    case PAGE_TIME: {  // 왼쪽 3x4 버튼, 오른쪽 패널(누르면 모래시계 크게)
      const int leftW = LCD_W - GAP - PANEL_W - GAP;
      const int w = (leftW - GAP * 3) / 3, h = (CONTENT_H - GAP * 3) / 4;
      for (int i = 0; i < (int)sizeof(TIME_PAGE); i++)
        addTarget(GAP + (i % 3) * (w + GAP), CONTENT_Y + (i / 3) * (h + GAP), w, h, K_ITEM, TIME_PAGE[i]);
      int px, py, pw, ph;
      timeDisplayRect(px, py, pw, ph);
      addTarget(px, py, pw, ph, K_PANEL, 0);
      break;
    }
    case PAGE_PRES: {  // 양쪽 큰 이전/다음 + 가운데 4x4 작은 버튼
      const int bigW = 100;
      addTarget(GAP, CONTENT_Y, bigW, CONTENT_H, K_ITEM, I_P_PREV);
      addTarget(LCD_W - GAP - bigW, CONTENT_Y, bigW, CONTENT_H, K_ITEM, I_P_NEXT);
      const int mx = GAP * 2 + bigW, mw = LCD_W - 2 * (GAP * 2 + bigW);
      const int w = (mw - GAP * 3) / 4, h = (CONTENT_H - GAP * 3) / 4;
      for (int i = 0; i < 16; i++)
        addTarget(mx + (i % 4) * (w + GAP), CONTENT_Y + (i / 4) * (h + GAP), w, h, K_ITEM, PRES_SMALL[i]);
      break;
    }
    case PAGE_TEAMS:
      gridItems(TEAMS_PAGE, sizeof(TEAMS_PAGE), 4, 2);
      break;
    default:
      break;
  }
  if (showFavBtn()) addTarget(LCD_W - 4 - FAVBTN_W, HINT_Y + 4, FAVBTN_W, BAR_H - 8, K_FAVBTN, 0);
}

void drawTimeDisplay(bool force);
void drawNumpadValue();
uint32_t studyPhaseMs();
void drawStudyPage(bool force);
void drawWifiStatus();
void drawProbe(bool full);

void drawStudyPage(bool force);
void drawClockPage(bool force);
void drawWifiStatus();

void drawWifiPage();
void drawWifiScanPage();
void drawKeyboardField();
void drawClockSetValues();

void drawPage() {
  applyRot(page == PAGE_STUDY || page == PAGE_CLOCK);
  buildPage();
  if (page == PAGE_STUDY || page == PAGE_CLOCK) {
    if (page == PAGE_STUDY) drawStudyPage(true);
    else drawClockPage(true);
    if (popup) drawPopup();
    return;
  }
  gfx->fillScreen(C_BG);
  if (page == PAGE_BATPROBE) {
    drawProbe(true);
    drawHint();
    return;
  }
  if (page == PAGE_WIFI) { drawWifiPage(); return; }
  if (page == PAGE_WIFISCAN) { drawWifiScanPage(); return; }
  if (page == PAGE_KEYBOARD) {
    gfx->fillScreen(RGB(150, 156, 172));
    gfx->fillRect(0, 0, LCD_W, 34, RGB(20, 120, 170));
    drawLabelLeft(kbForSsid ? L_KB_TITLE_SSID : L_KB_TITLE_PW, 12, 17, C_TEXT);
    if (!kbForSsid) {  // "<와이파이> 의 비밀번호"
      char t[30];
      snprintf(t, sizeof(t), "%.22s", selSsid);
      for (char *c = t; *c; c++) if ((uint8_t)*c >= 0x80) *c = '?';
      int x = 12 + LABELS[L_KB_TITLE_PW].w + 16;
      drawAscii(t, x, 17, 1, C_TEXT);
      drawLabelLeft(L_KB_OF, x + asciiW(t, 1) + 6, 17, C_TEXT);
    }
    drawKeyboardField();
    for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
    return;
  }
  if (page == PAGE_CLOCKMENU) {
    gfx->fillRect(0, 0, LCD_W, 40, C_BAR);
    drawLabelLeft(L_MENU_TITLE, 14, 20, C_INK);
    for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
    return;
  }
  if (page == PAGE_CLOCKDIR) {
    for (int i = 0; i < 6; i++) gfx->drawRect(i, i, LCD_W - 2 * i, LCD_H - 2 * i, C_STAR);
    drawLabel(L_DIR_HELP, LCD_W / 2, LCD_H / 2 - 12, C_INK);
    drawLabel(L_DIR_CANCEL, LCD_W / 2, LCD_H / 2 + 16, C_DIM_TEXT);
    // 가장자리 화살표 (누를 곳)
    gfx->fillTriangle(LCD_W / 2 - 14, LCD_H - 30, LCD_W / 2 + 14, LCD_H - 30, LCD_W / 2, LCD_H - 14, C_STAR);
    gfx->fillTriangle(LCD_W / 2 - 14, 30, LCD_W / 2 + 14, 30, LCD_W / 2, 14, C_STAR);
    gfx->fillTriangle(30, LCD_H / 2 - 14, 30, LCD_H / 2 + 14, 14, LCD_H / 2, C_STAR);
    gfx->fillTriangle(LCD_W - 30, LCD_H / 2 - 14, LCD_W - 30, LCD_H / 2 + 14, LCD_W - 14, LCD_H / 2, C_STAR);
    return;
  }
  if (page == PAGE_CLOCKSET) {
    gfx->fillRect(0, 0, LCD_W, BAR_H, C_BAR);
    drawLabelLeft(L_CS_TITLE, 12, BAR_H / 2, C_INK);
    const int cw = (LCD_W - GAP * 6) / 5;
    for (int i = 0; i < 5; i++) drawLabel(L_CS_Y + i, GAP + i * (cw + GAP) + cw / 2, 48, C_DIM_TEXT);
    for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
    drawClockSetValues();
    return;
  }
  if (page == PAGE_CITY) {
    gfx->fillRect(0, 0, LCD_W, BAR_H, C_BAR);
    drawLabelLeft(L_CITY_TITLE, 12, BAR_H / 2, C_INK);
    for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
    return;
  }
  gfx->fillRect(0, 0, LCD_W, BAR_H, C_BAR);
  for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
  if (page == PAGE_NUMPAD) {
    drawLabelLeft(L_NP_TITLE, 12, BAR_H / 2, C_INK);
    drawNumpadValue();
    return;
  }
  drawStatus();
  if (page == PAGE_SETTINGS) {
    drawLabelLeft(L_SET_TITLE, 14, BAR_H / 2, C_INK);
    drawLabelLeft(blekb::connected() ? L_S_CONNECTED : L_S_WAITING, 70, BAR_H / 2,
                  blekb::connected() ? C_OK : C_DIM_TEXT);
    drawLabel(touchFlip ? L_SET_NOW_FLIPPED : L_SET_NOW_NORMAL, LCD_W / 2, (LCD_H - SET_BTN_H) / 2 - 8,
              touchFlip ? C_WARN : C_DIM_TEXT);
  } else if (page == PAGE_FAV && favCount == 0) {
    drawLabel(L_H_FAV_EMPTY, LCD_W / 2, CONTENT_Y + CONTENT_H / 2 - 14, C_INK);
    drawLabel(L_H_FAV_HOW, LCD_W / 2, CONTENT_Y + CONTENT_H / 2 + 14, C_DIM_TEXT);
  } else if (page == PAGE_TIME) {
    drawTimeDisplay(true);
  }
  drawHint();
}

int8_t hitTest(int x, int y) {
  for (uint8_t i = 0; i < targetCount; i++) {
    const Target &t = targets[i];
    if (x >= t.x && x < t.x + t.w && y >= t.y && y < t.y + t.h) return i;
  }
  return -1;
}

// 공부 타이머 단계 길이 / 경과 비율 (모래시계 진행)
uint32_t studyPhaseMs() { return studyTotalMs ? studyTotalMs : 1; }
uint32_t studyNewPhaseMs() { return (uint32_t)(studyFocus ? studyFocusMin : studyBreakMin) * 60000; }
float studyFrac() {
  if (!study.on) return 0;
  float f = 1.0f - (float)study.leftMs() / (float)studyPhaseMs();
  return f < 0 ? 0 : (f > 1 ? 1 : f);
}

// 시간 탭 오른쪽 패널: 위 = 타이머, 가운데 = 모래시계(k=2), 아래 = 공부 타이머
const int HG_K_SMALL = 2;
void drawTimeDisplay(bool force) {
  int32_t ts = timer.on ? (timer.leftMs() + 999) / 1000 : -1;
  int32_t ss = study.on ? (study.leftMs() + 999) / 1000 : -1;
  int x, y, w, h;
  timeDisplayRect(x, y, w, h);
  const uint16_t PANEL_BG = C_PANEL;
  bool hgShown = study.on;
  static bool lastHg = false;
  if (force || hgShown != lastHg) {
    gfx->fillRoundRect(x, y, w, h, 10, PANEL_BG);
    if (hgShown) hourglass::draw(gfx, x + (w - hourglass::pixelW(HG_K_SMALL)) / 2, y + 28, HG_K_SMALL, true, PANEL_BG);
    else drawLabel(L_L_STUDY_OFF, x + w / 2, y + h / 2, C_DIM_TEXT);
    lastHg = hgShown;
    force = true;
  }
  if (!force && ts == shownTimerSec && ss == shownStudySec) return;
  shownTimerSec = ts;
  shownStudySec = ss;
  char s[8];
  int cy1 = y + 14, cy2 = y + h - 13;
  gfx->fillRect(x + 4, cy1 - 10, w - 8, 21, PANEL_BG);
  gfx->fillRect(x + 4, cy2 - 10, w - 8, 21, PANEL_BG);
  if (timer.on) {
    fmtTime(s, timer.leftMs());
    uint16_t col = timer.paused ? C_DIM_TEXT : (timer.leftMs() <= 10000 ? C_WARN : C_INK);
    drawLabelLeft(timer.paused ? L_L_PAUSED : L_L_TIMER, x + 6, cy1, col);
    drawAscii(s, x + w - 6 - asciiW(s, 2), cy1, 2, col);
  } else {
    drawLabelLeft(L_L_NO_TIMER, x + 6, cy1, C_DIM_TEXT);
  }
  if (study.on) {
    fmtTime(s, study.leftMs());
    uint16_t col = study.paused ? C_DIM_TEXT : (studyFocus ? C_FOCUS : C_BREAK);
    drawLabelLeft(study.paused ? L_L_PAUSED : (studyFocus ? L_L_FOCUS : L_L_BREAK), x + 6, cy2, col);
    drawAscii(s, x + w - 6 - asciiW(s, 2), cy2, 2, col);
  }
}

// 공부 타이머 크게 보기: 모래시계가 화면 세로를 꽉 채움 (화면 방향 = 시계와 같은 설정)
void studyHgGeom(int &x, int &y, int &k) {
  int W = gfx->width(), H = gfx->height();
  if (W > H) {  // 가로: 왼쪽에 모래시계, 오른쪽에 글자
    k = (H - 4) / hourglass::H;
    x = 12;
    y = (H - hourglass::pixelH(k)) / 2;
  } else {  // 세로: 위에 모래시계, 아래에 글자
    k = min((W - 16) / hourglass::W, (H - 96) / hourglass::H);
    x = (W - hourglass::pixelW(k)) / 2;
    y = 6;
  }
}

void drawStudyPage(bool force) {
  static int32_t shown = -2;
  static bool shownFocus = true, shownPaused = false, shownOn = false;
  int hx, hy, k;
  studyHgGeom(hx, hy, k);
  int W = gfx->width(), H = gfx->height();
  bool land = W > H;
  int tx = land ? hx + hourglass::pixelW(k) + 28 : 16;   // 글자 영역
  int ty = land ? 0 : hy + hourglass::pixelH(k) + 4;
  if (force) {
    gfx->fillScreen(C_BG);
    hourglass::draw(gfx, hx, hy, k, true, C_BG);
    if (land) {
      drawLabelLeft(L_STUDY_TITLE, tx, 30, C_INK);
      drawLabelLeft(L_H_STUDY_CTRL, tx, H - 16, C_DIM_TEXT);
    } else {
      drawLabelLeft(L_H_STUDY_CTRL, 8, H - 10, C_DIM_TEXT);
    }
    shown = -2;
  }
  int32_t sec = study.on ? (study.leftMs() + 999) / 1000 : -1;
  if (!force && sec == shown && shownFocus == studyFocus && shownPaused == study.paused && shownOn == study.on) return;
  shown = sec;
  shownFocus = studyFocus;
  shownPaused = study.paused;
  shownOn = study.on;
  if (land) gfx->fillRect(tx - 4, 50, W - tx, H - 80, C_BG);
  else gfx->fillRect(0, ty, W, H - 22 - ty, C_BG);
  uint16_t col = !study.on || study.paused ? C_DIM_TEXT : (studyFocus ? C_FOCUS : C_BREAK);
  uint16_t lab = !study.on ? L_L_STUDY_OFF : (study.paused ? L_L_PAUSED : (studyFocus ? L_L_FOCUS : L_L_BREAK));
  char s[8];
  fmtTime(s, study.on ? study.leftMs() : (int32_t)studyFocusMin * 60000);
  char sets[8];
  snprintf(sets, sizeof(sets), "%d", studySets);
  if (land) {
    drawLabelLeft(lab, tx, 80, col);
    drawAscii(s, tx, 135, 5, col);
    if (study.on) {
      drawAscii(sets, tx, 190, 3, C_INK);
      drawLabelLeft(L_L_SET, tx + asciiW(sets, 3) + 6, 190, C_DIM_TEXT);
    }
  } else {
    drawLabelLeft(lab, 16, ty + 16, col);
    if (study.on) {
      drawAscii(sets, W - 60, ty + 16, 2, C_INK);
      drawLabelLeft(L_L_SET, W - 60 + asciiW(sets, 2) + 4, ty + 16, C_DIM_TEXT);
    }
    drawAscii(s, (W - asciiW(s, 5)) / 2, ty + 54, 5, col);
  }
}

// ---------------------------------------------------------------------------
// 탁상시계
// ---------------------------------------------------------------------------
int wxCategory(int code) {  // WMO 날씨 코드 → WX0..WX7
  if (code == 0) return 0;
  if (code == 1 || code == 2) return 1;
  if (code == 3) return 2;
  if (code == 45 || code == 48) return 3;
  if ((code >= 51 && code <= 67)) return 4;
  if (code >= 80 && code <= 82) return 5;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 6;
  if (code >= 95) return 7;
  return 2;
}

int pmGrade(int v, bool fine) {  // 환경부 예보 등급 0 좋음 .. 3 매우나쁨
  if (v < 0) return -1;
  const int a = fine ? 15 : 30, b = fine ? 35 : 80, c = fine ? 75 : 150;
  return v <= a ? 0 : (v <= b ? 1 : (v <= c ? 2 : 3));
}
const uint16_t GRADE_COLOR[4] = {0x2C7F, 0x2DE8, 0xFC60, 0xE8E4};  // 파랑 초록 주황 빨강 (스터디패드 DUST_COLOR)

void drawWeatherIcon(int cx, int cy, int cat, bool dim) {
  uint16_t sun = dim ? C_DIM_TEXT : RGB(255, 200, 40), cloud = dim ? RGB(90, 94, 110) : RGB(200, 206, 220);
  uint16_t rain = dim ? C_DIM_TEXT : RGB(90, 160, 255);
  if (cat == 0 || cat == 1) {
    gfx->fillCircle(cx - (cat ? 6 : 0), cy - (cat ? 5 : 0), 11, sun);
    for (int i = 0; i < 8 && cat == 0; i++) {
      float a = i * 0.785f;
      gfx->drawLine(cx + cosf(a) * 15, cy + sinf(a) * 15, cx + cosf(a) * 20, cy + sinf(a) * 20, sun);
    }
  }
  if (cat >= 1) {  // 구름
    gfx->fillCircle(cx - 8, cy + 4, 9, cloud);
    gfx->fillCircle(cx + 4, cy, 12, cloud);
    gfx->fillCircle(cx + 14, cy + 6, 8, cloud);
    gfx->fillRect(cx - 8, cy + 6, 22, 8, cloud);
  }
  if (cat == 3) for (int i = 0; i < 3; i++) gfx->drawFastHLine(cx - 14, cy + 18 + i * 4, 30, cloud);
  if (cat == 4 || cat == 5) for (int i = 0; i < 3; i++) gfx->drawLine(cx - 8 + i * 9, cy + 16, cx - 11 + i * 9, cy + 24, rain);
  if (cat == 6) for (int i = 0; i < 3; i++) gfx->fillCircle(cx - 8 + i * 9, cy + 20, 2, C_TEXT);
  if (cat == 7) {
    gfx->fillTriangle(cx + 2, cy + 12, cx - 5, cy + 22, cx, cy + 22, C_STAR);
    gfx->fillTriangle(cx - 1, cy + 30, cx + 6, cy + 18, cx + 1, cy + 18, C_STAR);
  }
}

// 스터디패드 탁상시계처럼: 위 = 날짜·지역·상태 점·배터리, 아날로그 시계, 큰 '오전 9:41', 날씨 카드.
// 가로(기본)면 시계 왼쪽 / 시각·날씨 오른쪽, 세로면 위에서 아래로. 화면을 누르면 시계 메뉴.
struct ClockGeo {
  bool land;
  int cx, cy, r;            // 시계판
  int timeCx, timeCy;       // '오전 9:41' 가운데
  int cardX, cardY, cardW, cardH;
};

ClockGeo clockGeo() {
  int W = gfx->width(), H = gfx->height();
  ClockGeo g;
  g.land = W > H;
  if (g.land) {
    g.r = 112; g.cx = 14 + g.r; g.cy = 34 + (H - 34) / 2;
    g.timeCx = 256 + (W - 256) / 2; g.timeCy = 70;
    g.cardX = 256; g.cardY = 106; g.cardW = W - 256 - 6; g.cardH = H - 106 - 6;
  } else {
    g.r = 120; g.cx = W / 2; g.cy = 36 + g.r + 4;
    g.timeCx = W / 2; g.timeCy = g.cy + g.r + 34;
    g.cardX = 6; g.cardY = g.timeCy + 34; g.cardW = W - 12; g.cardH = H - g.cardY - 6;
  }
  return g;
}

// 스터디패드 app_clock.cpp 의 THEMES (밝게 / 어둡게)
struct ClockColors { uint16_t bg, rim, face, tick, ink, hand, sec, text, dim, card; };
ClockColors clockColors() {
  //                 바탕    테두리  판      눈금    숫자    바늘    초침    큰 글자  작은 글자 날씨 칸
  static const ClockColors THEMES[2] = {
      {0x10A6, 0x7BEF, 0xFFFF, 0x2104, 0x18C3, 0x18C3, 0xE8E4, 0xFFFF, 0xAD55, 0x2149},  // 밝게
      {0x0000, 0x4A69, 0x10A2, 0xC618, 0xE71C, 0xFFFF, 0xFD20, 0xE71C, 0x8410, 0x18C3},  // 어둡게
  };
  return THEMES[clockTheme & 1];
}

// 바늘: 중심에서 ang(0 = 12시, 시계 방향) 쪽으로 len, 반대쪽 꼬리 tail, 뿌리 굵기 w (끝으로 갈수록 가늘게)
void drawHandOn(Arduino_GFX *g, int cx, int cy, float ang, float len, float tail, float w, uint16_t c) {
  float s = sinf(ang), co = -cosf(ang);
  float tx = cx + s * len, ty = cy + co * len, bx = cx - s * tail, by = cy - co * tail;
  float px = -co * w / 2, py = s * w / 2;
  g->fillTriangle(bx + px, by + py, bx - px, by - py, tx + px * 0.45f, ty + py * 0.45f, c);
  g->fillTriangle(bx - px, by - py, tx - px * 0.45f, ty - py * 0.45f, tx + px * 0.45f, ty + py * 0.45f, c);
}

// 시계판 전체 (판·눈금·숫자·바늘)를 g 에 그림. g = 그림판(캔버스)이면 한 번에 화면으로 → 깜빡임 없음
void drawFaceArt(Arduino_GFX *g, int cx, int cy, int R, const ClockColors &C, const struct tm *t) {
  g->fillCircle(cx, cy, R, C.rim);
  g->fillCircle(cx, cy, R - 5, C.face);
  for (int i = 0; i < 60; i++) {  // 눈금 60개 (5분마다 굵게)
    float a = i * 6.2832f / 60, s = sinf(a), co = -cosf(a);
    bool big = i % 5 == 0;
    float r1 = R - (big ? 21 : 13), r2 = R - 9;
    if (big) drawHandOn(g, cx + s * (r1 + r2) / 2, cy + co * (r1 + r2) / 2, a, (r2 - r1) / 2, (r2 - r1) / 2, 4, C.tick);
    else g->drawLine(cx + s * r1, cy + co * r1, cx + s * r2, cy + co * r2, C.tick);
  }
  for (int n = 1; n <= 12; n++) {  // 숫자 1~12
    float a = n * 6.2832f / 12;
    const Label &l = LABELS[L_CN1 + n - 1];
    int x = cx + sinf(a) * (R - 36), y = cy - cosf(a) * (R - 36);
    g->drawBitmap(x - l.w / 2, y - l.h / 2, l.data, l.w, l.h, C.ink);
  }
  if (!t) return;
  float sec = t->tm_sec, mn = t->tm_min + sec / 60.0f, hr = (t->tm_hour % 12) + mn / 60.0f;
  drawHandOn(g, cx, cy, hr * 6.2832f / 12, R * 0.52f, 10, 9, C.hand);
  drawHandOn(g, cx, cy, mn * 6.2832f / 60, R * 0.78f, 12, 7, C.hand);
  if (clockSec) {
    drawHandOn(g, cx, cy, sec * 6.2832f / 60, R * 0.86f, 18, 3, C.sec);
    g->fillCircle(cx, cy, 6, C.sec);
  } else {
    g->fillCircle(cx, cy, 6, C.hand);
  }
  g->fillCircle(cx, cy, 2, C.face);
}

Arduino_Canvas *faceCanvas = nullptr;
int canvasS = 0, canvasX = -9999, canvasY = -9999;
bool canvasFailed = false;

void drawClockFace(int cx, int cy, int R, const ClockColors &C, const struct tm *t) {
  int S = R * 2 + 4, ox = cx - S / 2, oy = cy - S / 2;
  if (faceCanvas && (canvasS != S || canvasX != ox || canvasY != oy)) {  // 화면 방향이 바뀌면 새로
    delete faceCanvas;
    faceCanvas = nullptr;
  }
  if (!faceCanvas && !canvasFailed) {
    faceCanvas = new Arduino_Canvas(S, S, gfx, ox, oy);
    if (!faceCanvas->begin(GFX_SKIP_OUTPUT_BEGIN)) {
      delete faceCanvas;
      faceCanvas = nullptr;
      canvasFailed = true;  // 메모리 부족 → 화면에 바로 그림 (조금 깜빡임)
      Serial.printf("[CLOCK] canvas %dx%d failed, heap %u psram %u\n", S, S, ESP.getFreeHeap(), ESP.getFreePsram());
    } else {
      canvasS = S; canvasX = ox; canvasY = oy;
      Serial.printf("[CLOCK] canvas %dx%d ok, psram free %u\n", S, S, ESP.getFreePsram());
    }
  }
  if (faceCanvas) {
    faceCanvas->fillScreen(C.bg);
    drawFaceArt(faceCanvas, S / 2, S / 2, R, C, t);
    faceCanvas->flush();
  } else {
    drawFaceArt(gfx, cx, cy, R, C, t);
  }
}

// 큰 숫자(레이블 BD0~9, ':') 너비 / 그리기
int bigW(const char *s, uint16_t base, uint16_t colon) {
  int w = 0;
  for (const char *p = s; *p; p++) w += LABELS[*p == ':' ? colon : (*p == '-' ? L_MDM : base + (*p - '0'))].w + 2;
  return w - 2;
}
int drawBig(const char *s, int x, int cy, uint16_t base, uint16_t colon, uint16_t color) {
  for (const char *p = s; *p; p++) {
    uint16_t id = *p == ':' ? colon : (*p == '-' ? L_MDM : base + (*p - '0'));
    drawLabelLeft(id, x, cy, color);
    x += LABELS[id].w + 2;
  }
  return x;
}

void drawClockTop(const ClockColors &C, const struct tm *t) {
  int W = gfx->width();
  gfx->fillRect(0, 0, W, 30, C.bg);
  int x = 12, cy = 15;
  if (t) {  // 11월 27일 금 · 부산
    char n[4];
    snprintf(n, sizeof(n), "%d", t->tm_mon + 1);
    drawAscii(n, x, cy, 2, C.dim); x += asciiW(n, 2) + 2;
    drawLabelLeft(L_L_MONTH, x, cy, C.dim); x += LABELS[L_L_MONTH].w + 8;
    snprintf(n, sizeof(n), "%d", t->tm_mday);
    drawAscii(n, x, cy, 2, C.dim); x += asciiW(n, 2) + 2;
    drawLabelLeft(L_L_DAY, x, cy, C.dim); x += LABELS[L_L_DAY].w + 8;
    drawLabelLeft(L_WS0 + t->tm_wday, x, cy, t->tm_wday == 0 ? C_WARN : C.dim); x += LABELS[L_WS0].w + 6;
    drawLabelLeft(L_L_DOT, x, cy, C.dim); x += LABELS[L_L_DOT].w + 6;
  }
  drawLabelLeft(L_CITY0 + cityIdx, x, cy, C.dim);
  // 상태 점: 초록 = 최근에 받음, 노랑 = 받는 중, 회색 = 인터넷 끊김/없음
  uint16_t dot = netclock::state() == netclock::ST_CONNECTING ? C_STAR : (netclock::recentlySynced() ? C_OK : C_WAIT);
  int bx = W - 6 - 29 - 30;
  gfx->fillCircle(bx - 16, cy, 6, dot);
  if (batPct >= 0) {
    char b[5];
    snprintf(b, sizeof(b), "%d", batPct);
    drawAscii(b, bx, cy, 1, C.dim);
  }
  drawBattery(W - 6 - 29, cy);
}

void drawClockCard(const ClockGeo &g, const ClockColors &C) {
  gfx->fillRoundRect(g.cardX, g.cardY, g.cardW, g.cardH, 12, C.card);
  const netclock::Weather &w = netclock::weather();
  uint32_t age = w.valid ? millis() - w.fetchedAt : 0xFFFFFFFF;
  if (!w.valid || age >= 12UL * 3600 * 1000) {  // 날씨 없음 / 12시간 넘음 → 이유 안내 (스터디패드처럼)
    int cx = g.cardX + g.cardW / 2, cy = g.cardY + g.cardH / 2;
    uint16_t lab = !netclock::savedCount() ? L_M_WIFI
                   : netclock::state() == netclock::ST_CONNECTING ? L_W_TRYING
                   : netclock::weatherError() ? L_WX_FAIL : L_WX_SOON;
    drawLabel(lab, cx, cy - 12, C.text);
    if (netclock::weatherError()) {  // 실패 코드 (-1 = 서버 연결 실패, -200 = 내용 오류, 그 밖 = HTTP 코드)
      char e[16];
      snprintf(e, sizeof(e), "code %d", netclock::weatherError());
      drawAscii(e, cx - asciiW(e, 1) / 2, cy + 10, 1, C.dim);
    } else {
      drawLabel(L_WX_KEEP, cx, cy + 12, C.dim);
    }
    return;
  }
  bool dim = age > 3UL * 3600 * 1000;  // 3시간 넘게 못 받으면 흐리게
  uint16_t fg = dim ? C.dim : C.text;
  int cat = wxCategory(w.code);
  char tc[8];
  snprintf(tc, sizeof(tc), "%d", (int)lroundf(w.tempC));
  int g10 = pmGrade(w.pm10, false), g25 = pmGrade(w.pm25, true);
  char hm[8];
  snprintf(hm, sizeof(hm), "%d%%", w.humidity);
  auto pill = [&](int x, int cy, int grade) {
    if (grade < 0) return;
    int pw = LABELS[L_GR0 + grade].w + 16;
    gfx->fillRoundRect(x, cy - 11, pw, 22, 11, dim ? C_WAIT : GRADE_COLOR[grade]);
    drawLabel(L_GR0 + grade, x + pw / 2, cy, C_TEXT);
  };
  auto pmRow = [&](int x, int cy, uint16_t lab, int v, int grade, int pillX) {
    drawLabelLeft(lab, x, cy, C.dim);
    char n[6];
    if (v >= 0) { snprintf(n, sizeof(n), "%d", v); drawAscii(n, x + LABELS[lab].w + 6, cy, 2, fg); }
    pill(pillX, cy, grade);
  };
  int x0 = g.cardX + 12;
  if (g.land) {  // 오른쪽 세로 카드: 아이콘·기온 / 날씨 / 습도 / 미세 / 초미세
    int y = g.cardY;
    drawWeatherIcon(x0 + 22, y + 26, cat, dim);
    int tx = drawBig(tc, x0 + 56, y + 26, L_MD0, L_MD0, fg);
    drawLabelLeft(L_MDDEG, tx, y + 22, fg);
    drawLabel(L_WX0 + cat, g.cardX + g.cardW / 2, y + 60, fg);
    drawLabelLeft(L_L_HUMID, g.cardX + g.cardW / 2 - 40, y + 86, C.dim);
    drawAscii(hm, g.cardX + g.cardW / 2 + 2, y + 86, 2, fg);
    pmRow(x0, y + 112, L_L_PM10, w.pm10, g10, g.cardX + g.cardW - 90);
    pmRow(x0, y + 140, L_L_PM25, w.pm25, g25, g.cardX + g.cardW - 90);
  } else {  // 아래 가로 카드: 아이콘·기온·날씨·습도 / 미세 · 초미세
    int y = g.cardY;
    drawWeatherIcon(x0 + 20, y + 30, cat, dim);
    int tx = drawBig(tc, x0 + 50, y + 30, L_MD0, L_MD0, fg);
    drawLabelLeft(L_MDDEG, tx, y + 26, fg);
    drawLabelLeft(L_WX0 + cat, tx + 22, y + 30, fg);
    drawLabelLeft(L_L_HUMID, x0, y + 66, C.dim);
    drawAscii(hm, x0 + LABELS[L_L_HUMID].w + 6, y + 66, 2, fg);
    int hx = g.cardX + g.cardW / 2 + 4;  // 좁은 세로 화면: 숫자 없이 등급만
    pmRow(x0, y + 96, L_L_PM10, -1, g10, x0 + LABELS[L_L_PM10].w + 8);
    pmRow(hx, y + 96, L_L_PM25, -1, g25, hx + LABELS[L_L_PM25].w + 8);
  }
  if (dim) drawLabelLeft(L_CLK_OLD, g.cardX + g.cardW - 8 - LABELS[L_CLK_OLD].w, g.cardY + 10, C.dim);
}

void drawClockPage(bool force) {
  static int lastSec = -1, lastMin = -1;
  static uint32_t lastWx = 0;
  static bool lastHave = false, lastDot = false;
  struct tm t;
  bool have = netclock::getLocal(t);
  ClockGeo g = clockGeo();
  ClockColors C = clockColors();
  if (force || have != lastHave) {
    gfx->fillScreen(C.bg);
    drawClockTop(C, have ? &t : nullptr);
    drawClockFace(g.cx, g.cy, g.r, C, have ? &t : nullptr);
    lastSec = lastMin = -1;
    lastWx = 1;
    lastHave = have;
    if (!have) {  // 시간을 모름 → 안내 (누르면 바로 시간 맞추기)
      drawLabel(L_TIME_CHECK, g.timeCx, g.timeCy, 0xFD20);
      drawLabel(L_TIME_CHECK2, g.timeCx, g.timeCy + 26, C.dim);
    }
  }
  if (have && t.tm_sec != lastSec) {
    bool minuteChanged = t.tm_min != lastMin;
    // 초침이 없고 그림판도 없으면 분이 바뀔 때만 (깜빡임 줄이기)
    if (minuteChanged || clockSec || faceCanvas) drawClockFace(g.cx, g.cy, g.r, C, &t);
    if (minuteChanged) {  // 위 줄 날짜 + 큰 시각
      lastMin = t.tm_min;
      drawClockTop(C, &t);
      int h12 = t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12;
      char hm[8];
      snprintf(hm, sizeof(hm), "%d:%02d", h12, t.tm_min);
      uint16_t ap = t.tm_hour < 12 ? L_AM2 : L_PM2;
      int bw = bigW(hm, L_BD0, L_BDC), aw = LABELS[ap].w;
      int x = g.timeCx - (aw + 10 + bw) / 2;
      gfx->fillRect(g.land ? 2 * g.r + 20 : 0, g.timeCy - 30, g.land ? gfx->width() - (2 * g.r + 20) : gfx->width(), 60, C.bg);
      drawLabelLeft(ap, x, g.timeCy + 6, C.text);
      drawBig(hm, x + aw + 10, g.timeCy, L_BD0, L_BDC, C.text);
    }
    lastSec = t.tm_sec;
  }
  // 상태 점이 바뀌면 위 줄 다시
  bool dotNow = netclock::recentlySynced() || netclock::state() == netclock::ST_CONNECTING;
  if (dotNow != lastDot) {
    lastDot = dotNow;
    drawClockTop(C, have ? &t : nullptr);
  }
  // 날씨 카드 (받은 시각이 바뀌었거나 1분마다)
  const netclock::Weather &w = netclock::weather();
  uint32_t key = (w.valid ? w.fetchedAt : 7) + (uint32_t)(millis() / 60000);
  if (key != lastWx) {
    lastWx = key;
    drawClockCard(g, C);
  }
}

// 와이파이·날씨 화면: 제목 줄 오른쪽에 상태(연결 잘 됨 / 실패 이유), 저장된 와이파이 3줄
void drawWifiStatus() {
  if (page != PAGE_WIFI) return;
  int cy = 18;
  gfx->fillRect(230, 2, LCD_W - 232, 32, C_BAR);
  uint16_t lab = NO_LABEL, col = C_DIM_TEXT;
  int r = netclock::connectResult();
  if (netclock::state() == netclock::ST_CONNECTING || (wifiTried && r == 0)) { lab = L_W_TRYING; col = C_STAR; }
  else if (netclock::lastError() == 1) { lab = L_W_ERR_PW; col = C_WARN; }
  else if (netclock::lastError() == 2) { lab = L_W_ERR_NOAP; col = C_WARN; }
  else if (netclock::lastError() == 3) { lab = L_W_ERR_NET; col = C_WARN; }
  else if (netclock::recentlySynced() || r == 1) { lab = L_W_OK; col = C_OK; }
  if (lab != NO_LABEL) drawLabelLeft(lab, LCD_W - 12 - LABELS[lab].w, cy, col);
}

void drawWifiPage() {
  gfx->fillRect(0, 0, LCD_W, 36, C_BAR);
  drawLabelLeft(L_W_TITLE, 12, 18, C_INK);
  drawWifiStatus();
  int n = netclock::savedCount();
  if (!n) drawLabelLeft(L_W_EMPTY, 14, 62, C_DIM_TEXT);
  for (int i = 0; i < n; i++) {  // 저장된 와이파이 (위가 최근)
    int y = 44 + i * 36;
    gfx->fillRoundRect(GAP, y, LCD_W - 2 * GAP - 90, 32, 8, PRES_COLOR);
    char nm[26];
    snprintf(nm, sizeof(nm), "%.24s", netclock::savedSsid(i));
    for (char *c = nm; *c; c++) if ((uint8_t)*c >= 0x80) *c = '?';
    drawAscii(nm, GAP + 10, y + 16, 2, C_TEXT);
  }
  for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
}

void drawWifiScanPage() {
  gfx->fillRect(0, 0, LCD_W, 34, RGB(20, 120, 170));
  drawLabelLeft(L_W_SCAN_TITLE, 12, 17, C_TEXT);
  drawLabelLeft(L_W_HELP2, LCD_W - 10 - LABELS[L_W_HELP2].w, 17, C_TEXT);
  int n = netclock::scanResult();
  if (n < 0) drawLabel(L_WIFI_SCANNING, LCD_W / 2, 120, C_STAR);
  else if (n == 0) drawLabel(L_WIFI_NOT_FOUND, LCD_W / 2, 120, C_DIM_TEXT);
  drawLabelLeft(L_W_HELP1, 10, 220, C_DIM_TEXT);
  for (uint8_t i = 0; i < targetCount; i++) drawTarget(i, 0);
}

void drawKeyboardField() {
  gfx->fillRoundRect(GAP, 38, LCD_W - 2 * GAP, 34, 8, C_TEXT);
  char shown[40];
  size_t n = strlen(pwBuf);
  snprintf(shown, sizeof(shown), "%s", n > 34 ? pwBuf + n - 34 : pwBuf);  // 비밀번호는 보이게 (틀리지 않게)
  drawAscii(shown, 14, 55, 2, C_DARK);
  int cx = 14 + asciiW(shown, 2) + 3;
  gfx->fillRect(cx, 45, 3, 20, RGB(20, 120, 170));  // 커서
  char cnt[4];
  snprintf(cnt, sizeof(cnt), "%d", (int)n);
  drawAscii(cnt, LCD_W - 14 - asciiW(cnt, 1), 64, 1, C_WAIT);
}

// 시계 맞추기 값 (가운데 줄)
int daysIn(int y, int m) {
  static const uint8_t D[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return m == 1 && leap ? 29 : D[m];
}

void drawClockSetValues() {
  const int cw = (LCD_W - GAP * 6) / 5;
  gfx->fillRect(0, 106, LCD_W, 42, C_BG);
  int v[5] = {editTm.tm_year + 1900, editTm.tm_mon + 1, editTm.tm_mday, editTm.tm_hour, editTm.tm_min};
  for (int i = 0; i < 5; i++) {
    char s[6];
    snprintf(s, sizeof(s), i == 0 ? "%d" : "%02d", v[i]);
    drawAscii(s, GAP + i * (cw + GAP) + (cw - asciiW(s, 3)) / 2, 127, 3, C_INK);
  }
}

void adjustClockField(int field, int d) {
  struct tm &t = editTm;
  switch (field) {
    case 0: t.tm_year = constrain(t.tm_year + d, 124, 199); break;
    case 1: t.tm_mon = (t.tm_mon + d + 12) % 12; break;
    case 2: { int n = daysIn(t.tm_year + 1900, t.tm_mon); t.tm_mday = (t.tm_mday - 1 + d + n) % n + 1; break; }
    case 3: t.tm_hour = (t.tm_hour + d + 24) % 24; break;
    case 4: t.tm_min = (t.tm_min + d + 60) % 60; break;
  }
  int n = daysIn(t.tm_year + 1900, t.tm_mon);
  if (t.tm_mday > n) t.tm_mday = n;
  drawClockSetValues();
}

void openClockSet() {
  csetBack = page == PAGE_WIFI ? PAGE_WIFI : PAGE_CLOCK;
  if (!netclock::getLocal(editTm)) {  // 한 번도 안 맞췄으면 2026-01-01 09:00 부터
    memset(&editTm, 0, sizeof(editTm));
    editTm.tm_year = 126;
    editTm.tm_mday = 1;
    editTm.tm_hour = 9;
  }
  editTm.tm_sec = 0;
  page = PAGE_CLOCKSET;
  drawPage();
}

void drawNumpadValue() {
  int x = 12 + LABELS[L_NP_TITLE].w + 16;
  gfx->fillRect(x, 2, LCD_W - 4 - 90 - 8 - x, BAR_H - 4, C_BAR);
  drawAscii(numBuf[0] ? numBuf : "_", x, BAR_H / 2, 3, C_ACCENT);
}

void drawProbe(bool full) {
  if (full) {
    drawLabelLeft(L_BAT_TITLE, 10, 16, C_INK);
    drawLabelLeft(L_BAT_HELP, 10, 40, C_DIM_TEXT);
  }
  const int n = sizeof(BAT_PROBE_PINS);
  for (int i = 0; i < n; i++) {
    int col = i / 7, row = i % 7;
    int x = 14 + col * 236, cy = 66 + row * 24;
    uint8_t pin = BAT_PROBE_PINS[i];
    uint32_t mv = analogReadMilliVolts(pin);
    char s[24];
    snprintf(s, sizeof(s), "GPIO%-2d %4lu mV", pin, (unsigned long)mv);
    uint16_t c = (mv >= 1400 && mv <= 2200) ? C_STAR : C_INK;
    drawAscii(s, x, cy, 2, c, C_BG);
  }
}

// ---------------------------------------------------------------------------
// 즐겨찾기 (NVS "favs" = 항목 번호 바이트 배열)
// ---------------------------------------------------------------------------
void saveFavs() { prefs.putBytes("favs", favs, favCount); }

void loadFavs() {
  uint8_t buf[MAX_FAVS];
  size_t n = prefs.getBytes("favs", buf, sizeof(buf));
  favCount = 0;
  for (size_t i = 0; i < n && favCount < MAX_FAVS; i++)
    if (buf[i] < I_COUNT && !isFav(buf[i])) favs[favCount++] = buf[i];
}

void toggleFav(uint8_t item) {
  for (uint8_t i = 0; i < favCount; i++) {
    if (favs[i] == item) {
      memmove(&favs[i], &favs[i + 1], favCount - i - 1);
      favCount--;
      saveFavs();
      toast(L_FAV_REMOVED, ITEMS[item].label, C_DIM_TEXT);
      return;
    }
  }
  if (favCount >= MAX_FAVS) {
    toast(L_FAV_FULL, NO_LABEL, C_WARN);
    return;
  }
  favs[favCount++] = item;
  saveFavs();
  toast(L_FAV_ADDED, ITEMS[item].label, C_STAR);
}

// ---------------------------------------------------------------------------
// 동작
// ---------------------------------------------------------------------------
bool sendCmd(KeyCmd cmd) {
  if (!blekb::connected()) {
    Serial.printf("[KEY] mod=0x%02X key=0x%02X (not connected)\n", cmd.mod, cmd.key);
    toast(L_S_NOT_CONNECTED, NO_LABEL, C_WARN);
    return false;
  }
  Serial.printf("[KEY] mod=0x%02X key=0x%02X\n", cmd.mod, cmd.key);
  blekb::send(cmd);
  return true;
}

bool sendConsumer(uint16_t usage) {
  if (!blekb::connected()) {
    Serial.printf("[CC] 0x%03X (not connected)\n", usage);
    toast(L_S_NOT_CONNECTED, NO_LABEL, C_WARN);
    return false;
  }
  Serial.printf("[CC] 0x%03X\n", usage);
  blekb::sendConsumer(usage);
  return true;
}

void timerStart(uint16_t sec) {
  timer.start((uint32_t)sec * 1000);
  timerDoneAt = 0;
}

// 키를 보낸 뒤 리모컨 쪽 남은 시간 표시도 같은 규칙으로 맞춤 (PC 앱 adjust_timer 등과 동일)
void applyLocal(const Item &it) {
  if (it.act == A_TOOL) {
    if (it.arg == TOOL_TIMER1) timerStart(TIMER_PRESETS_S[0]);
    else if (it.arg == TOOL_TIMER3) timerStart(TIMER_PRESETS_S[1]);
    else if (it.arg == TOOL_TIMER_OFF) timer.on = false;
  } else if (it.act == A_EXTRA) {
    switch (it.arg) {
      case EX_TIMER5: timerStart(TIMER_PRESETS_S[2]); break;
      case EX_TIMER10: timerStart(TIMER_PRESETS_S[3]); break;
      case EX_TIMER_PLUS:
        if (timer.on) timer.add(60000); else timerStart(60);
        break;
      case EX_TIMER_MINUS: timer.add(-60000); break;
      case EX_TIMER_PAUSE: timer.togglePause(); break;
      case EX_STUDY:
        if (study.on) {
          study.togglePause();
        } else {
          studyFocus = true;
          studySets = 1;
          studyTotalMs = studyNewPhaseMs();
          study.start(studyTotalMs);
          hourglass::setBreak(false);
          hourglass::reset();
        }
        break;
      case EX_STUDY_STOP: study.on = false; break;
    }
  }
  if (page == PAGE_TIME) drawTimeDisplay(true);
}

bool isTimeItem(const Item &it) {  // 블루투스가 끊겨도 리모컨 혼자 세는 항목
  if (it.act == A_TOOL) return it.arg == TOOL_TIMER1 || it.arg == TOOL_TIMER3 || it.arg == TOOL_TIMER_OFF;
  return it.act == A_EXTRA && it.arg >= EX_TIMER5 && it.arg <= EX_STUDY_STOP;
}

// 절전 (딥슬립): 화면·백라이트 끄고, BOOT 버튼이나 화면 터치(GT911 INT)로 깨어남 → 다시 부팅
void goSleep() {
  applyRot(false);
  gfx->fillScreen(C_BG);
  drawLabel(L_SLEEP_MSG, LCD_W / 2, LCD_H / 2, C_INK);
  Serial.println("[SLEEP] deep sleep");
  delay(1500);
  while (digitalRead(PIN_BOOT_BTN) == LOW || touch.isTouched) {  // 손을 뗄 때까지
    touch.read();
    delay(20);
  }
  delay(200);
  gfx->displayOff();
  ledcDetachPin(PIN_LCD_BL);
  pinMode(PIN_LCD_BL, OUTPUT);
  digitalWrite(PIN_LCD_BL, LOW);
  gpio_hold_en((gpio_num_t)PIN_LCD_BL);  // 잠든 동안 백라이트 꺼진 채로
  gpio_deep_sleep_hold_en();
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BOOT_BTN, 0);
  // 터치 INT 의 '평소' 높낮이를 100ms 동안 확인하고 그 반대가 되면 깨어나기.
  // (2026-12-02: 평소 HIGH 일 때만 켜던 예전 방식은 실제 보드에서 터치로 안 깨어났음 → GT911 INT 가 평소 LOW 로 추정)
  pinMode(PIN_TOUCH_INT, INPUT);
  int highs = 0;
  for (int i = 0; i < 20; i++) {
    highs += digitalRead(PIN_TOUCH_INT);
    delay(5);
  }
  if (highs == 20)
    esp_sleep_enable_ext1_wakeup(1ULL << PIN_TOUCH_INT, ESP_EXT1_WAKEUP_ANY_LOW);
  else if (highs == 0)
    esp_sleep_enable_ext1_wakeup(1ULL << PIN_TOUCH_INT, ESP_EXT1_WAKEUP_ANY_HIGH);
  Serial.printf("[SLEEP] touch INT idle highs=%d/20 -> touch wake %s\n", highs,
                highs == 20 ? "on LOW" : highs == 0 ? "on HIGH" : "off (unstable)");
  Serial.flush();
  esp_deep_sleep_start();
}

void openClock() {
  if (page == PAGE_CLOCK) return;
  if (isTabPage(page)) returnPage = page;
  favEdit = false;
  page = PAGE_CLOCK;
  drawPage();
}

void openPopup(uint8_t which) {
  backlight(BL_LEVELS[brightIdx]);
  popup = which;
  popupAt = millis();
  targetCount = 0;
  buildPage();
  drawPopup();
}

void closePopup() {
  popup = 0;
  drawPage();
}

// 공부 타이머를 새 시간으로 처음부터 (블루투스가 되면 PC 모래시계도 다시 시작 — PC 는 config.yaml 시간)
void restartStudy(uint8_t focusMin, uint8_t breakMin) {
  studyFocusMin = focusMin;
  studyBreakMin = breakMin;
  prefs.putUChar("pomoF", focusMin);
  prefs.putUChar("pomoB", breakMin);
  if (blekb::connected()) {
    sendCmd(cmdExtra(EX_STUDY_STOP));
    delay(40);
    sendCmd(cmdExtra(EX_STUDY));
  }
  studyFocus = true;
  studySets = 1;
  studyTotalMs = studyNewPhaseMs();
  study.start(studyTotalMs);
  hourglass::setBreak(false);
  hourglass::reset();
}

void openClockMenu() {
  backlight(BL_LEVELS[brightIdx]);
  page = PAGE_CLOCKMENU;
  drawPage();
}

void openWifi(Page back) {
  wifiBack = back;
  wifiTried = false;
  delArmed = -1;
  page = PAGE_WIFI;
  drawPage();
}

void leaveClock() {  // 시계 화면에서 나가기 → 원래 탭, 밝기 원래대로
  page = returnPage;
  backlight(BL_LEVELS[brightIdx]);
  drawPage();
}

void openNumpad() {
  returnPage = isTabPage(page) ? page : returnPage;
  page = PAGE_NUMPAD;
  numBuf[0] = 0;
  drawPage();
}

void closeOverlayPage() {  // 번호 이동 / 설정 → 원래 탭
  page = returnPage;
  drawPage();
}

void runItem(uint8_t id, bool isLong) {
  const Item &it = ITEMS[id];
  switch (it.act) {
    case A_REACT:
      if (sendCmd(isLong ? cmdReactionLong(it.arg) : cmdReaction(it.arg)))
        toast(it.label, isLong ? L_T_COMBO : NO_LABEL);
      break;
    case A_TOOL:
      if (it.arg == TOOL_SCORE_RESET && !isLong) {
        toast(L_H_RESET_HOLD, NO_LABEL, C_WARN);
      } else if (sendCmd(cmdTool(it.arg))) {
        toast(it.label, NO_LABEL, it.arg == TOOL_SCORE_RESET ? C_WARN : C_LONG);
        applyLocal(it);
      } else if (isTimeItem(it)) {
        applyLocal(it);  // 연결이 안 돼도 리모컨 타이머는 동작
      }
      break;
    case A_EXTRA:
      if (sendCmd(cmdExtra(it.arg))) {
        toast(it.label);
        applyLocal(it);
      } else if (isTimeItem(it)) {
        applyLocal(it);
      }
      break;
    case A_TEAM:
      if (sendCmd(isLong ? cmdTeamMinus(it.arg) : cmdTeamPlus(it.arg)))
        toast(it.label, isLong ? L_MINUS1 : L_PLUS1, isLong ? C_WARN : C_OK);
      break;
    case A_KEY:
      if (sendCmd({it.mod, it.key})) toast(it.label);
      break;
    case A_CONS:
      if (sendConsumer(it.arg)) toast(it.label);
      break;
    case A_GOTO:
      openNumpad();
      break;
    case A_CLOCK:
      openClock();
      break;
    case A_SLEEP:
      goSleep();
      break;
  }
}

// 모래시계 크게 보기 화면에서 짧게 누르기: 공부 타이머 시작 / 멈춤·계속 (연결 안 돼도 동작)
void studyTap() {
  const Item &it = ITEMS[I_STUDY];
  if (blekb::connected()) sendCmd(cmdExtra(EX_STUDY));
  applyLocal(it);
  drawStudyPage(true);
}

uint32_t longThreshold(const Target &t) {
  if (t.kind != K_ITEM || favEdit) return 0;
  if (t.idx == I_SCORE_RESET) return RESET_PRESS_MS;
  Act a = ITEMS[t.idx].act;
  if (a == A_REACT || a == A_TEAM) return LONG_PRESS_MS;
  return 0;  // 길게 누르기 없음
}

void openSettings() {
  if (page == PAGE_SETTINGS) return;
  if (isTabPage(page)) returnPage = page;
  favEdit = false;
  page = PAGE_SETTINGS;
  btArmUntil = 0;
  drawPage();
}

void numpadGo() {
  if (!numBuf[0]) return;
  if (!blekb::connected()) {
    toast(L_S_NOT_CONNECTED, NO_LABEL, C_WARN);
    return;
  }
  for (char *p = numBuf; *p; p++) {
    uint8_t key = *p == '0' ? KEY_0 : (uint8_t)(KEY_1 + (*p - '1'));
    sendCmd({MOD_NONE, key});
    delay(30);
  }
  sendCmd({MOD_NONE, KEY_ENTER});
  closeOverlayPage();
  toast(L_P_GOTO);
}

void onTap(const Target &t) {
  switch (t.kind) {
    case K_TAB:
      if (page != t.idx) {
        page = (Page)t.idx;
        drawPage();
      }
      break;
    case K_FAVBTN:
      favEdit = !favEdit;
      drawPage();
      break;
    case K_PANEL:
      page = PAGE_STUDY;
      drawPage();
      break;
    case K_WIFI:
      if (t.idx >= WF_DEL) {  // 저장된 와이파이 지우기: 두 번 눌러야
        int i = t.idx - WF_DEL;
        if (delArmed == i && millis() - delArmedAt < 3000) {
          netclock::forget(i);
          delArmed = -1;
        } else {
          delArmed = i;
          delArmedAt = millis();
        }
        drawPage();
        break;
      }
      switch (t.idx) {
        case WF_ADD:
          wifiTried = false;
          netclock::startScan();
          page = PAGE_WIFISCAN;
          drawPage();
          break;
        case WF_LOC:
          cityBack = PAGE_WIFI;
          page = PAGE_CITY;
          drawPage();
          break;
        case WF_SYNC:
          netclock::syncNow();
          drawWifiStatus();
          break;
        case WF_CLOCKSET:
          openClockSet();
          break;
        case WF_BACK:
          page = wifiBack;
          if (page == PAGE_CLOCKMENU || page == PAGE_CLOCK) page = PAGE_CLOCK;
          drawPage();
          break;
        case WF_RESCAN:
          netclock::startScan();
          drawPage();
          break;
        case WF_MANUAL:  // 숨긴 와이파이: 이름부터
          netclock::endScan();
          kbForSsid = true;
          pwBuf[0] = 0;
          kbMode = 0;
          page = PAGE_KEYBOARD;
          drawPage();
          break;
        case WF_SCANCANCEL:
          netclock::endScan();
          page = PAGE_WIFI;
          drawPage();
          break;
      }
      break;
    case K_SCAN:
      strncpy(selSsid, netclock::scanSsid(t.idx), sizeof(selSsid) - 1);
      selSsid[sizeof(selSsid) - 1] = 0;
      if (!netclock::scanLocked(t.idx)) {  // 비밀번호 없는 와이파이
        wifiTried = true;
        netclock::tryConnect(selSsid, "");
        page = PAGE_WIFI;
        drawPage();
      } else {
        kbForSsid = false;
        pwBuf[0] = 0;
        kbMode = 0;
        page = PAGE_KEYBOARD;
        drawPage();
      }
      break;
    case K_KEY: {
      size_t n = strlen(pwBuf);
      if (t.idx < 36) {
        if (n < sizeof(pwBuf) - 1) { pwBuf[n] = kbChar(t.idx); pwBuf[n + 1] = 0; }
        drawKeyboardField();
      } else if (t.idx == KK_BKSP) {
        if (n) pwBuf[n - 1] = 0;
        drawKeyboardField();
      } else if (t.idx == KK_SPACE) {
        if (n < sizeof(pwBuf) - 1) { pwBuf[n] = ' '; pwBuf[n + 1] = 0; }
        drawKeyboardField();
      } else if (t.idx == KK_SHIFT) {
        kbMode = kbMode == 1 ? 0 : 1;
        drawPage();
      } else if (t.idx == KK_SYM) {
        kbMode = kbMode == 2 ? 0 : 2;
        drawPage();
      } else if (t.idx == KK_CANCEL) {
        netclock::endScan();
        page = PAGE_WIFI;
        drawPage();
      } else if (t.idx == KK_CONNECT) {
        if (kbForSsid) {  // 이름을 받았으면 다음은 비밀번호
          if (!n) break;
          strncpy(selSsid, pwBuf, sizeof(selSsid) - 1);
          selSsid[sizeof(selSsid) - 1] = 0;
          kbForSsid = false;
          pwBuf[0] = 0;
          drawPage();
        } else {
          wifiTried = true;
          netclock::tryConnect(selSsid, pwBuf);
          page = PAGE_WIFI;
          drawPage();
        }
      }
      break;
    }
    case K_CSET:
      if (t.idx < 10) {
        if (!repeatAt) adjustClockField(t.idx % 5, t.idx < 5 ? 1 : -1);  // 길게 눌러 반복한 뒤에는 뗄 때 한 번 더 안 함
      } else if (t.idx == CS_NET_BTN) {  // 인터넷 시간: 와이파이로 바로 받기
        netclock::syncNow();
        page = csetBack;
        drawPage();
      } else {
        if (t.idx == CS_SAVE_BTN) netclock::setManualTime(editTm);
        page = csetBack;
        drawPage();
      }
      break;
    case K_MENU:
      switch (t.idx) {
        case MN_SET: popup = 0; openClockSet(); break;
        case MN_WIFI: popup = 0; openWifi(PAGE_CLOCK); break;
        case MN_THEME:
          setTheme(themeValue() ^ 1);  // 시계 메뉴: 밝게/어둡게만 바꾸고 색 반전은 그대로
          popupAt = millis();
          drawPage();
          break;
        case MN_SEC:
          clockSec = !clockSec;
          prefs.putBool("csec", clockSec);
          popupAt = millis();
          drawPage();
          break;
        case MN_DIR: case SM_DIR:
          dirFor = t.idx == SM_DIR ? 1 : 0;
          popup = 0;
          page = PAGE_CLOCKDIR;
          drawPage();
          break;
        case MN_CLOSE: case SM_CLOSE: closePopup(); break;
        case MN_EXIT: popup = 0; leaveClock(); break;
        case SM_EXIT: popup = 0; page = PAGE_TIME; drawPage(); break;
        case SM_TOGGLE:
          popup = 0;
          studyTap();
          break;
        case SM_RESTART: restartStudy(studyFocusMin, studyBreakMin); closePopup(); break;
        case SM_P25: restartStudy(25, 5); closePopup(); break;
        case SM_P50: restartStudy(50, 10); closePopup(); break;
        case SM_P15: restartStudy(15, 3); closePopup(); break;
        case SM_ADD5:
          if (study.on) {  // 지금 단계에 5분 더 (리모컨만 — PC 에는 이 키가 없음)
            study.add(300000);
            studyTotalMs += 300000;
          }
          closePopup();
          break;
      }
      break;
    case K_CITY:
      cityIdx = t.idx;
      prefs.putUChar("city", cityIdx);
      netclock::setCity(cityIdx);
      page = cityBack;
      drawPage();
      break;
    case K_ITEM:
      if (favEdit) {
        toggleFav(t.idx);
        if (page == PAGE_FAV) drawPage();
        else for (uint8_t i = 0; i < targetCount; i++)
          if (targets[i].kind == K_ITEM && targets[i].idx == t.idx) drawTarget(i, 0);
      } else {
        runItem(t.idx, false);
      }
      break;
    case K_NUM: {
      size_t n = strlen(numBuf);
      if (t.idx < 10) {
        if (n < 3) { numBuf[n] = '0' + t.idx; numBuf[n + 1] = 0; }
        drawNumpadValue();
      } else if (t.idx == NK_DEL) {
        if (n) numBuf[n - 1] = 0;
        drawNumpadValue();
      } else if (t.idx == NK_GO) {
        numpadGo();
      } else {
        closeOverlayPage();
      }
      break;
    }
    case K_SET:
      switch (t.idx) {
        case SET_FLIP:
          touchFlip = !touchFlip;
          prefs.putBool("flip", touchFlip);
          Serial.printf("[TOUCH] flip=%d\n", touchFlip);
          drawPage();
          toast(L_S_TOUCH_FLIP, NO_LABEL, C_WARN);
          break;
        case SET_BRIGHT:
          brightIdx = (brightIdx + 1) % 3;
          prefs.putUChar("bright", brightIdx);
          backlight(BL_LEVELS[brightIdx]);
          drawPage();
          break;
        case SET_DIM:
          dimIdx = (dimIdx + 1) % DIM_OPTION_COUNT;
          prefs.putUChar("dim", dimIdx);
          drawPage();
          break;
        case SET_BT:
          if (btArmUntil && millis() < btArmUntil) {
            Serial.println("[BLE] clear bonds + restart");
            blekb::clearBonds();
            delay(300);
            ESP.restart();
          }
          btArmUntil = millis() + 3000;
          toast(L_SET_BT_AGAIN, NO_LABEL, C_WARN);
          break;
        case SET_BAT:
          page = PAGE_BATPROBE;
          drawPage();
          break;
        case SET_WIFI:
          openWifi(PAGE_SETTINGS);
          break;
        case SET_THEME:  // 어둡게 → 밝게 → 어둡게·색 반전 → 밝게·색 반전
          setTheme((themeValue() + 1) & 3);
          drawPage();
          break;
        case SET_CITY:
          cityBack = PAGE_SETTINGS;
          page = PAGE_CITY;
          drawPage();
          break;
        default:
          closeOverlayPage();
          break;
      }
      break;
  }
}

void onLong(const Target &t) {
  if (t.kind == K_ITEM) runItem(t.idx, true);
}

void onCombo() {
  if (sendCmd(cmdTool(TOOL_COMBO))) toast(L_T_COMBO, NO_LABEL, C_WARN);
}

// ---------------------------------------------------------------------------
// 배터리
// ---------------------------------------------------------------------------
int pctFromMv(int mv) {
  static const int16_t V[] = {3300, 3500, 3600, 3700, 3800, 3900, 4000, 4100, 4200};
  static const int8_t P[] = {0, 6, 15, 30, 48, 63, 78, 90, 100};
  if (mv <= V[0]) return 0;
  for (int i = 1; i < 9; i++)
    if (mv <= V[i]) return P[i - 1] + (P[i] - P[i - 1]) * (mv - V[i - 1]) / (V[i] - V[i - 1]);
  return 100;
}

void updateBattery() {
#if PIN_BAT_ADC >= 0
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BAT_ADC);
  int mv = (int)(sum / 8 * BAT_DIVIDER);
  batMv = batMv ? (batMv * 3 + mv) / 4 : mv;
  int pct = pctFromMv(batMv);
  bool chg;
#if PIN_BAT_CHG >= 0
  chg = digitalRead(PIN_BAT_CHG) == LOW;
#else
  // 충전 표시선이 없음: PC USB 가 꽂혀 있으면(USB 신호 감지) 충전 중, 아니면 전압 추세로 추정(1분 사이 +15mV 이상 = 충전기)
  // (USB 가 꽂힌 동안 GPIO5 는 충전 전압을 읽어 % 가 높게 나옴 — 번개 표시로 구분)
  int oldest = batHistN == 30 ? batHist[batHistI] : (batHistN ? batHist[0] : batMv);
  chg = batMv - oldest > 15;
#if ARDUINO_USB_MODE
  if (HWCDC::isPlugged()) chg = true;
#endif
#endif
  static uint32_t lastBatLog = 0;
  if (!lastBatLog || millis() - lastBatLog >= 30000) {  // 배터리 점검용: 30초마다 시리얼에 원시값
    lastBatLog = millis();
    Serial.printf("[BAT] pin%d raw=%dmV bat=%dmV avg=%dmV pct=%d chg=%d | BLE peer=%s\n", PIN_BAT_ADC,
                  (int)(sum / 8), mv, batMv, pct, (int)chg, blekb::peerAddress());
  }
  batHist[batHistI] = batMv;
  batHistI = (batHistI + 1) % 30;
  if (batHistN < 30) batHistN++;
  if (pct != batPct || chg != batCharging) {
    bool pctChanged = pct != batPct;
    batPct = pct;
    batCharging = chg;
    if (pctChanged) blekb::setBattery((uint8_t)pct);
    if (isTabPage(page) || page == PAGE_SETTINGS) drawStatus();
  }
#endif
}

// ---------------------------------------------------------------------------
// 터치 처리
// ---------------------------------------------------------------------------
void mapTouch(int &x, int &y) {
#if TOUCH_MIRROR_X
  x = LCD_W - 1 - x;
#endif
#if TOUCH_MIRROR_Y
  y = LCD_H - 1 - y;
#endif
  if (touchFlip) {
    x = LCD_W - 1 - x;
    y = LCD_H - 1 - y;
  }
  x = constrain(x, 0, LCD_W - 1);
  y = constrain(y, 0, LCD_H - 1);
}

void wake() {
  dimmed = false;
  backlight(BL_LEVELS[brightIdx]);
}

void handleTouch() {
  touch.read();
  uint32_t now = millis();

  if (touch.isTouched && touch.touches > 0) {
    int x = touch.points[0].x, y = touch.points[0].y;
#if DEBUG_TOUCH
    int rx = x, ry = y;
#endif
    mapTouch(x, y);
    lastTouchX = x;
    lastTouchY = y;
#if DEBUG_TOUCH
    gfx->fillCircle(x, y, 3, C_LONG);
    static uint32_t lastLog = 0;
    if (now - lastLog > 150) {
      lastLog = now;
      Serial.printf("[TOUCH] n=%d raw=(%d,%d) mapped=(%d,%d)\n", touch.touches, rx, ry, x, y);
    }
#endif
    if (page == PAGE_SETTINGS && !dimmed && hitTest(x, y) < 0) gfx->fillCircle(x, y, 4, C_LONG);  // 터치 확인 점
    lastActivity = now;

    if (!touching) {  // 새 터치 시작
      touching = true;
      downAt = now;
      fired = false;
      touchConsumed = false;
      if (dimmed) {  // 어두운 화면을 깨우는 첫 터치는 버튼으로 쓰지 않음
        wake();
        touchConsumed = true;
        downTarget = -1;
        return;
      }
      if (page == PAGE_CLOCK || page == PAGE_STUDY) {
        if (popup) {  // 메뉴가 떠 있으면: 돌아간 화면 좌표로 바꿔 버튼 찾기
          int rx = x, ry = y;
          toRot(rx, ry);
          standaloneTouch = false;
          popupTouch = true;
          downTarget = hitTest(rx, ry);
          if (downTarget >= 0) drawTarget(downTarget, 1);
          popupAt = now;
          return;
        }
        standaloneTouch = true;  // 화면 어디든: 메뉴 열기 (모래시계는 길게 = 나가기)
        downTarget = -1;
        return;
      }
      popupTouch = false;
      standaloneTouch = false;
      repeatAt = 0;
      downTarget = hitTest(x, y);
      if (downTarget >= 0) drawTarget(downTarget, 1);
      settingsHold = downTarget < 0 && isTabPage(page) && inSettingsZone(x, y);
      if (settingsHold) toast(L_H_SETTINGS_HOLD, NO_LABEL, C_INK);
      return;
    }

    if (touchConsumed || fired) return;

    if (standaloneTouch) {  // 길게: 시계 → 시계 맞추기, 모래시계 → 시간 탭으로
      if (now - downAt >= 1000 && page == PAGE_STUDY) {
        fired = true;
        page = PAGE_TIME;
        drawPage();
      }
      return;
    }

    if (downTarget >= 0 && targets[downTarget].kind == K_CSET && targets[downTarget].idx < 10 && now - downAt >= 500) {
      if (!repeatAt || now - repeatAt >= 110) {  // 시계 맞추기 +/- 길게 누르면 빠르게
        repeatAt = now;
        adjustClockField(targets[downTarget].idx % 5, targets[downTarget].idx < 5 ? 1 : -1);
      }
      return;
    }

    if (settingsHold) {  // 설정 칸 길게 누르기
      if (now - downAt >= SETTINGS_TOUCH_MS) {
        fired = true;
        settingsHold = false;
        toastShown = false;
        openSettings();
      }
      return;
    }

    if (page == PAGE_REACT && touch.touches >= 2 && !favEdit) {  // 두 손가락 콤보
      fired = true;
      if (downTarget >= 0) drawTarget(downTarget, 0);
      onCombo();
      return;
    }

    if (downTarget >= 0) {  // 길게 누르기
      uint32_t th = longThreshold(targets[downTarget]);
      if (th && now - downAt >= th) {
        fired = true;
        drawTarget(downTarget, 2);
        onLong(targets[downTarget]);
      }
    }
    return;
  }

  if (touching) {  // 손을 뗌
    touching = false;
    if (settingsHold) {
      settingsHold = false;
      toastShown = false;
      drawHint();
    }
    if (popupTouch) {
      popupTouch = false;
      if (downTarget >= 0) {
        Target t = targets[downTarget];
        drawTarget(downTarget, 0);
        downTarget = -1;
        if (!touchConsumed) onTap(t);
      } else if (!touchConsumed) {
        closePopup();  // 메뉴 바깥 = 닫기
      }
    } else if (standaloneTouch) {
      standaloneTouch = false;
      if (!fired && !touchConsumed) {
        if (page == PAGE_CLOCK) {
          if (!netclock::hasTime()) openClockSet();  // 시간을 모르면 바로 맞추기
          else openPopup(1);
        } else if (page == PAGE_STUDY) {
          openPopup(2);
        }
      }
    } else if (page == PAGE_CLOCKDIR && !touchConsumed) {
      // 아래로 둘 쪽 가장자리: 아래 = 기본, 위 = 180°, 왼쪽/오른쪽 = 90° (가운데 = 취소)
      int x = lastTouchX, y = lastTouchY;
      int o = -1;
      if (y > LCD_H - 70) o = 0;
      else if (y < 70) o = 2;
      else if (x < 100) o = 1;
      else if (x > LCD_W - 100) o = 3;
      if (o >= 0) {
        if (dirFor) { studyOrient = o; prefs.putUChar("sorient", studyOrient); }
        else { orient = o; prefs.putUChar("orient", orient); }
      }
      page = dirFor ? PAGE_STUDY : PAGE_CLOCK;
      drawPage();
    } else if (page == PAGE_BATPROBE && !touchConsumed) {
      page = PAGE_SETTINGS;
      drawPage();
    } else if (downTarget >= 0) {
      Target t = targets[downTarget];  // onTap 이 페이지를 바꾸면 targets 가 다시 만들어지므로 복사
      drawTarget(downTarget, 0);
      if (!fired && !touchConsumed) onTap(t);
    }
    downTarget = -1;
    repeatAt = 0;
  }
}

// BOOT 버튼: 짧게 = 모두 닫기 (설정/번호/편집 중에는 나가기), 3초 계속 누르기 = 설정 화면 열기
void handleBootButton() {
  static bool last = true;
  static uint32_t changedAt = 0;
  static bool holdDone = false;
  bool now = digitalRead(PIN_BOOT_BTN);
  if (now != last && millis() - changedAt > 30) {
    changedAt = millis();
    last = now;
    holdDone = false;
    if (!now) {
      lastActivity = millis();
      if (dimmed) wake();
      if (page == PAGE_KEYBOARD || page == PAGE_WIFISCAN) {
        netclock::endScan();
        page = PAGE_WIFI;
        drawPage();
        holdDone = true;
      } else if (page == PAGE_CLOCKSET) {
        page = csetBack;
        drawPage();
        holdDone = true;
      } else if ((page == PAGE_CLOCK || page == PAGE_STUDY) && popup) {
        closePopup();
        holdDone = true;
      } else if (page == PAGE_CLOCKMENU || page == PAGE_CLOCKDIR) {
        page = (page == PAGE_CLOCKDIR && dirFor) ? PAGE_STUDY : PAGE_CLOCK;
        drawPage();
        holdDone = true;
      } else if (page == PAGE_WIFI) {
        page = wifiBack == PAGE_SETTINGS ? PAGE_SETTINGS : PAGE_CLOCK;
        drawPage();
        holdDone = true;
      } else if (page == PAGE_CITY) {
        page = cityBack;
        drawPage();
        holdDone = true;
      } else if (page == PAGE_BATPROBE) {
        page = PAGE_SETTINGS;
        drawPage();
        holdDone = true;
      } else if (page == PAGE_CLOCK) {
        leaveClock();
        holdDone = true;
      } else if (page == PAGE_STUDY) {
        page = PAGE_TIME;
        drawPage();
        holdDone = true;
      } else if (page == PAGE_SETTINGS || page == PAGE_NUMPAD) {
        closeOverlayPage();
        holdDone = true;  // 나가려고 누른 버튼으로 설정이 다시 열리지 않게
      } else if (favEdit) {
        favEdit = false;
        drawPage();
      } else if (sendCmd(cmdTool(TOOL_DISMISS))) {
        toast(L_T_DISMISS);
      }
    }
  }
  if (!last && !holdDone && millis() - changedAt > SETTINGS_HOLD_MS) {
    holdDone = true;
    lastActivity = millis();
    openSettings();
  }
}

// 1초마다: 남은 시간 계산 + 화면 갱신
void tickTimers() {
  uint32_t now = millis();
  if (timer.on && !timer.paused && timer.leftMs() <= 0) {
    timer.on = false;
    timerDoneAt = now ? now : 1;
  }
  if (timerDoneAt && now - timerDoneAt >= 3000) timerDoneAt = 0;
  if (study.on && !study.paused && study.leftMs() <= 0) {  // 집중 ↔ 휴식 (PC 모래시계가 뒤집힘)
    studyFocus = !studyFocus;
    if (studyFocus) studySets++;
    studyTotalMs = studyNewPhaseMs();
    study.start(studyTotalMs);
    hourglass::flip();
    hourglass::setBreak(!studyFocus);
    if (page == PAGE_TIME) drawTimeDisplay(true);
    else if (page == PAGE_STUDY && !popup) drawStudyPage(true);
  }
  static int32_t lastHintSec = -3;
  int32_t sec = timer.on ? timer.leftMs() / 1000 : (study.on ? study.leftMs() / 1000 : -1);
  if (timerDoneAt) sec = -2;
  if ((page == PAGE_STUDY || page == PAGE_CLOCK) && popup) {
    if (millis() - popupAt > 8000) closePopup();
  } else if (page == PAGE_STUDY) {
    drawStudyPage(false);
  } else if (page == PAGE_CLOCK) {
    drawClockPage(false);
  } else if (page == PAGE_WIFISCAN) {
    static int lastScan = -2;
    int sc = netclock::scanResult();
    if (sc != lastScan) {  // 찾기가 끝나면 목록 다시 그림
      lastScan = sc;
      drawPage();
    }
  } else if (page == PAGE_WIFI) {
    static int lastRes = 2, lastErr = -1;
    static netclock::State lastSt = (netclock::State)255;
    static bool lastRecent = false;
    if (netclock::connectResult() != lastRes || netclock::state() != lastSt || netclock::lastError() != lastErr ||
        netclock::recentlySynced() != lastRecent) {
      bool savedChanged = netclock::connectResult() == 1 && lastRes != 1;
      lastRes = netclock::connectResult();
      lastSt = netclock::state();
      lastErr = netclock::lastError();
      lastRecent = netclock::recentlySynced();
      if (savedChanged) drawPage();  // 새로 저장된 와이파이를 목록에
      else drawWifiStatus();
    }
    if (delArmed >= 0 && millis() - delArmedAt > 3000) {  // '정말?' 3초 지나면 원래대로
      delArmed = -1;
      drawPage();
    }
  } else if (page == PAGE_TIME) {
    drawTimeDisplay(false);
  } else if (sec != lastHintSec && isTabPage(page) && !toastShown) {
    drawHintTimer();
  }
  lastHintSec = sec;
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
#if DEBUG_TOUCH
  while (!Serial && millis() < 3000) delay(10);  // USB CDC 호스트 연결 대기 (부팅 로그 확보용)
#endif
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  gpio_hold_dis((gpio_num_t)PIN_LCD_BL);  // 절전에서 깨어났으면 백라이트 핀 고정 풀기
  gpio_deep_sleep_hold_dis();
  Serial.printf("[BOOT] wake cause %d\n", (int)esp_sleep_get_wakeup_cause());
#if PIN_BAT_CHG >= 0
  pinMode(PIN_BAT_CHG, INPUT_PULLUP);
#endif
  prefs.begin("classreact", false);
  touchFlip = prefs.getBool("flip", false);
  brightIdx = prefs.getUChar("bright", 2);
  if (brightIdx > 2) brightIdx = 2;
  dimIdx = prefs.getUChar("dim", 0);
  if (dimIdx >= DIM_OPTION_COUNT) dimIdx = 0;
  cityIdx = prefs.getUChar("city", 0);
  if (cityIdx >= CITY_COUNT) cityIdx = 0;
  orient = prefs.getUChar("orient", 0) & 3;
  setTheme(prefs.getUChar("theme", 2), false);  // 기본 = 어둡게·색 반전 (2026-12-02 사용자 확인: 이 값에서 색이 맞음)
  clockSec = prefs.getBool("csec", true);
  studyOrient = prefs.getUChar("sorient", 0) & 3;
  studyFocusMin = prefs.getUChar("pomoF", POMO_FOCUS_MIN);
  studyBreakMin = prefs.getUChar("pomoB", POMO_BREAK_MIN);
  if (!studyFocusMin || studyFocusMin > 90) studyFocusMin = POMO_FOCUS_MIN;
  if (!studyBreakMin || studyBreakMin > 30) studyBreakMin = POMO_BREAK_MIN;
  Serial.printf("[MEM] heap %u, psram %u\n", ESP.getFreeHeap(), ESP.getFreePsram());
  loadFavs();

  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_LCD_BL, 0);
  backlight(BL_LEVELS[brightIdx]);

  if (!gfx->begin()) Serial.println("[LCD] init failed");
  gfx->invertDisplay(lcdInvert);
  gfx->fillScreen(C_BG);

  touch.begin();
  Wire.beginTransmission(0x5D);
  if (Wire.endTransmission() != 0) {
    Serial.println("[TOUCH] 0x5D no ack, retry 0x14");
    touch.begin(0x14);
  }
  touch.setRotation(ROTATION_NORMAL);
  Serial.printf("[TOUCH] flip=%d bright=%d dim=%d favs=%d (BOOT 3s = settings)\n", touchFlip, brightIdx, dimIdx,
                favCount);

  blekb::begin(BLE_DEVICE_NAME, BLE_MANUFACTURER);
  netclock::begin(cityIdx);
  hourglass::reset();

  updateBattery();
  lastActivity = millis();
  page = favCount ? PAGE_FAV : PAGE_REACT;  // 즐겨찾기가 있으면 ★ 탭으로 시작
  drawPage();
  Serial.println("[ClassReact] ready");
}

void loop() {
  uint32_t now = millis();
  handleTouch();
  handleBootButton();

  bool c = blekb::connected();
  if (c != lastConnected) {
    lastConnected = c;
    if (isTabPage(page)) {
      drawStatus();
      toast(c ? L_S_CONNECTED : L_S_WAITING, NO_LABEL, c ? C_OK : C_DIM_TEXT);
    } else if (page == PAGE_SETTINGS) {
      drawPage();
    }
  }
  if (toastShown && now > toastUntil) {
    toastShown = false;
    if (page != PAGE_NUMPAD) drawHint();
  }
  static uint32_t lastSec = 0, lastBat = 0, lastProbe = 0;
  if (now - lastSec >= 250) {
    lastSec = now;
    tickTimers();
  }
  if (now - lastBat >= 2000) {
    lastBat = now;
    updateBattery();
  }
  if (page == PAGE_BATPROBE && now - lastProbe >= 500) {
    lastProbe = now;
    drawProbe(false);
  }
  // 모래시계: 15Hz 로 계산, 보이는 화면이면 바뀐 칸만 그림
  static uint32_t lastHg = 0;
  if (study.on && now - lastHg >= 66) {
    lastHg = now;
    if (hourglass::step(studyFrac())) {
      int x, y, w, h;
      if (page == PAGE_TIME) {
        timeDisplayRect(x, y, w, h);
        hourglass::draw(gfx, x + (w - hourglass::pixelW(HG_K_SMALL)) / 2, y + 28, HG_K_SMALL, false, C_PANEL);
      } else if (page == PAGE_STUDY && !popup) {
        int hx, hy, k;
        studyHgGeom(hx, hy, k);
        hourglass::draw(gfx, hx, hy, k, false, C_BG);
      }
    }
  }
  netclock::loop(millis() - lastActivity);
  // handleTouch() 가 lastActivity 를 now 보다 늦은 millis() 로 갱신하므로 now 를 쓰면 unsigned 언더플로로 즉시 어두워짐
  uint32_t dimMs = DIM_OPTIONS_MS[dimIdx];
  if (dimMs && millis() - lastActivity > dimMs) {
    if (dimIdx == DIM_CLOCK_IDX) {  // 안 만지면 시계로
      if (isTabPage(page)) {
        openClock();
        backlight(BL_CLOCK);
      }
    } else if (!dimmed && page != PAGE_CLOCK) {
      dimmed = true;
      backlight(BL_DIM);
    } else if (dimmed && !timer.on && !study.on && millis() - lastActivity > dimMs + AUTO_SLEEP_AFTER_DIM_MS) {
      Serial.println("[SLEEP] auto (idle)");
      goSleep();
    }
  }
  delay(15);
}
