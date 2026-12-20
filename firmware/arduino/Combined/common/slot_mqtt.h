#pragma once

#include "heartbeat_clock.h"

class DhtPublishClock {
 public:
  bool due(uint32_t now, bool isDht, bool hasSample, bool sync) {
    if (sync || !isDht) started_ = valid_ = false;
    if (!isDht) return true;
    if (started_ && now - last_ < 10000 && (!hasSample || valid_)) return false;
    started_ = true;
    valid_ = hasSample;
    last_ = now;
    return true;
  }

 private:
  uint32_t last_ = 0;
  bool started_ = false;
  bool valid_ = false;
};

#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include "../../../include/network_config.h"

namespace slot_mqtt {
using CommandHandler = void (*)(uint8_t slotIndex, const char *requestId, bool value);

class Runtime {
 public:
  struct Slot {
    char moduleId[32] = {};
    char boardId[24] = {};
    char port[4] = {};
    char firmwareVersion[16] = "v1.0.2";
    char otaDemoMode[16] = "status-only";
    char otaDemoTransport[24] = "wifi";
  };
  static constexpr uint8_t kMaxSlots = 6;

  Runtime() : mqtt_(socket_) {}

  bool begin(const char *boardId, const char *slotJ3, const char *slotJ4,
             CommandHandler commandHandler) {
    strlcpy(boardId_, boardId, sizeof(boardId_));
    commandHandler_ = commandHandler;
    addSlot(slotJ3, boardId, "J3");
    addSlot(slotJ4, boardId, "J4");
    configured_ = network_config::load(config_);
    if (!configured_) return false;
    mqtt_.setBufferSize(kJsonPayloadCapacity + 80);
    mqtt_.setCallback(&Runtime::messageThunk);
    instance() = this;
    return true;
  }

  bool addSlot(const char *moduleId, const char *boardId, const char *port,
               const char *firmwareVersion = "v1.0.2",
               const char *otaDemoMode = "status-only",
               const char *otaDemoTransport = "wifi") {
    if (slotCount_ >= kMaxSlots || !moduleId || !boardId || !port) return false;
    Slot &slot = slots_[slotCount_++];
    strlcpy(slot.moduleId, moduleId, sizeof(slot.moduleId));
    strlcpy(slot.boardId, boardId, sizeof(slot.boardId));
    strlcpy(slot.port, port, sizeof(slot.port));
    strlcpy(slot.firmwareVersion, firmwareVersion, sizeof(slot.firmwareVersion));
    strlcpy(slot.otaDemoMode, otaDemoMode, sizeof(slot.otaDemoMode));
    strlcpy(slot.otaDemoTransport, otaDemoTransport, sizeof(slot.otaDemoTransport));
    return true;
  }

  void setSlotFirmwareInfo(uint8_t i, const char *version, const char *mode,
                           const char *transport) {
    if (i >= slotCount_) return;
    strlcpy(slots_[i].firmwareVersion, version, sizeof(slots_[i].firmwareVersion));
    strlcpy(slots_[i].otaDemoMode, mode, sizeof(slots_[i].otaDemoMode));
    strlcpy(slots_[i].otaDemoTransport, transport, sizeof(slots_[i].otaDemoTransport));
  }

  void setHost(const char *host) {
    if (strcmp(config_.host, host) == 0) return;
    mqtt_.disconnect();
    gatewayReady_ = false;
    strlcpy(config_.host, host, sizeof(config_.host));
  }

  bool configured() const { return configured_; }
  bool connected() { return mqtt_.connected(); }
  int connectionState() { return mqtt_.state(); }
  bool gatewayReady() {
    return mqtt_.connected() && gatewayReady_ && millis() - gatewaySeenAt_ < 15000;
  }

