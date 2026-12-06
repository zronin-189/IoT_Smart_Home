#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_timer.h>
#include <mqtt_client.h>

#if __has_include("secrets.local.h")
#include "secrets.local.h"
#else
#include "secrets.example.h"
#endif

namespace {
constexpr char kTopic[] = "home/SW01/telemetry";
constexpr uint32_t kSampleIntervalMs = 5000;
constexpr uint32_t kMinWifiRetryMs = 5000;
constexpr uint32_t kMaxWifiRetryMs = 30000;
esp_mqtt_client_handle_t mqtt = nullptr;
std::atomic<bool> mqttConnected{false};
bool wifiWasConnected = false;
bool configured = false;
uint32_t wifiAttemptAt = 0;
uint32_t wifiRetryMs = kMinWifiRetryMs;
uint32_t lastSampleAt = 0;
uint32_t seq = 0;

void onMqttEvent(void *, esp_event_base_t, int32_t event, void *eventData) {
  if (event == MQTT_EVENT_CONNECTED) {
    mqttConnected.store(true);
    Serial.println("mqtt connected");
  } else if (event == MQTT_EVENT_DISCONNECTED) {
    mqttConnected.store(false);
    Serial.println("mqtt disconnected");
  } else if (event == MQTT_EVENT_ERROR) {
    const auto *mqttEvent = static_cast<const esp_mqtt_event_t *>(eventData);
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
  config.host = MQTT_HOST;
  config.port = MQTT_PORT;
  config.transport = MQTT_TRANSPORT_OVER_TCP;
  config.username = MQTT_USERNAME;
  config.password = MQTT_PASSWORD;
  config.network_timeout_ms = 1500;
  config.reconnect_timeout_ms = 5000;
  config.keepalive = 20;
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
  if (esp_mqtt_client_get_outbox_size(mqtt) != 0) {
    return;
  }
  const auto uptime = static_cast<unsigned long>(esp_timer_get_time() / 1000000);
  const double temperature = random(210, 321) / 10.0;
  const double humidity = random(400, 751) / 10.0;
  const double power = random(50, 201) / 10.0;
  const uint32_t sample = seq + 1;
  char payload[192];
  const int length = snprintf(payload, sizeof(payload),
      "{\"schema_version\":1,\"seq\":%lu,\"temperature\":%.1f,\"humidity\":%.1f,"
      "\"power\":%.1f,\"rssi\":%ld,\"uptime_s\":%lu,\"simulated\":true}",
      static_cast<unsigned long>(sample), temperature, humidity, power,
      static_cast<long>(WiFi.RSSI()), uptime);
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
  Serial.println("SMART_HOME_PHASE2_BOOT");
  configured = strcmp(WIFI_SSID, "YOUR_WIFI_SSID") != 0 &&
               strcmp(MQTT_HOST, "YOUR_GATEWAY_LAN_IP") != 0 &&
               strcmp(MQTT_PASSWORD, "YOUR_MQTT_PASSWORD") != 0;
  if (!configured) {
    Serial.println("network configuration required in secrets.local.h");
    return;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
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
  if (now - lastSampleAt < kSampleIntervalMs) {
    return;
  }
  lastSampleAt = now;
  if (!mqtt) {
    startMqtt();
  } else if (mqttConnected.load()) {
    publishTelemetry();
  }
}
