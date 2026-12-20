#include <atomic>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <DHTesp.h>
#include "../common/slot_mqtt.h"
#include "../common/wifi_profiles.h"
#include "../common/switch_target.h"
#include "../common/heartbeat_clock.h"

HeartbeatClock gatewayHeartbeat;

// ================= CẤU HÌNH BOARD CON =================
// Đổi thành "NODE_2" khi nạp cho board con thứ 2!
#define NODE_NAME       "NODE_1"

// Kênh Wi-Fi phải trùng với kênh của Board chủ ESP32-S3 (mặc định kênh 1)
#define ESPNOW_CHANNEL  1
constexpr char kFirmwareVersion[] = "v1.1.0";
constexpr char kOtaDemoMode[] = "status-only";
constexpr char kOtaDemoTransport[] = "wifi";

uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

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
slot_mqtt::Runtime mqttRuntime;
WifiProfiles wifiProfiles;
network_config::Config network;
bool networkConfigured = false;
uint8_t espNowChannel = ESPNOW_CHANNEL;
uint32_t telemetrySequence = 0;
String ackRequestId[2];
switch_target::RadioRequest radioRequests[2];
static std::atomic<bool> espNowReplyPending{false};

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
  for (int i = 0; i < 2; ++i) {
    if (ackRequestId[i].isEmpty()) continue;
    JsonObject port = arr[i].as<JsonObject>();
    port["request_id"] = ackRequestId[i];
    if (measureJson(doc) > sizeof(buffer)) {
      port.remove("request_id");
      continue;
    }
    ackRequestId[i] = "";
  }
  const size_t expectedLength = measureJson(doc);
  if (expectedLength > sizeof(buffer)) return;
  const size_t len = serializeJson(doc, buffer);
  esp_now_send(broadcastAddress, (uint8_t *)buffer, len);
}

const char *moduleKind(ModuleType type) {
  switch (type) {
    case MOD_SWITCH_LIGHT: return "light_switch";
    case MOD_SWITCH_FAN: return "fan_switch";
    case MOD_DHT11: return "dht11";
    default: return "empty";
  }
}

struct PendingFeedback {
  char requestId[65] = {};
  uint32_t startedAt = 0;
  uint32_t matchedAt = 0;
  ModuleType module = MOD_NONE;
  bool target = false;
  bool matching = false;
};

constexpr uint32_t kFeedbackStableMs = 30;
constexpr uint32_t kFeedbackTimeoutMs = 500;
PendingFeedback pendingFeedback[2];

void handleMqttCommand(uint8_t portIndex, const char *requestId, bool value) {
  if (portIndex > 1) return;
  PortConfig &port = ports[portIndex];
  if (port.currentType != MOD_SWITCH_LIGHT && port.currentType != MOD_SWITCH_FAN) {
    mqttRuntime.publishAck(portIndex, requestId, false, false, "module_not_switch");
    return;
  }
  auto &pending = pendingFeedback[portIndex];
  if (pending.requestId[0]) {
    if (strcmp(pending.requestId, requestId) == 0) return;
    mqttRuntime.publishAck(portIndex, pending.requestId, false, false, "superseded");
  }
  pending = {};
  strlcpy(pending.requestId, requestId, sizeof(pending.requestId));
  pending.startedAt = millis();
  pending.module = port.currentType;
  pending.target = value;
  switch_target::apply(port, value);
}

void checkPendingFeedback(uint8_t index, bool opto, uint32_t now) {
  auto &pending = pendingFeedback[index];
  if (!pending.requestId[0]) return;
  const char *error = nullptr;
  bool confirmed = false;
  if (ports[index].currentType != pending.module) {
    error = "module_changed";
  } else if (now - pending.startedAt >= kFeedbackTimeoutMs) {
    error = "feedback_mismatch";
  } else if (opto != pending.target) {
    pending.matching = false;
  } else if (!pending.matching) {
    pending.matching = true;
    pending.matchedAt = now;
  } else {
    confirmed = now - pending.matchedAt >= kFeedbackStableMs;
  }
  if (!confirmed && !error) return;
  mqttRuntime.publishAck(index, pending.requestId, confirmed, opto, error);
  Serial.printf("MQTT_CMD port=%u target=%u ack=%u opto=%u elapsed_ms=%lu\n",
      index + 3, pending.target, confirmed, opto,
      static_cast<unsigned long>(now - pending.startedAt));
  pending = {};
}

void publishMqttSnapshot(bool sync) {
  if (!mqttRuntime.connected()) return;
  static const String bootId(esp_random(), HEX);
  static uint32_t statusSequence = 0;
  ++statusSequence;
  static DhtPublishClock dhtClock[2];
  for (uint8_t i = 0; i < 2; ++i) {
    PortConfig &port = ports[i];
    const bool isSwitch = port.currentType == MOD_SWITCH_LIGHT || port.currentType == MOD_SWITCH_FAN;
    bool hasSample = false;
    float temperature = NAN, humidity = NAN;
    const char *error = "";
    if (port.currentType == MOD_DHT11) {
      if (millis() - port.plugTime < 2000 || !port.dht) {
        error = "BOOTING";
      } else {
        TempAndHumidity sample = port.dht->getTempAndHumidity();
        if (port.dht->getStatus() == 0 && isfinite(sample.temperature) && isfinite(sample.humidity)) {
          temperature = round(sample.temperature * 10) / 10.0f;
          humidity = round(sample.humidity * 10) / 10.0f;
          hasSample = true;
        } else {
          error = port.dht->getStatusString();
        }
      }
    }
    mqttRuntime.publishPort(i, true, moduleKind(port.currentType), isSwitch, port.isOn,
        isSwitch && digitalRead(port.pinStatus) == LOW, hasSample, temperature, humidity,
        error, ++telemetrySequence, nullptr, i == 0 ? bootId.c_str() : nullptr, statusSequence, gatewayHeartbeat.sequence(),
        dhtClock[i].due(gatewayHeartbeat.sequence() * kOnlineHeartbeatMs, port.currentType == MOD_DHT11, hasSample, sync));
  }
}