  void loop() {
    if (!configured_) return;
    if (WiFi.status() != WL_CONNECTED) {
      if (mqtt_.connected()) mqtt_.disconnect();
      gatewayReady_ = false;
      return;
    }
    if (!mdnsStarted_) {
      char mdnsHostname[24] = {};
      size_t length = strlcpy(mdnsHostname, boardId_, sizeof(mdnsHostname));
      for (size_t i = 0; i < length && i < sizeof(mdnsHostname) - 1; ++i) {
        if (mdnsHostname[i] == '_') mdnsHostname[i] = '-';
      }
      mdnsStarted_ = MDNS.begin(mdnsHostname);
    }
    if (mqtt_.connected()) {
      mqtt_.loop();
      return;
    }
    gatewayReady_ = false;
    const uint32_t now = millis();
    if (now - reconnectAt_ < 5000) return;
    reconnectAt_ = now;
    char clientId[48];
    uint8_t mac[6] = {};
    WiFi.macAddress(mac);
    snprintf(clientId, sizeof(clientId), "%.24s-%02X%02X%02X", boardId_, mac[3], mac[4], mac[5]);
    IPAddress brokerAddress;
    if (!brokerAddress.fromString(config_.host)) {
      brokerAddress = mdnsStarted_ ? MDNS.queryHost(config_.host, 1200) : IPAddress();
      if (brokerAddress == IPAddress() && !WiFi.hostByName(config_.host, brokerAddress)) {
        if (millis() - dnsErrorAt_ >= 15000) {
          dnsErrorAt_ = millis();
          Serial.printf("MQTT_DNS_FAIL host=%s\n", config_.host);
        }
        return;
      }
    }
    if (brokerAddress == IPAddress()) {
      if (millis() - dnsErrorAt_ >= 15000) {
        dnsErrorAt_ = millis();
        Serial.printf("MQTT_DNS_FAIL host=%s\n", config_.host);
      }
      return;
    }
    if (brokerAddress != lastBrokerAddress_) {
      lastBrokerAddress_ = brokerAddress;
      Serial.printf("MQTT_DNS_OK host=%s ip=%s\n", config_.host, brokerAddress.toString().c_str());
    }
    mqtt_.setServer(brokerAddress, config_.port);
    if (!mqtt_.connect(clientId, config_.username, config_.mqttPassword)) return;
    Serial.printf("MQTT_CONNECTED host=%s port=%u\n", config_.host, config_.port);
    mqtt_.subscribe("home/gateway/status", 1);
    for (uint8_t i = 0; i < slotCount_; ++i) {
      char topic[64];
      snprintf(topic, sizeof(topic), "home/%s/cmd", slots_[i].moduleId);
      mqtt_.subscribe(topic, 1);
      publishInfo(i);
    }
  }

