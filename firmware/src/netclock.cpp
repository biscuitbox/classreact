#include "netclock.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_sntp.h>
#include <sys/time.h>

#include "config.h"

namespace netclock {
namespace {

Preferences np;
String ssids[MAX_SAVED], passes[MAX_SAVED];
int nSaved = 0;
uint8_t city = 0;
Weather wx;
RTC_DATA_ATTR bool timeOk = false;  // 절전(딥슬립) 뒤에도 시계는 계속 감 → 맞춘 상태 유지
State st = ST_IDLE;

enum Phase : uint8_t { P_OFF, P_CONNECT, P_NTP, P_SCAN, P_TRY };
Phase phase = P_OFF;
uint32_t phaseAt = 0;
uint32_t nextSyncAt = 3000;  // 부팅 3초 뒤 첫 동기화 시도
int8_t tryIdx = 0;           // 자동 동기화: 저장된 Wi-Fi 를 차례로
String trySsid, tryPass;
int tryResult = 2;
int lastErr = 0;
int wxErr = 0;  // 마지막 날씨 받기 실패: HTTP 코드(-1 = 연결 실패), -200 = JSON, 0 = 성공
uint32_t lastOkAt = 0;

// 동기화가 끝나면 Wi-Fi 를 완전히 끔(배터리 절약). 2026-12-02 에 BLE 가 PC 에서 안 보이는 원인으로 의심해
// 끄지 않는 방식도 시험했지만 차이 없었음(폰에서는 보이고 그 PC 동글만 못 봄) → 원래대로.
void wifiOff() {
  if (WiFi.getMode() == WIFI_OFF) return;  // 부팅 직후처럼 아직 한 번도 안 켰으면 손대지 않음
  WiFi.scanDelete();
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
}

void finish(bool ok) {
  if (ok) { lastErr = 0; lastOkAt = millis(); }
  wifiOff();
  phase = P_OFF;
  st = ok ? ST_OK : ST_FAIL;
  nextSyncAt = millis() + (ok ? NET_SYNC_MS : NET_RETRY_MS);
  Serial.printf("[NET] sync %s, next in %lus\n", ok ? "ok" : "failed",
                (unsigned long)((ok ? NET_SYNC_MS : NET_RETRY_MS) / 1000));
}

bool getJson(const String &url, JsonDocument &doc) {
  WiFiClientSecure client;
  client.setInsecure();  // 공개 날씨 정보만 받으므로 인증서 검증 생략
  HTTPClient http;
  http.setTimeout(6000);
  http.useHTTP10(true);  // 서버가 chunked 로 보내면 getStream() 이 조각 크기까지 읽어 JSON 이 깨짐 → HTTP/1.0
  if (!http.begin(client, url)) { wxErr = -100; return false; }
  int code = http.GET();
  bool ok = false;
  if (code == 200) {
    DeserializationError e = deserializeJson(doc, http.getStream());
    ok = !e;
    if (e) { Serial.printf("[WX] json %s\n", e.c_str()); wxErr = -200; }
  } else {
    Serial.printf("[WX] http %d (heap %u)\n", code, ESP.getFreeHeap());
    wxErr = code;
  }
  http.end();
  return ok;
}

void fetchWeather() {
  const City &c = CITIES[city];
  char url[260];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
           "&current=temperature_2m,relative_humidity_2m,weather_code&timezone=Asia%%2FSeoul",
           c.lat, c.lon);
  JsonDocument doc;
  Weather w;
  if (getJson(url, doc)) {
    JsonObject cur = doc["current"];
    w.tempC = cur["temperature_2m"] | 0.0f;
    w.humidity = cur["relative_humidity_2m"] | 0;
    w.code = cur["weather_code"] | -1;
    w.valid = !cur.isNull();
  }
  snprintf(url, sizeof(url),
           "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.2f&longitude=%.2f"
           "&current=pm10,pm2_5&timezone=Asia%%2FSeoul",
           c.lat, c.lon);
  JsonDocument aq;
  if (getJson(url, aq)) {
    JsonObject cur = aq["current"];
    w.pm10 = cur["pm10"].isNull() ? -1 : (int)(cur["pm10"].as<float>() + 0.5f);
    w.pm25 = cur["pm2_5"].isNull() ? -1 : (int)(cur["pm2_5"].as<float>() + 0.5f);
  }
  if (w.valid) {
    wxErr = 0;
    w.fetchedAt = millis();
    wx = w;
    Serial.printf("[WX] %s %.1fC %d%% code=%d pm10=%d pm25=%d\n", c.name, w.tempC, w.humidity, w.code, w.pm10,
                  w.pm25);
  }
}

void saveAll() {
  for (int i = 0; i < MAX_SAVED; i++) {
    char k[8];
    snprintf(k, sizeof(k), "ssid%d", i);
    np.putString(k, i < nSaved ? ssids[i] : String());
    snprintf(k, sizeof(k), "pass%d", i);
    np.putString(k, i < nSaved ? passes[i] : String());
  }
}

void remember(const String &s, const String &p) {  // 맨 앞에 저장 (같은 이름은 갱신, 4번째는 가장 오래된 것 지움)
  int at = -1;
  for (int i = 0; i < nSaved; i++)
    if (ssids[i] == s) at = i;
  if (at < 0) at = nSaved < MAX_SAVED ? nSaved++ : MAX_SAVED - 1;
  for (int i = at; i > 0; i--) { ssids[i] = ssids[i - 1]; passes[i] = passes[i - 1]; }
  ssids[0] = s;
  passes[0] = p;
  saveAll();
}

void beginConnect(const String &s, const String &p) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(s.c_str(), p.c_str());
  phaseAt = millis();
}

