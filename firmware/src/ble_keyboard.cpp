#include "ble_keyboard.h"

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEHIDDevice.h>
#include <BLEServer.h>
#include <BLESecurity.h>
#include <esp_gap_ble_api.h>

namespace {

// 표준 부트 키보드 + Report ID 1. usage 최대값을 0xFF 로 올려 F13~F24(0x68~0x73) 포함.
const uint8_t REPORT_MAP[] = {
  0x05, 0x01,        // Usage Page (Generic Desktop)
  0x09, 0x06,        // Usage (Keyboard)
  0xA1, 0x01,        // Collection (Application)
  0x85, 0x01,        //   Report ID (1)
  0x05, 0x07,        //   Usage Page (Key Codes)
  0x19, 0xE0,        //   Usage Minimum (224)
  0x29, 0xE7,        //   Usage Maximum (231)
  0x15, 0x00,        //   Logical Minimum (0)
  0x25, 0x01,        //   Logical Maximum (1)
  0x75, 0x01,        //   Report Size (1)
  0x95, 0x08,        //   Report Count (8)
  0x81, 0x02,        //   Input (Data, Variable, Absolute) ; modifier byte
  0x95, 0x01,        //   Report Count (1)
  0x75, 0x08,        //   Report Size (8)
  0x81, 0x01,        //   Input (Constant) ; reserved byte
  0x95, 0x05,        //   Report Count (5)
  0x75, 0x01,        //   Report Size (1)
  0x05, 0x08,        //   Usage Page (LEDs)
  0x19, 0x01,        //   Usage Minimum (1)
  0x29, 0x05,        //   Usage Maximum (5)
  0x91, 0x02,        //   Output (Data, Variable, Absolute) ; LED report
  0x95, 0x01,        //   Report Count (1)
  0x75, 0x03,        //   Report Size (3)
  0x91, 0x01,        //   Output (Constant) ; padding
  0x95, 0x06,        //   Report Count (6)
  0x75, 0x08,        //   Report Size (8)
  0x15, 0x00,        //   Logical Minimum (0)
  0x26, 0xFF, 0x00,  //   Logical Maximum (255)
  0x05, 0x07,        //   Usage Page (Key Codes)
  0x19, 0x00,        //   Usage Minimum (0)
  0x29, 0xFF,        //   Usage Maximum (255)
  0x81, 0x00,        //   Input (Data, Array) ; key array (6 bytes)
  0xC0,              // End Collection
  // 소비자 제어 (볼륨 -/+/음소거) — Report ID 2, 16비트 usage 1개
  0x05, 0x0C,        // Usage Page (Consumer)
  0x09, 0x01,        // Usage (Consumer Control)
  0xA1, 0x01,        // Collection (Application)
  0x85, 0x02,        //   Report ID (2)
  0x15, 0x00,        //   Logical Minimum (0)
  0x26, 0xFF, 0x03,  //   Logical Maximum (0x3FF)
  0x19, 0x00,        //   Usage Minimum (0)
  0x2A, 0xFF, 0x03,  //   Usage Maximum (0x3FF)
  0x75, 0x10,        //   Report Size (16)
  0x95, 0x01,        //   Report Count (1)
  0x81, 0x00,        //   Input (Data, Array)
  0xC0               // End Collection
};

struct KeyReport {
  uint8_t modifiers;
  uint8_t reserved;
  uint8_t keys[6];
};

BLEHIDDevice *hid = nullptr;
BLECharacteristic *input = nullptr;
BLECharacteristic *output = nullptr;
BLECharacteristic *consumer = nullptr;
volatile bool isConnected = false;
char peer[18] = "-";

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *server, esp_ble_gatts_cb_param_t *param) override {
    const uint8_t *a = param->connect.remote_bda;
    snprintf(peer, sizeof(peer), "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
    isConnected = true;
    Serial.printf("[BLE] connected to %s\n", peer);
    for (BLECharacteristic *c : {input, consumer}) {
      auto *desc = (BLE2902 *)c->getDescriptorByUUID(BLEUUID((uint16_t)0x2902));
      if (desc) desc->setNotifications(true);
    }
  }
  void onDisconnect(BLEServer *server) override {
    isConnected = false;
    Serial.println("[BLE] disconnected, advertising again");
    for (BLECharacteristic *c : {input, consumer}) {
      auto *desc = (BLE2902 *)c->getDescriptorByUUID(BLEUUID((uint16_t)0x2902));
      if (desc) desc->setNotifications(false);
    }
    // 2.x 코어는 연결이 끊겨도 광고를 자동 재시작하지 않음 → 재연결을 위해 다시 광고
    delay(100);
    server->getAdvertising()->start();
  }
};

