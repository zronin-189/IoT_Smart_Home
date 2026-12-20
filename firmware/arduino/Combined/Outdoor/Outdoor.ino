#include <atomic>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <DHTesp.h>
#include "../../../include/network_config.h"
#include "../common/wifi_profiles.h"
#include "../common/switch_target.h"
#include "../common/heartbeat_clock.h"

HeartbeatClock gatewayHeartbeat;

// ================= CẤU HÌNH BOARD CON =================
// Đổi thành "NODE_2" khi nạp cho board con thứ 2!
#define NODE_NAME       "NODE_2"

// Kênh Wi-Fi phải trùng với kênh của Board chủ ESP32-S3 (mặc định kênh 1)
#define ESPNOW_CHANNEL  1

// Override at build time if the indoor S3 is replaced.
#ifndef SMARTHOME_PARENT_MAC
#define SMARTHOME_PARENT_MAC {0x7c, 0x4f, 0xad, 0x22, 0x23, 0x28}
#endif
constexpr char kFirmwareVersion[] = "v1.1.0";
constexpr uint16_t kFirmwareVersionId = 110;
const uint8_t parentAddress[] = SMARTHOME_PARENT_MAC;
std::atomic<bool> parentWifiOnline{true};
std::atomic<int> sendResult{0};  // 0: pending, 1: success, -1: failure
bool sendInFlight = false;
bool searchingChannel = true;
uint8_t consecutiveFailures = 0;
uint8_t espNowChannel = ESPNOW_CHANNEL;
uint8_t firstChannel = ESPNOW_CHANNEL;
uint8_t lastChannel = ESPNOW_CHANNEL;

// ================= CẤU HÌNH PHẦN CỨNG 2 CỔNG =================
enum ModuleType {
  MOD_NONE = 0,
  MOD_SWITCH_LIGHT,  // Công tắc đèn (500 - 900)
  MOD_SWITCH_FAN,    // Công tắc quạt (1000 - 1400)
  MOD_DHT11          // Cảm biến nhiệt độ & độ ẩm (1500 - 1900)
};

struct PortConfig {
  const char* name;
  uint8_t pinID;
  uint8_t pinStatus;
  uint8_t pinControl;
  ModuleType currentType;
  ModuleType pendingType;
  unsigned long plugTime;
  bool isOn;
  DHTesp* dht;
};

PortConfig ports[2] = {
  {"Cong 1", 33, 16, 17, MOD_NONE, MOD_NONE, 0, false, nullptr},
  {"Cong 2", 32, 25, 18, MOD_NONE, MOD_NONE, 0, false, nullptr}
};
String ackRequestId[2];
switch_target::RadioRequest radioRequests[2];
std::atomic<bool> commandStatusPending{false};

void onParentSend(const esp_now_send_info_t *, esp_now_send_status_t status) {
  sendResult.store(status == ESP_NOW_SEND_SUCCESS ? 1 : -1);
}

void updateParentChannel() {
  if (!sendInFlight) return;
  const int result = sendResult.exchange(0);
  if (!result) return;
  sendInFlight = false;
  if (result == 1) {
    consecutiveFailures = 0;
    if (searchingChannel) Serial.printf("PARENT_REACHED channel=%u\n", espNowChannel);
    searchingChannel = false;
    return;
  }
  if (!searchingChannel && ++consecutiveFailures < 2) return;
  searchingChannel = true;
  const uint8_t next = espNowChannel < lastChannel ? espNowChannel + 1 : firstChannel;
  if (esp_wifi_set_channel(next, WIFI_SECOND_CHAN_NONE) == ESP_OK) espNowChannel = next;
}

// Đọc ADC trung bình chống nhiễu
int readSmoothADC(uint8_t pin) {
  long sum = 0;
  for (int i = 0; i < 16; i++) {
    sum += analogRead(pin);
    delayMicroseconds(100);
  }
  return sum / 16;
}

// Hàm nhận diện thiết bị theo dải ADC mới
ModuleType detectModule(int adc) {
  if (adc >= 0 && adc < 500) return MOD_NONE;
  if (adc >= 500 && adc <= 900) return MOD_SWITCH_LIGHT;
  if (adc >= 1000 && adc <= 1400) return MOD_SWITCH_FAN;
  if (adc >= 1500 && adc <= 1900) return MOD_DHT11;
  return MOD_NONE;
}