void startNtp() {
  sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
  configTzTime(TZ_STRING, "pool.ntp.org", "time.google.com", "time.windows.com");
  phase = P_NTP;
  phaseAt = millis();
}

}  // namespace

void begin(uint8_t cityIdx) {
  setenv("TZ", TZ_STRING, 1);  // 수동으로 맞춘 시계도 한국 시간으로
  tzset();
  np.begin("classnet", false);
  nSaved = 0;
  for (int i = 0; i < MAX_SAVED; i++) {
    char k[8];
    snprintf(k, sizeof(k), "ssid%d", i);
    String s = np.getString(k, "");
    snprintf(k, sizeof(k), "pass%d", i);
    String p = np.getString(k, "");
    if (s.length()) { ssids[nSaved] = s; passes[nSaved] = p; nSaved++; }
  }
  city = cityIdx < CITY_COUNT ? cityIdx : 0;
  WiFi.persistent(false);
  wifiOff();
  st = nSaved ? ST_IDLE : ST_NO_WIFI;
  Serial.printf("[NET] saved wifi: %d, time %s\n", nSaved, timeOk ? "kept" : "unset");
}

void setCity(uint8_t cityIdx) {
  city = cityIdx < CITY_COUNT ? cityIdx : 0;
  wx.valid = false;
  if (phase == P_OFF) nextSyncAt = millis() + 1000;
}

void syncNow() {
  if (phase == P_OFF) nextSyncAt = millis() - 1;
}