// 광고 설정·시작 결과를 시리얼에 남김 (페어링 목록에 안 보일 때 원인 찾기용)
void gapLog(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
  switch (event) {
    case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
      Serial.printf("[BLE] adv data set status=%d\n", param->adv_data_cmpl.status);
      break;
    case ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT:
      Serial.printf("[BLE] scan rsp set status=%d\n", param->scan_rsp_data_cmpl.status);
      break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
      Serial.printf("[BLE] adv start status=%d\n", param->adv_start_cmpl.status);
      break;
    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT:
      Serial.printf("[BLE] adv stop status=%d\n", param->adv_stop_cmpl.status);
      break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT:
      Serial.printf("[BLE] auth success=%d reason=0x%x\n", param->ble_security.auth_cmpl.success,
                    param->ble_security.auth_cmpl.fail_reason);
      break;
    default:
      break;
  }
}

void sendReport(const KeyReport &r) {
  if (!isConnected || !input) return;
  input->setValue((uint8_t *)&r, sizeof(r));
  input->notify();
}

}  // namespace

namespace blekb {

void begin(const char *name, const char *manufacturer) {
  BLEDevice::init(name);
  BLEDevice::setCustomGapHandler(gapLog);
  // 송신 세기 최대(+9dBm). 기본값에선 폰은 찾는데 이 PC(일반 블루투스 동글)는 광고를 전혀 못 받았음 (2026-12-02)
  BLEDevice::setPower(ESP_PWR_LVL_P9, ESP_BLE_PWR_TYPE_DEFAULT);
  BLEDevice::setPower(ESP_PWR_LVL_P9, ESP_BLE_PWR_TYPE_ADV);
  BLEDevice::setPower(ESP_PWR_LVL_P9, ESP_BLE_PWR_TYPE_SCAN);
  Serial.printf("[BLE] address %s\n", BLEDevice::getAddress().toString().c_str());
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  hid = new BLEHIDDevice(server);
  input = hid->inputReport(1);
  output = hid->outputReport(1);
  consumer = hid->inputReport(2);

  hid->manufacturer()->setValue(manufacturer);
  hid->pnp(0x02, 0xE502, 0xA111, 0x0210);
  hid->hidInfo(0x00, 0x01);

  auto *security = new BLESecurity();
  security->setAuthenticationMode(ESP_LE_AUTH_BOND);

  hid->reportMap((uint8_t *)REPORT_MAP, sizeof(REPORT_MAP));
  hid->startServices();

  // 광고 패킷은 31바이트 한도. 라이브러리 기본 방식은 HID UUID 를 128비트(18B)로 늘리고
  // 이름·송신세기까지 한 패킷에 넣어 40B 가 됨 → 이름이 잘려 Windows '장치 추가'에 안 보였음 (2026-12-02).
  // 광고: 플래그 + 외형(키보드) + 16비트 HID UUID / 스캔 응답: 전체 이름.
  BLEAdvertising *adv = server->getAdvertising();
  BLEAdvertisementData advData;
  advData.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
  advData.setAppearance(HID_KEYBOARD);
  advData.setCompleteServices(BLEUUID((uint16_t)0x1812));
  BLEAdvertisementData scanData;
  scanData.setName(name);
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  adv->setScanResponse(true);
  adv->start();
  Serial.printf("[BLE] advertising as '%s', bonded hosts %d\n", name, esp_ble_get_bond_device_num());

  hid->setBatteryLevel(100);
}

bool connected() { return isConnected; }

const char *peerAddress() { return isConnected ? peer : "-"; }

void send(KeyCmd cmd) {
  KeyReport press = {cmd.mod, 0, {cmd.key, 0, 0, 0, 0, 0}};
  KeyReport release = {0, 0, {0, 0, 0, 0, 0, 0}};
  sendReport(press);
  delay(20);
  sendReport(release);
}

void sendConsumer(uint16_t usage) {
  if (!isConnected || !consumer) return;
  uint8_t press[2] = {(uint8_t)(usage & 0xFF), (uint8_t)(usage >> 8)};
  uint8_t release[2] = {0, 0};
  consumer->setValue(press, 2);
  consumer->notify();
  delay(30);
  consumer->setValue(release, 2);
  consumer->notify();
}

void clearBonds() {
  int n = esp_ble_get_bond_device_num();
  if (n <= 0) return;
  esp_ble_bond_dev_t *list = (esp_ble_bond_dev_t *)malloc(sizeof(esp_ble_bond_dev_t) * n);
  if (!list) return;
  esp_ble_get_bond_device_list(&n, list);
  for (int i = 0; i < n; i++) esp_ble_remove_bond_device(list[i].bd_addr);
  free(list);
}

void setBattery(uint8_t percent) {
  if (hid) hid->setBatteryLevel(percent);
}

}  // namespace blekb
