#pragma once

#include <WiFi.h>
#include "../../../include/network_config.h"
#if __has_include("../../../include/wifi.local.h")
#include "../../../include/wifi.local.h"
#endif
#ifndef SMART_HOME_WIFI_SSID
#define SMART_HOME_WIFI_SSID ""
#endif
#ifndef SMART_HOME_WIFI_PASSWORD
#define SMART_HOME_WIFI_PASSWORD ""
#endif

constexpr char kHotspotMqttHost[] = "10.74.21.165";  // Test hotspot broker; home profile remains provisioned.
constexpr uint32_t kWifiRetryIntervalMs = 60000;  // Reduce STA scans that interrupt ESP-NOW in backup mode.

class WifiProfiles {
 public:
  void begin(const network_config::Config &home) {
    begin(&home);
  }

  void begin(const network_config::Config *home) {
    profiles_[0] = {};
    profiles_[1] = {};
    const bool localHomeConfigured = SMART_HOME_WIFI_SSID[0] != '\0';
    hasHome_ = localHomeConfigured || (home && home->ssid[0] && home->host[0]);
    if (hasHome_) {
      if (localHomeConfigured) {
        strlcpy(profiles_[0].ssid, SMART_HOME_WIFI_SSID, sizeof(profiles_[0].ssid));
        strlcpy(profiles_[0].password, SMART_HOME_WIFI_PASSWORD, sizeof(profiles_[0].password));
      } else {
        strlcpy(profiles_[0].ssid, home->ssid, sizeof(profiles_[0].ssid));
        strlcpy(profiles_[0].password, home->wifiPassword, sizeof(profiles_[0].password));
      }
      if (home) strlcpy(profiles_[0].host, home->host, sizeof(profiles_[0].host));
    }
    hasHotspot_ = network_config::loadHotspot(profiles_[1]);
    if (hasHotspot_ && hasHome_ && strcmp(profiles_[0].ssid, profiles_[1].ssid) == 0) {
      hasHotspot_ = false;
    }
    if (hasHotspot_) {
      strlcpy(profiles_[1].host, kHotspotMqttHost, sizeof(profiles_[1].host));
    }

    Preferences prefs;
    if (localHomeConfigured) {
      last_ = 0;
      hotspotOnly_ = false;
    } else if (prefs.begin(network_config::kNamespace, true)) {
      last_ = prefs.getUChar(network_config::kLastWifiKey, 0);
      hotspotOnly_ = prefs.getBool(network_config::kWifiTestKey, false) && hasHotspot_;
    }
    if (!profileAvailable(last_)) last_ = firstAvailable();
    WiFi.setAutoReconnect(false);
    if (profileAvailable(hotspotOnly_ ? 1 : last_)) {
      attempt(hotspotOnly_ ? 1 : last_);
    } else {
      Serial.println("WIFI_PROFILE_ERROR no_saved_profile");
    }
  }

  bool handleSerialCommand(const String &command) {
    if (command == "WIFI STATUS") {
      Serial.printf("WIFI_PROFILE %s home_saved=%u hotspot_saved=%u connected=%u\n",
                    hotspotOnly_ ? "HOTSPOT" : "AUTO", hasHome_, hasHotspot_,
                    WiFi.status() == WL_CONNECTED);
      return true;
    }
    if (command != "WIFI HOTSPOT" && command != "WIFI AUTO") return false;
    const bool selectHotspot = command == "WIFI HOTSPOT";
    if (selectHotspot && !hasHotspot_) {
      Serial.println("WIFI_PROFILE_ERROR hotspot_not_saved");
      return true;
    }
    if (selectHotspot != hotspotOnly_) {
      Preferences prefs;
      if (!prefs.begin(network_config::kNamespace) ||
          prefs.putBool(network_config::kWifiTestKey, selectHotspot) != 1) {
        Serial.println("WIFI_PROFILE_ERROR save_failed");
        return true;
      }
      hotspotOnly_ = selectHotspot;
      wasConnected_ = false;
    }
    const uint8_t target = hotspotOnly_ ? 1 : last_;
    if (profileAvailable(target) && (selectHotspot || WiFi.status() != WL_CONNECTED)) {
      attempt(target);
    } else if (!profileAvailable(target) && WiFi.status() != WL_CONNECTED) {
      Serial.println("WIFI_PROFILE_ERROR no_saved_profile");
      return true;
    }
    Serial.printf("WIFI_PROFILE_OK %s\n", hotspotOnly_ ? "HOTSPOT" : "AUTO");
    return true;
  }

  const char *tick() {
    if (WiFi.status() == WL_CONNECTED) {
      const String ssid = WiFi.SSID();
      for (uint8_t i = 0; i < 2; ++i) {
        if (!profileAvailable(i)) continue;
        if (hotspotOnly_ && i != 1) continue;
        if (ssid != profiles_[i].ssid) continue;
        if (i != last_) {
          Preferences prefs;
          if (prefs.begin(network_config::kNamespace)) {
            prefs.putUChar(network_config::kLastWifiKey, i);
          }
          last_ = i;
        }
        wasConnected_ = true;
        return profiles_[i].host;
      }
    }
    if (wasConnected_) {
      wasConnected_ = false;
      attemptedAt_ = millis();
    } else if (millis() - attemptedAt_ >= kWifiRetryIntervalMs) {
      attempt(nextCandidate());
    }
    return nullptr;
  }

 private:
  bool profileAvailable(uint8_t index) const {
    return index == 0 ? hasHome_ : index == 1 && hasHotspot_;
  }

  uint8_t firstAvailable() const {
    return hasHome_ ? 0 : hasHotspot_ ? 1 : 2;
  }

  uint8_t nextCandidate() const {
    if (hotspotOnly_ && hasHotspot_) return 1;
    if (SMART_HOME_WIFI_SSID[0] != '\0') return 0;
    for (uint8_t offset = 1; offset <= 2; ++offset) {
      const uint8_t candidate = (candidate_ + offset) % 2;
      if (profileAvailable(candidate)) return candidate;
    }
    return firstAvailable();
  }

  void attempt(uint8_t candidate) {
    if (!profileAvailable(candidate)) return;
    candidate_ = candidate;
    attemptedAt_ = millis();
    WiFi.disconnect(false, false);
    WiFi.begin(profiles_[candidate].ssid, profiles_[candidate].password);
  }

  network_config::WifiProfile profiles_[2];
  uint32_t attemptedAt_ = 0;
  uint8_t candidate_ = 0;
  uint8_t last_ = 0;
  bool hasHome_ = false;
  bool hasHotspot_ = false;
  bool wasConnected_ = false;
  bool hotspotOnly_ = false;
};
