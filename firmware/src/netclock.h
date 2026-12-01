// Wi-Fi 로 인터넷 시간·날씨 받기 (탁상시계용) + 수동 시계 맞추기
// Wi-Fi 는 계속 켜 두지 않고, 동기화할 때만 잠깐 켜서 받은 뒤 끔 (배터리·블루투스 보호).
// Wi-Fi 등록: 리모컨에서 주변 Wi-Fi 를 찾아 고르고 화면 키보드로 비밀번호 입력 (최대 3개 저장).
#pragma once
#include <stdint.h>
#include <time.h>

namespace netclock {

struct Weather {
  bool valid = false;
  uint32_t fetchedAt = 0;   // millis()
  float tempC = 0;
  int humidity = 0;
  int code = -1;            // WMO weather code
  int pm10 = -1, pm25 = -1;
};

const int MAX_SAVED = 3;

void begin(uint8_t cityIdx);
void setCity(uint8_t cityIdx);   // 지역을 바꾸면 날씨를 곧 다시 받음
// loop() 에서 호출. idleMs = 마지막 터치 후 지난 시간 (터치 중엔 자동 동기화를 미룸)
void loop(uint32_t idleMs);

bool hasTime();                  // 인터넷이나 수동으로 시간을 맞춘 적이 있는지 (절전 후에도 유지)
bool getLocal(struct tm &t);
void setManualTime(const struct tm &t);
const Weather &weather();

int savedCount();
const char *savedSsid(int i);
void forgetAll();
void forget(int i);
bool isSaved(const char *ssid);
// 마지막 실패 이유: 0 없음, 1 비밀번호 확인, 2 와이파이를 못 찾음, 3 인터넷 응답 없음
int lastError();
int weatherError();             // 날씨 받기 실패 코드 (0 = 성공/아직)
bool recentlySynced();           // 35분 안에 시간·날씨를 받았는지 (상태 점 초록)

enum State : uint8_t { ST_IDLE, ST_CONNECTING, ST_OK, ST_FAIL, ST_NO_WIFI };
State state();
void syncNow();

// 주변 Wi-Fi 찾기
void startScan();
int scanResult();                // -1 찾는 중, 0 이상 = 찾은 개수 (신호 센 순)
const char *scanSsid(int i);
int scanRssi(int i);
bool scanLocked(int i);
void endScan();                  // Wi-Fi 화면을 나가면 Wi-Fi 끔

// 고른 Wi-Fi 에 연결해 보기 (성공하면 저장하고 시간·날씨 받기)
void tryConnect(const char *ssid, const char *pass);
int connectResult();             // 0 진행 중, 1 성공(저장됨), -1 실패, 2 시도 없음

}  // namespace netclock