// Cấu hình chân khi cắm/rút nóng module
void configurePort(int idx, ModuleType newType) {
  if (ports[idx].currentType == newType) return;

  if (ports[idx].dht != nullptr) {
    delete ports[idx].dht;
    ports[idx].dht = nullptr;
  }

  ports[idx].currentType = newType;
  ports[idx].plugTime = millis();
  ports[idx].isOn = false;

  switch (newType) {
    case MOD_NONE:
      pinMode(ports[idx].pinStatus, INPUT);
      pinMode(ports[idx].pinControl, INPUT);
      break;

    case MOD_SWITCH_LIGHT:
    case MOD_SWITCH_FAN:
      pinMode(ports[idx].pinStatus, INPUT_PULLUP); // Đọc Opto PC817 (Active LOW)
      pinMode(ports[idx].pinControl, OUTPUT);
      digitalWrite(ports[idx].pinControl, LOW);    // Mặc định TẮT an toàn (mức CAO để bật)
      break;

    case MOD_DHT11:
      pinMode(ports[idx].pinStatus, OUTPUT);
      digitalWrite(ports[idx].pinStatus, HIGH);    // Bật LED báo nhận diện
      ports[idx].dht = new DHTesp();
      ports[idx].dht->setup(ports[idx].pinControl, DHTesp::DHT11);
      break;
  }
}

// ================= GỬI DỮ LIỆU QUA ESP-NOW =================
void sendStatusToMaster() {
  static uint32_t sequence = 0;
  static const uint32_t bootId = esp_random();
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["name"] = NODE_NAME;
  doc["seq"] = ++sequence;
  doc["boot"] = bootId;
  // Leave room for a full MQTT request ID in the 250-byte radio packet.
  if (parentWifiOnline.load()) doc["h5"] = gatewayHeartbeat.sequence();
  doc["fw_id"] = kFirmwareVersionId;
  JsonArray arr = doc["ports"].to<JsonArray>();

  for (int i = 0; i < 2; i++) {
    JsonObject p = arr.add<JsonObject>();
    p["port"] = i + 1;

    switch (ports[i].currentType) {
      case MOD_NONE:
        p["mod"] = "NONE";
        break;

      case MOD_SWITCH_LIGHT:
        p["mod"] = "LIGHT";
        p["cmd"] = ports[i].isOn ? 1 : 0;
        p["opto"] = (digitalRead(ports[i].pinStatus) == LOW) ? 1 : 0;
        break;

      case MOD_SWITCH_FAN:
        p["mod"] = "FAN";
        p["cmd"] = ports[i].isOn ? 1 : 0;
        p["opto"] = (digitalRead(ports[i].pinStatus) == LOW) ? 1 : 0;
        break;

      case MOD_DHT11:
        p["mod"] = "DHT11";
        if (millis() - ports[i].plugTime >= 2000 && ports[i].dht != nullptr) {
          TempAndHumidity data = ports[i].dht->getTempAndHumidity();
          if (ports[i].dht->getStatus() == 0) {
            p["temp"] = round(data.temperature * 10) / 10.0;
            p["humi"] = round(data.humidity * 10) / 10.0;
          } else {
            p["err"] = ports[i].dht->getStatusString();
          }
        } else {
          p["err"] = "BOOTING";
        }
        break;
    }
  }

  char buffer[ESP_NOW_MAX_DATA_LEN];
  bool sentAck = false;
  bool deferredAck = false;
  bool repeatHeartbeat = false;
  for (int i = 0; i < 2; ++i) {
    if (ackRequestId[i].isEmpty()) continue;
    JsonObject port = arr[i].as<JsonObject>();
    port["request_id"] = ackRequestId[i];
    const bool omitHeartbeat = doc["h5"].is<uint32_t>() && measureJson(doc) > sizeof(buffer);
    if (omitHeartbeat) doc.remove("h5");
    if (measureJson(doc) > sizeof(buffer)) {
      port.remove("request_id");
      if (omitHeartbeat) doc["h5"] = gatewayHeartbeat.sequence();
      deferredAck = true;
      continue;
    }
    repeatHeartbeat |= omitHeartbeat;
    sentAck = true;
    ackRequestId[i] = "";
  }
  if (repeatHeartbeat || (sentAck && deferredAck)) commandStatusPending.store(true);
  const size_t expectedLength = measureJson(doc);
  if (expectedLength > sizeof(buffer)) return;
  const size_t len = serializeJson(doc, buffer);
  sendInFlight = true;
  if (esp_now_send(parentAddress, reinterpret_cast<const uint8_t *>(buffer), len) != ESP_OK) {
    sendResult.store(-1);
  }
}

