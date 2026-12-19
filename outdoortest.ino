#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <DHTesp.h>

// ================= CẤU HÌNH NODE & ESP-NOW =================
#define NODE_NAME       "NODE_1"
#define ESPNOW_CHANNEL  1

uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
uint32_t txSeq = 0; // Bộ đếm số thứ tự gói tin ESP-NOW

// ================= CẤU HÌNH 2 CỔNG MODULE =================
enum ModuleType {
  MOD_NONE = 0,
  MOD_SWITCH_LIGHT,  // Công tắc đèn (500 - 900)
  MOD_SWITCH_FAN,    // Công tắc quạt (1000 - 1400)
  MOD_DHT11          // Cảm biến DHT11 (1500 - 1900)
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

int readSmoothADC(uint8_t pin) {
  long sum = 0;
  for (int i = 0; i < 16; i++) {
    sum += analogRead(pin);
    delayMicroseconds(100);
  }
  return sum / 16;
}

ModuleType detectModule(int adc) {
  if (adc >= 0 && adc < 500) return MOD_NONE;
  if (adc >= 500 && adc <= 900) return MOD_SWITCH_LIGHT;
  if (adc >= 1000 && adc <= 1400) return MOD_SWITCH_FAN;
  if (adc >= 1500 && adc <= 1900) return MOD_DHT11;
  return MOD_NONE;
}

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
      Serial.printf("[%s %s] Rut module -> TRONG\n", NODE_NAME, ports[idx].name);
      break;

    case MOD_SWITCH_LIGHT:
    case MOD_SWITCH_FAN:
      pinMode(ports[idx].pinStatus, INPUT_PULLUP);
      pinMode(ports[idx].pinControl, OUTPUT);
      digitalWrite(ports[idx].pinControl, LOW);
      Serial.printf("[%s %s] Nhan dien -> %s\n", NODE_NAME, ports[idx].name,
                    newType == MOD_SWITCH_LIGHT ? "DEN (LIGHT)" : "QUAT (FAN)");
      break;

    case MOD_DHT11:
      pinMode(ports[idx].pinStatus, OUTPUT);
      digitalWrite(ports[idx].pinStatus, HIGH);
      ports[idx].dht = new DHTesp();
      ports[idx].dht->setup(ports[idx].pinControl, DHTesp::DHT11);
      Serial.printf("[%s %s] Nhan dien -> DHT11\n", NODE_NAME, ports[idx].name);
      break;
  }
}

void sendStatusToMaster() {
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["name"] = NODE_NAME;
  doc["seq"] = ++txSeq; // Đính kèm số thứ tự gói tin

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

  char buffer[240];
  size_t len = serializeJson(doc, buffer);
  esp_now_send(broadcastAddress, (uint8_t *)buffer, len);
}

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
#else
void onDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len) {
#endif
  JsonDocument doc;
  if (deserializeJson(doc, incomingData, len)) return;

  if (doc["type"] == "cmd") {
    String target = doc["target"].as<String>();
    if (!target.equalsIgnoreCase(NODE_NAME)) return;

    int portNum = doc["port"] | 0;
    int state = doc["state"] | -1;
    int idx = portNum - 1;

    if (idx >= 0 && idx < 2 && (state == 0 || state == 1)) {
      if (ports[idx].currentType == MOD_SWITCH_LIGHT || ports[idx].currentType == MOD_SWITCH_FAN) {
        ports[idx].isOn = (state == 1);
        digitalWrite(ports[idx].pinControl, ports[idx].isOn ? HIGH : LOW);
        Serial.printf(">> [%s] Nhan lenh: %s Cong %d\n", NODE_NAME, state ? "BAT" : "TAT", portNum);
        sendStatusToMaster();
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_max_tx_power(44); // ~11dBm tránh sụt áp đột ngột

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

  Serial.printf("=== %s (ESP-NOW CH%d) SAN SANG ===\n", NODE_NAME, ESPNOW_CHANNEL);
}

void loop() {
  static unsigned long lastScan = 0;
  static unsigned long lastSend = 0;
  unsigned long now = millis();

  if (now - lastScan >= 300) {
    lastScan = now;
    for (int i = 0; i < 2; i++) {
      int adc = readSmoothADC(ports[i].pinID);
      ModuleType detected = detectModule(adc);
      if (detected == ports[i].pendingType) {
        configurePort(i, detected);
      } else {
        ports[i].pendingType = detected;
      }
    }
  }

  if (now - lastSend >= 2000) {
    lastSend = now;
    sendStatusToMaster();
  }
}