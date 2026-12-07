#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <cJSON.h>
#include <esp_timer.h>
#include <memory>
#include <mqtt_client.h>

#include "network_config.h"
#include "ota_update.h"

#ifndef DEVICE_ID
#define DEVICE_ID "SW01"
#endif

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "1.0.0"
#endif

#ifdef NETWORK_PROVISION_USB
namespace {
constexpr uint32_t kProvisionWindowMs = 120000;
char payload[network_config::kMaxPayload + 1] = {};
size_t length = 0;
bool finished = false;
uint32_t startedAt = 0;
}  // namespace

void setup() {
  Serial.begin(115200);
  startedAt = millis();
  Serial.println("NETWORK_PROVISION_READY");
}

void loop() {
  delay(10);
  if (finished) return;
  if (millis() - startedAt >= kProvisionWindowMs) {
    finished = true;
    Serial.println("NETWORK_PROVISION_TIMEOUT");
    return;
  }
  for (size_t i = 0; i < 64 && Serial.available(); ++i) {
    const int byte = Serial.read();
    if (byte == '\r') continue;
    if (byte == '\n') {
      network_config::Config config;
      Preferences preferences;
      const bool saved = network_config::parse(payload, length, config) &&
                         preferences.begin(network_config::kNamespace) &&
                         preferences.putBytes(network_config::kKey, payload, length) == length;
      memset(payload, 0, sizeof(payload));
      finished = true;
      Serial.println(saved ? "NETWORK_PROVISION_OK" : "NETWORK_PROVISION_FAILED");
      return;
    }
    if (byte <= 0 || length == network_config::kMaxPayload) {
      memset(payload, 0, sizeof(payload));
      finished = true;
      Serial.println("NETWORK_PROVISION_FAILED");
      return;
    }
    payload[length++] = static_cast<char>(byte);
  }
}
#else
#ifndef TELEMETRY_INTERVAL_MS
#define TELEMETRY_INTERVAL_MS 5000
#endif