// ================= NHẬN LỆNH TỪ BOARD CHỦ (Hỗ trợ cả Core v2 và v3) =================
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
#else
void onDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len) {
#endif
  JsonDocument doc;
  if (deserializeJson(doc, incomingData, len)) return;

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  const uint8_t *sender = info ? info->src_addr : nullptr;
#else
  const uint8_t *sender = mac;
#endif
  if (doc["type"] == "parent_wifi" && sender &&
      memcmp(sender, parentAddress, sizeof(parentAddress)) == 0 && doc["online"].is<bool>()) {
    parentWifiOnline.store(doc["online"].as<bool>());
    return;
  }

  if (doc["type"] == "cmd" && doc["target"] == NODE_NAME) {
    int portNum = doc["port"];
    int state = doc["state"];
    int idx = portNum - 1;

    if (idx >= 0 && idx < 2 &&
       (ports[idx].currentType == MOD_SWITCH_LIGHT || ports[idx].currentType == MOD_SWITCH_FAN)) {
      if (state != 0 && state != 1) return;
      const char *requestId = doc["request_id"] | "";
      if (strlen(requestId) > 64) return;
      if (!radioRequests[idx].duplicate(requestId, millis())) {
        switch_target::apply(ports[idx], state == 1);
      }
      if (requestId[0]) ackRequestId[idx] = requestId;

      const char* devName = (ports[idx].currentType == MOD_SWITCH_LIGHT) ? "DEN" : "QUAT";
      Serial.printf(">> Lenh tu Chu: %s %s (Cong %d)\n", state ? "BAT" : "TAT", devName, portNum);

      commandStatusPending.store(true);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  analogReadResolution(12);

  WiFi.mode(WIFI_STA);
  network_config::Config network;
  const bool networkConfigured = network_config::load(network);
  const int networks = WiFi.scanNetworks();
  bool foundChannel = false;
  for (int i = 0; i < networks; ++i) {
    if (WiFi.SSID(i) == "SmartHome_Master") {
      espNowChannel = WiFi.channel(i);
      foundChannel = true;
      break;
    }
    const char *homeSsid = SMART_HOME_WIFI_SSID[0] ? SMART_HOME_WIFI_SSID :
        (networkConfigured ? network.ssid : "");
    if (homeSsid[0] && WiFi.SSID(i) == homeSsid) {
      espNowChannel = WiFi.channel(i);
      foundChannel = true;
    }
  }
  WiFi.scanDelete();
  WiFi.mode(WIFI_STA);
  if (!foundChannel) espNowChannel = ESPNOW_CHANNEL;
  wifi_country_t country{};
  if (esp_wifi_get_country(&country) == ESP_OK && country.nchan > 0) {
    firstChannel = country.schan;
    lastChannel = country.schan + country.nchan - 1;
  }
  if (espNowChannel < firstChannel || espNowChannel > lastChannel) espNowChannel = firstChannel;
  esp_wifi_set_channel(espNowChannel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_max_tx_power(44); // Giữ công suất 11dBm siêu ổn định

  if (esp_now_init() != ESP_OK) {
    Serial.println("Loi khoi tao ESP-NOW!");
    return;
  }

  esp_now_register_recv_cb(onDataRecv);
  esp_now_register_send_cb(onParentSend);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, parentAddress, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  Serial.printf("=== %s SAN SANG (ESP-NOW channel=%u) ===\n", NODE_NAME, espNowChannel);
}

void loop() {
  static unsigned long lastScan = 0;
  static unsigned long lastSend = 0;

  // Quét nhận diện module mỗi 300ms (chống dội 2 nhịp)
  if (millis() - lastScan >= 300) {
    lastScan = millis();
    for (int i = 0; i < 2; i++) {
      int adc = readSmoothADC(ports[i].pinID);
      ModuleType detected = detectModule(adc);
      if (detected == ports[i].pendingType) configurePort(i, detected);
      else ports[i].pendingType = detected;
    }
  }

  static bool lastOpto[2] = {};
  static ModuleType lastModule[2] = {};
  static bool candidateOpto[2] = {};
  static unsigned long candidateSince[2] = {};
  const unsigned long now = millis();
  bool optoChanged = false;
  for (uint8_t i = 0; i < 2; ++i) {
    const auto &port = ports[i];
    if (parentWifiOnline.load() && lastModule[i] != port.currentType) commandStatusPending.store(true);
    lastModule[i] = port.currentType;
    const bool isSwitch = port.currentType == MOD_SWITCH_LIGHT || port.currentType == MOD_SWITCH_FAN;
    const bool opto = isSwitch && digitalRead(port.pinStatus) == LOW;
    if (opto != candidateOpto[i]) {
      candidateOpto[i] = opto;
      candidateSince[i] = now;
    }
    if (candidateOpto[i] != lastOpto[i] && now - candidateSince[i] >= 30) {
      lastOpto[i] = candidateOpto[i];
      optoChanged = true;
    }
  }
  updateParentChannel();
  if (optoChanged) commandStatusPending.store(true);
  static bool heartbeatPending = false;
  const bool heartbeatDue = gatewayHeartbeat.update(now);
  const bool onlineParent = parentWifiOnline.load();
  static bool wasOnlineParent = false;
  heartbeatPending = onlineParent && (heartbeatPending || heartbeatDue || !wasOnlineParent);
  wasOnlineParent = onlineParent;
  const bool recovering = searchingChannel || consecutiveFailures;
  const unsigned long sendInterval = recovering ? 600 : 10000;
  if (!sendInFlight) {
    const bool periodicDue = (recovering || !onlineParent) && now - lastSend >= sendInterval;
    if (commandStatusPending.exchange(false) || periodicDue || heartbeatPending) {
      if (periodicDue || onlineParent) lastSend = now;
      heartbeatPending = false;
      sendStatusToMaster();
    }
  }
}