  void publishPort(uint8_t i, bool online, const char *kind, bool isSwitch,
                   bool switchState, int opto, bool hasSample, float temperature,
                   float humidity, const char *error, uint32_t sequence,
                   const JsonDocument *diagnostics = nullptr,
                   const char *statusBootId = nullptr, uint32_t statusSequence = 0, uint32_t heartbeatSequence = 0,
                   bool publishTelemetry = true) {
    if (i >= slotCount_ || !mqtt_.connected()) return;
    const char *normalizedKind = (strcmp(kind, "light_switch") == 0 ||
                                  strcmp(kind, "fan_switch") == 0) ? "switch" : kind;
    JsonDocument status;
    status["online"] = online;
    status["board_id"] = slots_[i].boardId;
    status["port"] = slots_[i].port;
    status["module_kind"] = normalizedKind;
    if (strcmp(kind, normalizedKind) != 0) status["module_type"] = kind;
    status["firmware_version"] = slots_[i].firmwareVersion;
    status["ota_demo_mode"] = slots_[i].otaDemoMode;
    status["ota_demo_transport"] = slots_[i].otaDemoTransport;
    status["uptime_s"] = millis() / 1000;
    status["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
    if (diagnostics) status["diagnostics"] = *diagnostics;
    if (statusBootId) {
      status["boot_id"] = statusBootId;
      status["status_seq"] = statusSequence;
      status["heartbeat_seq"] = heartbeatSequence;
      status["heartbeat_period_ms"] = kOnlineHeartbeatMs;
    }
    publishJson(i, "status", status, true);

    if (!online) return;
    if (isSwitch) {
      JsonDocument state;
      state["switch_state"] = opto == 1;
      state["commanded_state"] = switchState;
      publishJson(i, "state", state, true);
    }

    if (!publishTelemetry) return;
    JsonDocument telemetry;
    telemetry["schema_version"] = 2;
    telemetry["board_id"] = slots_[i].boardId;
    telemetry["module_id"] = slots_[i].moduleId;
    telemetry["port"] = slots_[i].port;
    telemetry["module_kind"] = normalizedKind;
    if (strcmp(kind, normalizedKind) != 0) telemetry["module_type"] = kind;
    telemetry["simulated"] = false;
    telemetry["firmware_version"] = slots_[i].firmwareVersion;
    telemetry["ota_demo_mode"] = slots_[i].otaDemoMode;
    telemetry["ota_demo_transport"] = slots_[i].otaDemoTransport;
    telemetry["seq"] = sequence;
    telemetry["uptime_s"] = millis() / 1000;
    telemetry["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
    if (isSwitch) {
      telemetry["switch_state"] = opto == 1;
      telemetry["commanded_state"] = switchState;
      telemetry["opto"] = opto == 1;
    }
    if (hasSample) {
      telemetry["temperature"] = temperature;
      telemetry["humidity"] = humidity;
    }
    if (error && error[0]) telemetry["error"] = error;
    publishJson(i, "telemetry", telemetry, false);
  }

  void publishAck(uint8_t i, const char *requestId, bool success,
                  bool switchState, const char *error = nullptr) {
    if (i >= slotCount_ || !mqtt_.connected() || !requestId || !requestId[0]) return;
    JsonDocument ack;
    ack["request_id"] = requestId;
    ack["success"] = success;
    if (success) ack["switch_state"] = switchState;
    else ack["error"] = error ? error : "rejected";
    publishJson(i, "ack", ack, false);
  }

 private:
  static Runtime *&instance() {
    static Runtime *active = nullptr;
    return active;
  }

  static void messageThunk(char *topic, uint8_t *payload, unsigned int length) {
    Runtime *self = instance();
    if (self) self->handleMessage(topic, payload, length);
  }

  void handleMessage(const char *topic, const uint8_t *payload, unsigned int length) {
    if (strcmp(topic, "home/gateway/status") == 0) {
      JsonDocument doc;
      if (deserializeJson(doc, payload, length)) return;
      if (doc["local_ready"].is<bool>()) {
        gatewayReady_ = doc["local_ready"].as<bool>();
        gatewaySeenAt_ = millis();
      }
      return;
    }
    int slotIndex = -1;
    for (uint8_t i = 0; i < slotCount_; ++i) {
      char expected[64];
      snprintf(expected, sizeof(expected), "home/%s/cmd", slots_[i].moduleId);
      if (strcmp(topic, expected) == 0) slotIndex = i;
    }
    if (slotIndex < 0 || !commandHandler_) return;
    JsonDocument command;
    if (deserializeJson(command, payload, length) ||
        command["action"] != "set_switch" || !command["value"].is<bool>()) return;
    const char *requestId = command["request_id"] | "";
    if (!requestId[0] || strlen(requestId) > 64) return;
    commandHandler_(static_cast<uint8_t>(slotIndex), requestId, command["value"].as<bool>());
  }

  void publishInfo(uint8_t i) {
    JsonDocument info;
    info["schema_version"] = 2;
    info["device_type"] = "module_slot";
    info["board_id"] = slots_[i].boardId;
    info["module_id"] = slots_[i].moduleId;
    info["port"] = slots_[i].port;
    info["firmware_version"] = slots_[i].firmwareVersion;
    info["ota_demo_mode"] = slots_[i].otaDemoMode;
    info["ota_demo_transport"] = slots_[i].otaDemoTransport;
    publishJson(i, "info", info, true);
  }

  // Status from S3 includes both child counters and the coordinator metrics.
  static constexpr size_t kJsonPayloadCapacity = 1536;

  void publishJson(uint8_t i, const char *kind, JsonDocument &doc, bool retain) {
    char topic[64];
    char payload[kJsonPayloadCapacity];
    snprintf(topic, sizeof(topic), "home/%s/%s", slots_[i].moduleId, kind);
    const size_t length = serializeJson(doc, payload, sizeof(payload));
    if (length && length < sizeof(payload)) mqtt_.publish(topic, payload, retain);
  }

  WiFiClient socket_;
  PubSubClient mqtt_;
  network_config::Config config_{};
  char boardId_[24] = {};
  Slot slots_[kMaxSlots] = {};
  uint8_t slotCount_ = 0;
  CommandHandler commandHandler_ = nullptr;
  bool configured_ = false;
  bool gatewayReady_ = false;
  bool mdnsStarted_ = false;
  IPAddress lastBrokerAddress_;
  uint32_t gatewaySeenAt_ = 0;
  uint32_t reconnectAt_ = 0;
  uint32_t dnsErrorAt_ = 0;
};
}  // namespace slot_mqtt
