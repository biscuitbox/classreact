// ClassReact 리모컨 설정 — Guition JC4827W543 (ESP32-S3, 4.3" 480x272 NV3041A + GT911)
#pragma once
#include <Arduino.h>

// ---------------------------------------------------------------------------
// 1. 보드 핀 (JC4827W543C, ESPHome 커뮤니티 설정 기준 — 보드 리비전에 따라 다르면 수정)
// ---------------------------------------------------------------------------
#define PIN_LCD_CS    45
#define PIN_LCD_SCK   47
#define PIN_LCD_D0    21
#define PIN_LCD_D1    48
#define PIN_LCD_D2    40
#define PIN_LCD_D3    39
#define PIN_LCD_BL     1      // 백라이트 PWM

#define PIN_TOUCH_SDA  8
#define PIN_TOUCH_SCL  4
#define PIN_TOUCH_INT  3
#define PIN_TOUCH_RST 38

#define PIN_BOOT_BTN   0      // 보드의 BOOT 버튼 → "모두 닫기" 단축 버튼으로 사용

// ---------------------------------------------------------------------------
// 2. 화면/터치 방향
//    화면이 뒤집혀 보이면 LCD_ROTATION 을 0 <-> 2 로 바꾸세요 (NV3041A는 0/180°만 지원).
//    터치 위치가 어긋나면 TOUCH_MIRROR_X / Y 를 바꾸세요. (DEBUG_TOUCH 1 로 터치점 확인)
// ---------------------------------------------------------------------------
#define LCD_W 480
#define LCD_H 272
#define LCD_ROTATION   0
#define LCD_IPS        false   // 2026-12-02: true 이면 화면 전체 색이 반전돼 보였음 (초록→보라, 노랑→파랑) — 이 보드는 false
#define TOUCH_MIRROR_X 0
#define TOUCH_MIRROR_Y 0
#define DEBUG_TOUCH    0

// ---------------------------------------------------------------------------
// 3. 동작 시간
// ---------------------------------------------------------------------------
#define LONG_PRESS_MS      600     // 이 시간 이상 누르면 "길게 누르기"
#define RESET_PRESS_MS    2000     // 점수 초기화는 2초 길게
#define SETTINGS_HOLD_MS  3000     // BOOT 버튼 3초 길게 = 설정 화면
#define SETTINGS_TOUCH_MS 2000     // 오른쪽 위 "설정" 칸 2초 길게 = 설정 화면
#define TOAST_MS          1400
// 화면 밝기 3단계 / 자동 어둡게 시간 (설정 화면에서 고름, 리모컨에 저장)
static const uint8_t  BL_LEVELS[3] = {70, 160, 255};
// '안 만지면' 선택지: 1/3/10분 뒤 어둡게, 3분 뒤 시계로(DIM_CLOCK_IDX), 안 함(0)
static const uint32_t DIM_OPTIONS_MS[5] = {60000, 180000, 600000, 180000, 0};
#define DIM_OPTION_COUNT 5
#define DIM_CLOCK_IDX    3
#define BL_CLOCK            70     // 시계 화면 밝기
#define BL_DIM              12
// 어두워진 뒤 이만큼 더 안 만지면 자동 절전(딥슬립, BOOT 로 깨움). 타이머·공부 타이머가 돌 때와 '시계로'·'안 함' 일 때는 안 잠
#define AUTO_SLEEP_AFTER_DIM_MS 600000

#define BLE_DEVICE_NAME  "ClassReact"
#define BLE_MANUFACTURER "Classroom Maker"

// ---------------------------------------------------------------------------
// 4. 반응 버튼 → F13~F16 (PC 앱 config.yaml 의 reactions 순서와 반드시 같아야 함)
//    라벨 글자를 바꾸려면 tools/gen_labels.py 를 수정 후 다시 실행하세요.
// ---------------------------------------------------------------------------
#define REACTION_COUNT 4
#define CAT_POSITIVE   0
#define CAT_CORRECTIVE 1
#define CAT_CAPTION    2
#define CAT_FUN        3

static const uint8_t REACTION_TONE[4] = {
  CAT_POSITIVE,   // 1 최고!
  CAT_POSITIVE,   // 2 박수
  CAT_CORRECTIVE, // 3 아쉬워
  CAT_FUN,        // 4 웃음
};

