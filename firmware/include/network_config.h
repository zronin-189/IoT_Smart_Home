#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <cJSON.h>
#include <memory>

namespace network_config {
constexpr size_t kMaxPayload = 768;
constexpr char kNamespace[] = "smarthome";
constexpr char kKey[] = "network_v1";
constexpr char kHotspotKey[] = "wifi_alt_v1";
constexpr char kLastWifiKey[] = "wifi_last_v1";
constexpr char kWifiTestKey[] = "wifi_test_v1";

struct WifiProfile {
  char ssid[33] = {};
  char password[65] = {};
  char host[128] = {};
};

struct Config {
  char ssid[33] = {};
  char wifiPassword[65] = {};
  char host[128] = {};
  char username[65] = {};
  char mqttPassword[129] = {};
  uint16_t port = 0;
};

template <size_t Size>
bool readString(const cJSON *data, const char *key, char (&target)[Size], bool allowEmpty = false) {
  const cJSON *value = cJSON_GetObjectItemCaseSensitive(data, key);
  if (!cJSON_IsString(value) || !value->valuestring) return false;
  const size_t length = strlen(value->valuestring);
  if (length >= Size || (!allowEmpty && length == 0)) return false;
  memcpy(target, value->valuestring, length + 1);
  return true;
}

inline bool parse(const char *payload, size_t length, Config &out) {
  if (!length || length > kMaxPayload) return false;
  const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
      cJSON_ParseWithLengthOpts(payload, length + 1, nullptr, true), cJSON_Delete);
  const auto *data = root.get();
  if (!cJSON_IsObject(data)) return false;
  const cJSON *port = cJSON_GetObjectItemCaseSensitive(data, "port");
  Config parsed;
  if (!cJSON_IsNumber(port) || port->valueint < 1 || port->valueint > 65535 ||
      port->valuedouble != port->valueint ||
      !readString(data, "ssid", parsed.ssid) ||
      !readString(data, "wifi_password", parsed.wifiPassword, true) ||
      !readString(data, "host", parsed.host) ||
      !readString(data, "username", parsed.username) ||
      !readString(data, "mqtt_password", parsed.mqttPassword)) return false;
  parsed.port = static_cast<uint16_t>(port->valueint);
  out = parsed;
  return true;
}

inline bool load(Config &config) {
  Preferences preferences;
  if (!preferences.begin(kNamespace, true)) return false;
  const size_t length = preferences.getBytesLength(kKey);
  char payload[kMaxPayload + 1] = {};
  return length && length <= kMaxPayload &&
         preferences.getBytes(kKey, payload, length) == length &&
         parse(payload, length, config);
}

inline bool loadHotspot(WifiProfile &profile) {
  Preferences preferences;
  if (!preferences.begin(kNamespace, true) ||
      preferences.getBytesLength(kHotspotKey) != sizeof(profile) ||
      preferences.getBytes(kHotspotKey, &profile, sizeof(profile)) != sizeof(profile)) return false;
  return profile.ssid[0] && profile.host[0] &&
         memchr(profile.ssid, 0, sizeof(profile.ssid)) &&
         memchr(profile.password, 0, sizeof(profile.password)) &&
         memchr(profile.host, 0, sizeof(profile.host));
}
}  // namespace network_config