void configureWifiAndChannel() {
  WiFi.mode(WIFI_STA);
  networkConfigured = network_config::load(network);
  wifiProfiles.begin(networkConfigured ? &network : nullptr);
  if (networkConfigured || SMART_HOME_WIFI_SSID[0]) {
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) delay(100);
  }
  if (WiFi.status() == WL_CONNECTED) {
    espNowChannel = WiFi.channel();
  } else {
    int count = WiFi.scanNetworks();
    for (int i = 0; i < count; ++i) {
      if (WiFi.SSID(i) == "SmartHome_Master") {
        espNowChannel = WiFi.channel(i);
        break;
      }
      if (networkConfigured && WiFi.SSID(i) == network.ssid) espNowChannel = WiFi.channel(i);
    }
    WiFi.scanDelete();
    WiFi.disconnect();
    WiFi.mode(WIFI_STA);
  }
  esp_wifi_set_channel(espNowChannel, WIFI_SECOND_CHAN_NONE);
}

// ================= NHẬN LỆNH TỪ BOARD CHỦ (Hỗ trợ cả Core v2 và v3) =================
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
#else
void onDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len) {
#endif
  JsonDocument doc;
  if (deserializeJson(doc, incomingData, len)) return;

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

      espNowReplyPending.store(true);
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(70);
  delay(500);
  analogReadResolution(12);

  configureWifiAndChannel();
  esp_wifi_set_max_tx_power(44); // Giữ công suất 11dBm siêu ổn định

  if (esp_now_init() != ESP_OK) {
    Serial.println("Loi khoi tao ESP-NOW!");
    return;
  }

  esp_now_register_recv_cb(onDataRecv);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  esp_now_add_peer(&peerInfo);

  mqttRuntime.begin("INDOOR_ESP32", "INDOOR_ESP32_J3", "INDOOR_ESP32_J4", handleMqttCommand);
  mqttRuntime.setSlotFirmwareInfo(0, kFirmwareVersion, kOtaDemoMode, kOtaDemoTransport);
  mqttRuntime.setSlotFirmwareInfo(1, kFirmwareVersion, kOtaDemoMode, kOtaDemoTransport);
  Serial.printf("ROLE %s WiFi=%u ESP_NOW_CHANNEL=%u\n", NODE_NAME,
      WiFi.status() == WL_CONNECTED, espNowChannel);

  Serial.printf("=== %s SAN SANG (ESP-NOW) ===\n", NODE_NAME);
}

void loop() {
  if (networkConfigured && Serial.available()) {
    String input = Serial.readStringUntil('\n');
    input.trim();
    input.toUpperCase();
    wifiProfiles.handleSerialCommand(input);
  }
  if (const char *host = wifiProfiles.tick(); host && host[0]) {
    mqttRuntime.setHost(host);
  }
  if (WiFi.status() == WL_CONNECTED && WiFi.channel() != espNowChannel) {
    espNowChannel = WiFi.channel();
  }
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

  mqttRuntime.loop();
  const bool heartbeatDue = gatewayHeartbeat.update(millis());
  static bool wasMqttConnected = false;
  static ModuleType lastModule[2] = {};
  static bool lastOpto[2] = {};
  static bool candidateOpto[2] = {};
  static unsigned long candidateSince[2] = {};
  static bool fallbackActive = false;
  const bool mqttConnected = mqttRuntime.connected();
  const unsigned long now = millis();
  bool optoChanged = false;
  bool moduleChanged = false;
  for (uint8_t i = 0; i < 2; ++i) {
    const auto &port = ports[i];
    const bool isSwitch = port.currentType == MOD_SWITCH_LIGHT || port.currentType == MOD_SWITCH_FAN;
    const bool opto = isSwitch && digitalRead(port.pinStatus) == LOW;
    moduleChanged |= lastModule[i] != port.currentType;
    lastModule[i] = port.currentType;
    if (mqttConnected) checkPendingFeedback(i, opto, now);
    if (opto != candidateOpto[i]) {
      candidateOpto[i] = opto;
      candidateSince[i] = now;
    }
    if (candidateOpto[i] != lastOpto[i] && now - candidateSince[i] >= 30) {
      lastOpto[i] = candidateOpto[i];
      optoChanged = true;
    }
  }

  const bool commandReply = espNowReplyPending.exchange(false);
  const bool mqttSync = mqttConnected && !wasMqttConnected;
  wasMqttConnected = mqttConnected;
  if (mqttConnected) {
    fallbackActive = false;
    if (commandReply) sendStatusToMaster();
    if (mqttSync || heartbeatDue || optoChanged || moduleChanged) publishMqttSnapshot(mqttSync);
    return;
  }

  // Use ESP-NOW when the local MQTT broker is unavailable.
  for (auto &pending : pendingFeedback) pending = {};
  const bool periodicDue = !fallbackActive || now - lastSend >= 10000;
  fallbackActive = true;
  if (periodicDue) lastSend = now;
  if (periodicDue || commandReply || optoChanged) sendStatusToMaster();
}