void loop(uint32_t idleMs) {
  uint32_t now = millis();
  switch (phase) {
    case P_OFF:
      if (!nSaved) { st = ST_NO_WIFI; return; }
      if ((int32_t)(now - nextSyncAt) < 0 || idleMs < NET_IDLE_MS) return;
      tryIdx = 0;
      Serial.printf("[NET] connecting to %s\n", ssids[0].c_str());
      beginConnect(ssids[0], passes[0]);
      phase = P_CONNECT;
      st = ST_CONNECTING;
      break;
    case P_CONNECT:
      if (WiFi.status() == WL_CONNECTED) {
        startNtp();
      } else if (now - phaseAt > 12000) {  // 다음 저장된 Wi-Fi
        if (++tryIdx < nSaved) {
          Serial.printf("[NET] connecting to %s\n", ssids[tryIdx].c_str());
          WiFi.disconnect(true, false);
          beginConnect(ssids[tryIdx], passes[tryIdx]);
        } else {
          Serial.println("[NET] wifi connect timeout");
          lastErr = WiFi.status() == WL_NO_SSID_AVAIL ? 2 : 1;
          finish(false);
        }
      }
      break;
    case P_TRY:  // 화면 키보드로 넣은 비밀번호로 연결해 보기
      if (WiFi.status() == WL_CONNECTED) {
        remember(trySsid, tryPass);
        tryResult = 1;
        Serial.printf("[NET] saved %s\n", trySsid.c_str());
        startNtp();
      } else if (now - phaseAt > 15000 || WiFi.status() == WL_CONNECT_FAILED) {
        tryResult = -1;
        lastErr = WiFi.status() == WL_NO_SSID_AVAIL ? 2 : 1;
        Serial.printf("[NET] try %s failed (%d)\n", trySsid.c_str(), (int)WiFi.status());
        WiFi.disconnect(true, false);
        phase = P_OFF;
        st = ST_FAIL;
        nextSyncAt = millis() + NET_RETRY_MS;
      }
      break;
    case P_NTP: {
      struct tm t;
      if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED && getLocalTime(&t, 0) && t.tm_year + 1900 >= 2025) {
        timeOk = true;
        Serial.printf("[NTP] %04d-%02d-%02d %02d:%02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                      t.tm_min, t.tm_sec);
        uint32_t before = wx.fetchedAt;
        fetchWeather();  // 블로킹 1~2초 (자동 동기화는 터치가 10초 이상 없을 때만)
        finish(true);
        if (wx.fetchedAt == before) {  // 날씨만 실패
          lastErr = 3;
          nextSyncAt = millis() + NET_RETRY_MS;
        }
      } else if (now - phaseAt > 10000) {
        Serial.println("[NTP] timeout");
        fetchWeather();
        if (!wx.valid) lastErr = 3;
        finish(wx.valid);
      }
      break;
    }
    case P_SCAN:
      break;  // 결과는 scanResult() 로 읽음
  }
}

bool hasTime() { return timeOk; }

bool getLocal(struct tm &t) {
  if (!timeOk) return false;
  return getLocalTime(&t, 0);
}

void setManualTime(const struct tm &tin) {
  struct tm t = tin;
  t.tm_isdst = 0;
  time_t v = mktime(&t);  // TZ = KST 기준
  struct timeval tv = {v, 0};
  settimeofday(&tv, nullptr);
  timeOk = true;
  Serial.printf("[CLOCK] manual %04d-%02d-%02d %02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                t.tm_min);
}

const Weather &weather() { return wx; }
int savedCount() { return nSaved; }
const char *savedSsid(int i) { return i < nSaved ? ssids[i].c_str() : ""; }

void forget(int i) {
  if (i < 0 || i >= nSaved) return;
  for (int j = i; j < nSaved - 1; j++) { ssids[j] = ssids[j + 1]; passes[j] = passes[j + 1]; }
  nSaved--;
  saveAll();
  if (!nSaved) st = ST_NO_WIFI;
}

bool isSaved(const char *ssid) {
  for (int i = 0; i < nSaved; i++)
    if (ssids[i] == ssid) return true;
  return false;
}

int lastError() { return lastErr; }
int weatherError() { return wxErr; }
bool recentlySynced() { return lastOkAt && millis() - lastOkAt < 35UL * 60 * 1000; }

void forgetAll() {
  nSaved = 0;
  saveAll();
  st = ST_NO_WIFI;
}

State state() { return st; }

void startScan() {
  if (phase != P_OFF && phase != P_SCAN) finish(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  WiFi.scanDelete();
  WiFi.scanNetworks(true);  // 비동기
  phase = P_SCAN;
  Serial.println("[NET] scanning");
}

int scanResult() {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return -1;
  return n < 0 ? 0 : n;
}

const char *scanSsid(int i) {
  static String s;
  s = WiFi.SSID(i);
  return s.c_str();
}
int scanRssi(int i) { return WiFi.RSSI(i); }
bool scanLocked(int i) { return WiFi.encryptionType(i) != WIFI_AUTH_OPEN; }

void endScan() {
  if (phase == P_SCAN) {
    wifiOff();
    phase = P_OFF;
  }
}

void tryConnect(const char *ssid, const char *pass) {
  trySsid = ssid;
  tryPass = pass;
  tryResult = 0;
  WiFi.disconnect(false, false);
  beginConnect(trySsid, tryPass);
  phase = P_TRY;
  st = ST_CONNECTING;
  Serial.printf("[NET] try %s\n", ssid);
}

int connectResult() { return tryResult; }

}  // namespace netclock