namespace {
network_config::Config network;
constexpr char kTopic[] = "home/" DEVICE_ID "/telemetry";
constexpr char kCommandTopic[] = "home/" DEVICE_ID "/cmd";
constexpr char kStateTopic[] = "home/" DEVICE_ID "/state";
constexpr char kStatusTopic[] = "home/" DEVICE_ID "/status";
constexpr char kInfoTopic[] = "home/" DEVICE_ID "/info";
constexpr char kAckTopic[] = "home/" DEVICE_ID "/ack";
#ifdef ENABLE_OTA
constexpr char kOtaCommandTopic[] = "home/" DEVICE_ID "/ota/cmd";
constexpr char kOtaStatusTopic[] = "home/" DEVICE_ID "/ota/status";
#endif
constexpr size_t kRequestIdSize = 65;
constexpr size_t kMaxCommandSize = 512;
struct CommandResult {
  char id[kRequestIdSize] = {};
  bool value = false;
};
// Accessed only by the ESP-MQTT event task.
bool switchState = false;
CommandResult recentCommands[16];
size_t nextCommand = 0;
int commandSubscription = -1;
constexpr uint32_t kSampleIntervalMs = TELEMETRY_INTERVAL_MS;
constexpr uint32_t kHeartbeatIntervalMs = 15000;
constexpr uint32_t kMinWifiRetryMs = 5000;
constexpr uint32_t kMaxWifiRetryMs = 30000;
esp_mqtt_client_handle_t mqtt = nullptr;
std::atomic<bool> mqttConnected{false};
#ifdef TELEMETRY_MQTT_UPTIME
std::atomic<uint32_t> mqttReadyAtSeconds{0};
#endif
bool wifiWasConnected = false;
bool configured = false;
uint32_t wifiAttemptAt = 0;
uint32_t wifiRetryMs = kMinWifiRetryMs;
uint32_t lastSampleAt = 0;
std::atomic<uint32_t> lastHeartbeatAt{0};
uint32_t seq = 0;

bool validDeviceId() {
  const size_t length = strlen(DEVICE_ID);
  constexpr char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
  return length > 0 && length <= 32 && strspn(DEVICE_ID, allowed) == length;
}

void publishControl(const char *topic, const char *payload, bool retain) {
  if (esp_mqtt_client_enqueue(mqtt, topic, payload, 0, 1, retain, true) < 0) {
    Serial.println("control MQTT enqueue failed");
  }
}

void publishState(const char *requestId = nullptr) {
  char payload[128];
  const char *value = switchState ? "true" : "false";
  if (requestId) {
    snprintf(payload, sizeof(payload), "{\"switch_state\":%s,\"request_id\":\"%s\"}", value, requestId);
  } else {
    snprintf(payload, sizeof(payload), "{\"switch_state\":%s}", value);
  }
  publishControl(kStateTopic, payload, true);
}

void publishInfo() {
  char payload[192];
  const int length = snprintf(payload, sizeof(payload),
      "{\"schema_version\":1,\"device_type\":\"smart_switch\","
      "\"hardware_id\":\"esp32s3-n16r8\",\"firmware_version\":\"%s\",\"mock\":true}",
      FIRMWARE_VERSION);
  if (length > 0 && static_cast<size_t>(length) < sizeof(payload)) {
    publishControl(kInfoTopic, payload, true);
  }
}

void publishStatus() {
  char payload[128];
  const auto uptime = static_cast<unsigned long>(esp_timer_get_time() / 1000000);
  const int length = snprintf(payload, sizeof(payload),
      "{\"online\":true,\"uptime_s\":%lu,\"rssi\":%ld,\"firmware_version\":\"%s\"}",
      uptime, static_cast<long>(WiFi.RSSI()), FIRMWARE_VERSION);
  if (length > 0 && static_cast<size_t>(length) < sizeof(payload)) {
    publishControl(kStatusTopic, payload, true);
  }
}

void publishAck(const char *id, bool value, const char *error = nullptr) {
  char payload[164];
  if (error) {
    snprintf(payload, sizeof(payload), "{\"request_id\":\"%s\",\"success\":false,\"error\":\"%s\"}", id, error);
  } else {
    snprintf(payload, sizeof(payload), "{\"request_id\":\"%s\",\"success\":true,\"switch_state\":%s}",
             id, value ? "true" : "false");
  }
  publishControl(kAckTopic, payload, false);
}

void handleCommand(const esp_mqtt_event_t &event) {
  if (event.retain || event.current_data_offset || event.data_len != event.total_data_len ||
      event.topic_len != sizeof(kCommandTopic) - 1 ||
      memcmp(event.topic, kCommandTopic, sizeof(kCommandTopic) - 1) != 0 ||
      event.data_len <= 0 || event.data_len > kMaxCommandSize ||
      memchr(event.data, '\0', event.data_len)) {
    return;
  }
  char payload[kMaxCommandSize + 1];
  memcpy(payload, event.data, event.data_len);
  payload[event.data_len] = '\0';
  std::unique_ptr<cJSON, decltype(&cJSON_Delete)> command(
      cJSON_ParseWithLengthOpts(payload, event.data_len + 1, nullptr, true), cJSON_Delete);
  if (!cJSON_IsObject(command.get())) return;
  const cJSON *idField = cJSON_GetObjectItemCaseSensitive(command.get(), "request_id");
  const char *id = cJSON_GetStringValue(idField);
  constexpr char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
  if (!id || !*id || strlen(id) >= kRequestIdSize || strspn(id, allowed) != strlen(id)) return;

  const cJSON *action = cJSON_GetObjectItemCaseSensitive(command.get(), "action");
  const cJSON *value = cJSON_GetObjectItemCaseSensitive(command.get(), "value");
  const cJSON *schema = cJSON_GetObjectItemCaseSensitive(command.get(), "schema_version");
  if (!cJSON_IsString(action) || strcmp(action->valuestring, "set_switch") ||
      !cJSON_IsBool(value) || (schema && (!cJSON_IsNumber(schema) || schema->valuedouble != 1))) {
    publishAck(id, false, "invalid_command");
    return;
  }
  const bool requested = cJSON_IsTrue(value);
  for (const auto &result : recentCommands) {
    if (strcmp(result.id, id) == 0) {
      publishAck(id, result.value, requested == result.value ? nullptr : "request_id_conflict");
      return;
    }
  }
  switchState = requested;
  strcpy(recentCommands[nextCommand].id, id);
  recentCommands[nextCommand].value = switchState;
  nextCommand = (nextCommand + 1) % (sizeof(recentCommands) / sizeof(recentCommands[0]));
  publishState(id);
  publishAck(id, switchState);
}

#ifdef ENABLE_OTA
void reportOta(const char *id, const char *status, const char *latest,
               const char *error, int progress) {
  char payload[320];
  const int length = snprintf(payload, sizeof(payload),
      "{\"request_id\":\"%s\",\"status\":\"%s\",\"current_version\":\"%s\","
      "\"latest_version\":\"%s\",\"error\":\"%s\",\"progress\":%d}",
      id, status, FIRMWARE_VERSION, latest ? latest : "", error ? error : "", progress);
  if (length > 0 && static_cast<size_t>(length) < sizeof(payload)) {
    publishControl(kOtaStatusTopic, payload, false);
  }
}
#endif

void onMqttEvent(void *, esp_event_base_t, int32_t event, void *eventData) {
  const auto *mqttEvent = static_cast<const esp_mqtt_event_t *>(eventData);
  if (event == MQTT_EVENT_CONNECTED) {
    commandSubscription = esp_mqtt_client_subscribe(mqtt, kCommandTopic, 1);
#ifdef ENABLE_OTA
    if (esp_mqtt_client_subscribe(mqtt, kOtaCommandTopic, 1) < 0) {
      Serial.println("ota subscribe failed");
    }
#endif
    Serial.println("mqtt connected");
  } else if (event == MQTT_EVENT_SUBSCRIBED && commandSubscription >= 0 &&
             mqttEvent->msg_id == commandSubscription) {
    lastHeartbeatAt.store(millis());
    publishInfo();
    publishState();
    publishStatus();
#ifdef TELEMETRY_MQTT_UPTIME
    mqttReadyAtSeconds.store(esp_timer_get_time() / 1000000);
#endif
    mqttConnected.store(true);
  } else if (event == MQTT_EVENT_DATA && commandSubscription >= 0) {
#ifdef ENABLE_OTA
    if (mqttEvent->topic_len == sizeof(kOtaCommandTopic) - 1 &&
        memcmp(mqttEvent->topic, kOtaCommandTopic, sizeof(kOtaCommandTopic) - 1) == 0) {
      if (!mqttEvent->retain && !mqttEvent->current_data_offset && mqttEvent->data_len > 0 &&
          mqttEvent->data_len == mqttEvent->total_data_len) {
        ota::submit(mqttEvent->data, mqttEvent->data_len, reportOta);
      }
      return;
    }
#endif
    handleCommand(*mqttEvent);
  } else if (event == MQTT_EVENT_DISCONNECTED) {
    mqttConnected.store(false);
    commandSubscription = -1;
    Serial.println("mqtt disconnected");
  } else if (event == MQTT_EVENT_ERROR) {
    const auto *error = mqttEvent ? mqttEvent->error_handle : nullptr;
    if (error && error->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
      Serial.printf("mqtt broker refused code=%d\n", error->connect_return_code);
    } else if (error && error->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
      Serial.printf("mqtt transport error sdk=%d socket_errno=%d\n",
                    error->esp_tls_last_esp_err, error->esp_transport_sock_errno);
    }
  }
}

void startMqtt() {
  esp_mqtt_client_config_t config{};
  config.host = network.host;
  config.port = network.port;
  config.transport = MQTT_TRANSPORT_OVER_TCP;
  config.client_id = "esp-" DEVICE_ID;
  config.username = network.username;
  config.password = network.mqttPassword;
  config.network_timeout_ms = 1500;
  config.reconnect_timeout_ms = 5000;
  config.keepalive = 20;
  config.lwt_topic = kStatusTopic;
  config.lwt_msg = "{\"online\":false}";
  config.lwt_qos = 1;
  config.lwt_retain = 1;
  mqtt = esp_mqtt_client_init(&config);
  if (!mqtt) {
    Serial.println("mqtt init failed");
    return;
  }
  if (esp_mqtt_client_register_event(mqtt, MQTT_EVENT_ANY, onMqttEvent, nullptr) != ESP_OK ||
      esp_mqtt_client_start(mqtt) != ESP_OK) {
    Serial.println("mqtt start failed");
    esp_mqtt_client_destroy(mqtt);
    mqtt = nullptr;
  }
}

void publishTelemetry() {
#ifdef TELEMETRY_MQTT_UPTIME
  const uint32_t readyAt = mqttReadyAtSeconds.load();
#endif
  const auto uptime = static_cast<unsigned long>(esp_timer_get_time() / 1000000);
  const double temperature = random(210, 321) / 10.0;
  const double humidity = random(400, 751) / 10.0;
  const double power = random(50, 201) / 10.0;
  const uint32_t sample = seq + 1;
  char payload[224];
  const int length = snprintf(payload, sizeof(payload),
      "{\"schema_version\":1,\"seq\":%lu,\"temperature\":%.1f,\"humidity\":%.1f,"
      "\"power\":%.1f,\"rssi\":%ld,\"uptime_s\":%lu,\"simulated\":true"
#ifdef TELEMETRY_MQTT_UPTIME
      ",\"mqtt_uptime_s\":%lu"
#endif
      "}",
      static_cast<unsigned long>(sample), temperature, humidity, power,
      static_cast<long>(WiFi.RSSI()), uptime
#ifdef TELEMETRY_MQTT_UPTIME
      , uptime - readyAt
#endif
      );
  if (length > 0 && static_cast<size_t>(length) < sizeof(payload) &&
      esp_mqtt_client_enqueue(mqtt, kTopic, payload, length, 0, 0, true) >= 0) {
    seq = sample;
    Serial.printf("telemetry queued %s\n", payload);
  } else {
    Serial.println("telemetry queue failed");
  }
}
}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.println("SMART_HOME_BOOT");
  if (!validDeviceId()) {
    Serial.println("invalid DEVICE_ID; use 1-32 letters, digits, '_' or '-'");
    return;
  }
  Serial.printf("device_id=%s firmware_version=%s\n", DEVICE_ID, FIRMWARE_VERSION);
  configured = network_config::load(network);
  if (!configured) {
    Serial.println("network configuration required in NVS");
    return;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.begin(network.ssid, network.wifiPassword);
  wifiAttemptAt = millis();
}

