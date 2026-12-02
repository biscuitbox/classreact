// 최소 BLE HID 키보드 (arduino-esp32 2.x 내장 BLE 라이브러리 사용)
#pragma once
#include "protocol.h"

namespace blekb {
void begin(const char *name, const char *manufacturer);
bool connected();
const char *peerAddress();  // 연결된 PC 의 블루투스 주소 (없으면 "-")
void send(KeyCmd cmd);            // 눌렀다 떼기
void sendConsumer(uint16_t usage); // 볼륨 -/+/음소거 (Consumer Control)
void setBattery(uint8_t percent);
void clearBonds();                // 페어링 기억 모두 지우기 (다시 켜면 새로 페어링)
}
