#include "network_config.h"

namespace {
char buffer[256];
size_t used;
bool finished;

bool updateWifi() {
  network_config::Config current;
  if (!network_config::load(current)) return false;
  using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
  Json input(cJSON_ParseWithLengthOpts(buffer, used + 1, nullptr, true), cJSON_Delete);
  if (!cJSON_IsObject(input.get())) return false;
  if (cJSON_GetObjectItemCaseSensitive(input.get(), "host")) {
    if (!network_config::readString(input.get(), "host", current.host)) return false;
  } else if (!network_config::readString(input.get(), "ssid", current.ssid) ||
             !network_config::readString(input.get(), "wifi_password", current.wifiPassword, true)) {
    return false;
  }
  Json output(cJSON_CreateObject(), cJSON_Delete);
  if (!output ||
      !cJSON_AddStringToObject(output.get(), "ssid", current.ssid) ||
      !cJSON_AddStringToObject(output.get(), "wifi_password", current.wifiPassword) ||
      !cJSON_AddStringToObject(output.get(), "host", current.host) ||
      !cJSON_AddNumberToObject(output.get(), "port", current.port) ||
      !cJSON_AddStringToObject(output.get(), "username", current.username) ||
      !cJSON_AddStringToObject(output.get(), "mqtt_password", current.mqttPassword)) return false;
  char stored[network_config::kMaxPayload + 1] = {};
  if (!cJSON_PrintPreallocated(output.get(), stored, sizeof(stored), false)) return false;
  Preferences prefs;
  const auto length = strlen(stored);
  return prefs.begin(network_config::kNamespace) &&
         prefs.putBytes(network_config::kKey, stored, length) == length;
}
}

void setup() {
  Serial.begin(115200);
}

void loop() {
  delay(10);
  if (finished) return;
  static uint32_t readyAt;
  if (millis() - readyAt >= 1000) {
    readyAt = millis();
    Serial.println("WIFI_SETUP_READY");
  }
  for (uint8_t i = 0; i < 32 && Serial.available(); ++i) {
    const int in = Serial.read();
    if (in == '\r') continue;
    if (in == '\n') {
      buffer[used] = '\0';
      const bool ok = updateWifi();
      memset(buffer, 0, sizeof(buffer));
      used = 0;
      finished = ok;
      Serial.println(ok ? "WIFI_SETUP_OK" : "WIFI_SETUP_FAILED");
      return;
    }
    if (in <= 0 || used == sizeof(buffer) - 1) {
      memset(buffer, 0, sizeof(buffer));
      finished = true;
      Serial.println("WIFI_SETUP_FAILED");
      return;
    }
    buffer[used++] = static_cast<char>(in);
  }
}