void loop() {
  delay(20);
  if (!configured) {
    return;
  }
  const uint32_t now = millis();
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiWasConnected) {
      wifiWasConnected = false;
      wifiAttemptAt = now;
      Serial.println("wifi disconnected");
    }
    if (now - wifiAttemptAt >= wifiRetryMs) {
      wifiAttemptAt = now;
      wifiRetryMs = min(wifiRetryMs * 2, kMaxWifiRetryMs);
      WiFi.reconnect();
    }
    return;
  }
  if (!wifiWasConnected) {
    wifiWasConnected = true;
    wifiRetryMs = kMinWifiRetryMs;
    Serial.println("wifi connected");
  }
  if (!mqtt) {
    startMqtt();
  } else if (mqttConnected.load()) {
    if (now - lastSampleAt >= kSampleIntervalMs && esp_mqtt_client_get_outbox_size(mqtt) == 0) {
      lastSampleAt = now;
      publishTelemetry();
    }
    uint32_t previousHeartbeat = lastHeartbeatAt.load();
    const uint32_t heartbeatNow = millis();
    if (heartbeatNow - previousHeartbeat >= kHeartbeatIntervalMs &&
        lastHeartbeatAt.compare_exchange_strong(previousHeartbeat, heartbeatNow)) {
      publishStatus();
    }
  }
}
#endif