#define TEAM_COUNT 6               // 모둠 수 (최대 6)

// ---------------------------------------------------------------------------
// 5. 타이머 (리모컨 화면에 남은 시간 표시용 — PC 앱 config.yaml 과 같게)
//    timer.presets [60, 180, 300, 600] / study.focus_minutes, break_minutes
// ---------------------------------------------------------------------------
static const uint16_t TIMER_PRESETS_S[4] = {60, 180, 300, 600};
#define POMO_FOCUS_MIN 25
#define POMO_BREAK_MIN 5

// ---------------------------------------------------------------------------
// 6. 배터리 (보드의 배터리 커넥터)
//    배터리 전압을 읽는 핀은 아직 확인 전 → -1 (표시 안 함).
//    설정 화면 → "배터리 핀 찾기" 에서 배터리를 뺐다 꽂을 때 1500~2100mV 로 바뀌는 핀을 찾아
//    PIN_BAT_ADC 에 적고, 그 핀 전압 × BAT_DIVIDER = 배터리 전압이 되도록 BAT_DIVIDER 를 맞추세요
//    (보통 저항 2개로 절반만 읽으므로 2.0).
//    PIN_BAT_CHG: 충전 IC 의 충전 중 표시 선이 연결된 핀(LOW = 충전 중). 없으면 -1 → 전압 추세로 추정.
// ---------------------------------------------------------------------------
#define PIN_BAT_ADC    5      // 2026-12-01 확인: GPIO5 = 배터리 전압의 절반 (완충 근처에서 2050~2100mV)
// 2026-12-02 배터리만 연결(USB 뺌, 막 충전한 상태)에서 GPIO5 = 2150~2200mV → ×2 면 4.3~4.4V 로 LiPo 최대(4.2V)보다 높음.
// ADC 가 몇 % 높게 읽는 것으로 보고 2175mV ≈ 4.2V 로 맞춤 (멀티미터로 재면 다시 맞출 것)
#define BAT_DIVIDER   1.93f
#define PIN_BAT_CHG   -1
// 배터리 핀 찾기 화면에서 전압을 보여줄 후보 핀 (화면·터치·USB·BOOT 핀 제외)
static const uint8_t BAT_PROBE_PINS[] = {2, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};

// ---------------------------------------------------------------------------
// 7. 탁상시계 (Wi-Fi 로 인터넷 시간 + Open-Meteo 날씨·미세먼지)
//    Wi-Fi 는 동기화할 때만 잠깐 켬. 설정 → Wi-Fi 설정에서 주변 Wi-Fi 를 골라 화면 키보드로 비밀번호 입력 (3개까지).
//    Wi-Fi 가 없으면 시계 화면을 길게 눌러 손으로 시계를 맞출 수 있음.
// ---------------------------------------------------------------------------
#define TZ_STRING     "KST-9"
#define NET_SYNC_MS   (30UL * 60 * 1000)   // 성공하면 30분마다
#define NET_RETRY_MS  (5UL * 60 * 1000)    // 실패하면 5분 뒤 다시
#define NET_IDLE_MS   10000                // 터치가 10초 이상 없을 때만 동기화 (버튼 반응 보호)

struct City { const char *name; float lat, lon; };
static const City CITIES[] = {
  {"Seoul", 37.57f, 126.98f},   {"Incheon", 37.46f, 126.71f}, {"Suwon", 37.26f, 127.03f},
  {"Chuncheon", 37.88f, 127.73f}, {"Gangneung", 37.75f, 128.88f}, {"Cheongju", 36.64f, 127.49f},
  {"Daejeon", 36.35f, 127.38f}, {"Cheonan", 36.81f, 127.11f}, {"Jeonju", 35.82f, 127.15f},
  {"Gwangju", 35.16f, 126.85f}, {"Mokpo", 34.81f, 126.39f},   {"Daegu", 35.87f, 128.60f},
  {"Pohang", 36.02f, 129.34f},  {"Ulsan", 35.54f, 129.31f},   {"Busan", 35.18f, 129.08f},
  {"Changwon", 35.23f, 128.68f}, {"Jeju", 33.50f, 126.53f},
};
#define CITY_COUNT 17   // gen_labels.py 의 CITY0~CITY16 과 같은 순서
