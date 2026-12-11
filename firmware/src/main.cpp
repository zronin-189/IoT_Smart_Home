#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <cJSON.h>
#include <esp_now.h>
#include <esp_idf_version.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <memory>
#include <mqtt_client.h>

#include "network_config.h"
#include "ota_update.h"
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
#include "../arduino/common/module_contract.h"
#endif
#ifdef ENABLE_SW02_OTA_RELAY
#include "../espnow-pair-test/src/ota_frame.h"
#endif

#ifndef DEVICE_ID
#define DEVICE_ID "SW01"
#endif

#ifndef CHILD_DEVICE_ID
#define CHILD_DEVICE_ID "SW02"
#endif

#ifndef DEVICE_HARDWARE_ID
#define DEVICE_HARDWARE_ID "esp32"
#endif

#ifndef CHILD_HARDWARE_ID
#define CHILD_HARDWARE_ID "esp32"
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
constexpr char kChildTopic[] = "home/" CHILD_DEVICE_ID "/telemetry";
constexpr char kChildCommandTopic[] = "home/" CHILD_DEVICE_ID "/cmd";
constexpr char kChildStateTopic[] = "home/" CHILD_DEVICE_ID "/state";
constexpr char kChildStatusTopic[] = "home/" CHILD_DEVICE_ID "/status";
constexpr char kChildInfoTopic[] = "home/" CHILD_DEVICE_ID "/info";
constexpr char kChildAckTopic[] = "home/" CHILD_DEVICE_ID "/ack";
#ifdef ENABLE_OTA
constexpr char kOtaCommandTopic[] = "home/" DEVICE_ID "/ota/cmd";
constexpr char kOtaStatusTopic[] = "home/" DEVICE_ID "/ota/status";
#endif
constexpr char kSecondChannelCommandTopic[] = "home/SW02/cmd";
constexpr char kSecondChannelStateTopic[] = "home/SW02/state";
constexpr char kSecondChannelAckTopic[] = "home/SW02/ack";
constexpr char kSecondChannelStatusTopic[] = "home/SW02/status";
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
constexpr uint8_t kOutdoorFirst = 0x40;
#else
constexpr uint8_t kOutdoorFirst = 0;
#endif
constexpr size_t kRequestIdSize = 65;
constexpr size_t kMaxCommandSize = 512;
constexpr uint32_t kPacketMagic = 0x53484E31;
constexpr uint8_t kRoleParent = 1, kRoleOutdoor = 2;
constexpr uint8_t kHello = 1, kInfo = 2, kTelemetry = 3, kCommand = 4, kAck = 5;
constexpr uint8_t kBroadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
struct __attribute__((packed)) Packet {
  uint32_t magic; uint8_t type; uint8_t role; uint32_t sequence; bool switchState;
  float temperature; float humidity; uint8_t simulated;
};
struct RxMessage { uint8_t mac[6]; Packet packet; };
struct PendingCommand { char id[kRequestIdSize] = {}; uint32_t sequence = 0; bool value = false; uint32_t startedAt = 0; bool second = false; };
struct CommandRequest { char id[kRequestIdSize] = {}; bool value = false; bool child = false; bool second = false; };
struct CommandResult {
  char id[kRequestIdSize] = {};
  bool value = false;
};
// Accessed only by the ESP-MQTT event task.
std::atomic<bool> switchState{false};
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
bool mqttTcpProbeDone = false;
bool configured = false;
uint32_t wifiAttemptAt = 0;
uint32_t wifiRetryMs = kMinWifiRetryMs;
uint32_t lastSampleAt = 0;
std::atomic<uint32_t> lastHeartbeatAt{0};
uint32_t seq = 0;
QueueHandle_t espNowQueue = nullptr;
QueueHandle_t commandQueue = nullptr;
uint8_t childMac[6] = {};
bool childKnown = false, espNowReady = false;
uint32_t childLastSeenAt = 0;
uint32_t espNowSequence = 0;
PendingCommand pendingCommand;

bool validDeviceId(const char *id) {
  const size_t length = strlen(id);
  constexpr char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
  return length > 0 && length <= 32 && strspn(id, allowed) == length;
}

void publishControl(const char *topic, const char *payload, bool retain) {
  if (!mqtt || esp_mqtt_client_enqueue(mqtt, topic, payload, 0, 1, retain, true) < 0) {
    Serial.println("control MQTT enqueue failed");
  }
}

void publishStateTo(const char *topic, const char *requestId = nullptr, bool value = false) {
  char payload[128];
  const char *state = value ? "true" : "false";
  if (requestId) {
    snprintf(payload, sizeof(payload), "{\"switch_state\":%s,\"request_id\":\"%s\"}", state, requestId);
  } else {
    snprintf(payload, sizeof(payload), "{\"switch_state\":%s}", state);
  }
  publishControl(topic, payload, true);
}

void publishState(const char *requestId = nullptr) {
  publishStateTo(kStateTopic, requestId, switchState.load());
}

void publishInfo() {
  char payload[192];
  const int length = snprintf(payload, sizeof(payload),
      "{\"schema_version\":1,\"device_type\":\"smart_switch\","
      "\"hardware_id\":\"%s\",\"firmware_version\":\"%s\",\"mock\":true}",
      DEVICE_HARDWARE_ID, FIRMWARE_VERSION);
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

void publishAckTo(const char *topic, const char *id, bool value, const char *error = nullptr) {
  char payload[164];
  if (error) {
    snprintf(payload, sizeof(payload), "{\"request_id\":\"%s\",\"success\":false,\"error\":\"%s\"}", id, error);
  } else {
    snprintf(payload, sizeof(payload), "{\"request_id\":\"%s\",\"success\":true,\"switch_state\":%s}",
             id, value ? "true" : "false");
  }
  publishControl(topic, payload, false);
}

void publishAck(const char *id, bool value, const char *error = nullptr) {
  publishAckTo(kAckTopic, id, value, error);
}

void publishChildPresence(bool online) {
  char info[192];
  const int infoLength = snprintf(info, sizeof(info),
      "{\"schema_version\":1,\"device_type\":\"smart_switch\",\"hardware_id\":\"%s\",\"firmware_version\":\"espnow-child\",\"parent_id\":\"%s\",\"mock\":true}", CHILD_HARDWARE_ID, DEVICE_ID);
  if (infoLength > 0 && static_cast<size_t>(infoLength) < sizeof(info)) publishControl(kChildInfoTopic, info, true);
  char status[64];
  snprintf(status, sizeof(status), "{\"online\":%s}", online ? "true" : "false");
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
  if (!online) {
    publishControl(kChildStatusTopic, status, true);
    publishControl(kSecondChannelStatusTopic, status, true);
  }
#else
  publishControl(kChildStatusTopic, status, true);
#endif
}

#ifdef ENABLE_SW02_OTA_RELAY
constexpr char kSw02OtaFrameTopic[] = "home/SW02/ota/frame";
constexpr char kSw02OtaAckTopic[] = "home/SW02/ota/ack";
QueueHandle_t sw02OtaTx = nullptr;
QueueHandle_t sw02OtaRx = nullptr;
uint32_t sw02OtaLastFrame = 0;
bool sw02OtaRadioAwake = false;
wifi_ps_type_t sw02OtaPreviousPs = WIFI_PS_MIN_MODEM;

void pollSw02OtaRelay() {
  using namespace bench_ota;
  Frame frame{};
  if (espNowReady && sw02OtaTx && xQueueReceive(sw02OtaTx, &frame, 0) == pdTRUE &&
      esp_now_is_peer_exist(childMac)) {
    if (!sw02OtaRadioAwake && esp_wifi_get_ps(&sw02OtaPreviousPs) == ESP_OK)
      sw02OtaRadioAwake = esp_wifi_set_ps(WIFI_PS_NONE) == ESP_OK;
    sw02OtaLastFrame = millis();
    esp_now_send(childMac, reinterpret_cast<const uint8_t *>(&frame), sizeof(frame));
  }
  if (sw02OtaRx && xQueueReceive(sw02OtaRx, &frame, 0) == pdTRUE && mqttConnected.load()) {
    esp_mqtt_client_publish(mqtt, kSw02OtaAckTopic, reinterpret_cast<const char *>(&frame),
                            sizeof(frame), 0, 0);
  }
  if (sw02OtaRadioAwake && millis() - sw02OtaLastFrame >= 15000 &&
      esp_wifi_set_ps(sw02OtaPreviousPs) == ESP_OK) sw02OtaRadioAwake = false;
}
#endif

void onEspNowReceive(const uint8_t *mac, const uint8_t *data, int length) {
#ifdef ENABLE_SW02_OTA_RELAY
  if (sw02OtaRx && length == sizeof(bench_ota::Frame) &&
      memcmp(mac, bench_ota::childMac, sizeof(bench_ota::childMac)) == 0) {
    bench_ota::Frame frame{};
    memcpy(&frame, data, sizeof(frame));
    if (frame.signature == bench_ota::magic && ((frame.kind == bench_ota::ack && frame.length == 2) ||
         (frame.kind == bench_ota::bootReport && frame.length == sizeof(bench_ota::BootInfo))))
      xQueueSend(sw02OtaRx, &frame, 0);
    return;
  }
#endif
  if (!espNowQueue || length != sizeof(Packet)) return;
  RxMessage message{};
  memcpy(message.mac, mac, sizeof(message.mac));
  memcpy(&message.packet, data, sizeof(message.packet));
  if (message.packet.magic == kPacketMagic) xQueueSend(espNowQueue, &message, 0);
}

#if ESP_IDF_VERSION_MAJOR >= 5
void onEspNowReceiveV5(const esp_now_recv_info_t *info, const uint8_t *data, int length) {
  if (info) onEspNowReceive(info->src_addr, data, length);
}
#endif

bool startEspNow() {
  if (espNowReady) return true;
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
  WiFi.setSleep(false);
#endif
  if (esp_now_init() != ESP_OK) return false;
#if ESP_IDF_VERSION_MAJOR >= 5
  if (esp_now_register_recv_cb(onEspNowReceiveV5) != ESP_OK) return false;
#else
  if (esp_now_register_recv_cb(onEspNowReceive) != ESP_OK) return false;
#endif
  uint8_t channel = 0;
  wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
  if (esp_wifi_get_channel(&channel, &second) != ESP_OK) return false;
  esp_now_peer_info_t broadcast{};
  memcpy(broadcast.peer_addr, kBroadcast, sizeof(kBroadcast));
  broadcast.channel = channel;
  broadcast.ifidx = WIFI_IF_STA;
  if (esp_now_add_peer(&broadcast) != ESP_OK) return false;
  espNowReady = true;
  Serial.printf("espnow ready channel=%u\n", channel);
  return true;
}

void publishChildTelemetry(const Packet &packet) {
  if (!mqttConnected.load() || !mqtt) return;
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
  if ((packet.simulated & 0xfe) != 0x40 ||
      !isfinite(packet.temperature) || !isfinite(packet.humidity)) return;
  const char *topic = (packet.simulated & 1) ? "home/SW02/telemetry" : kChildTopic;
  const char *simulated = "false";
  const char *sensorFields = (packet.simulated & 1)
      ? ",\"sensor_kind\":\"dht11\",\"sensor_port\":\"J4\""
      : ",\"sensor_kind\":\"dht11\",\"sensor_port\":\"J3\"";
#else
  const char *topic = kChildTopic;
  const char *simulated = "true";
  const char *sensorFields = "";
#endif
  const auto uptime = static_cast<unsigned long>(esp_timer_get_time() / 1000000);
  char payload[224];
  const int length = snprintf(payload, sizeof(payload),
      "{\"schema_version\":1,\"seq\":%lu,\"temperature\":%.1f,\"humidity\":%.1f,"
      "\"power\":0,\"rssi\":%ld,\"uptime_s\":%lu,\"simulated\":%s%s}",
      static_cast<unsigned long>(packet.sequence), packet.temperature, packet.humidity,
      static_cast<long>(WiFi.RSSI()), uptime, simulated, sensorFields);
  if (length > 0 && static_cast<size_t>(length) < sizeof(payload))
    esp_mqtt_client_enqueue(mqtt, topic, payload, length, 0, 0, true);
}

void handleEspNow() {
  if (!commandQueue) return;
  CommandRequest request{};
  while (xQueueReceive(commandQueue, &request, 0) == pdTRUE) {
    const char *childAck = request.second ? kSecondChannelAckTopic : kChildAckTopic;
    bool duplicate = false;
    for (const auto &result : recentCommands) {
      if (strcmp(result.id, request.id) == 0) {
        publishAckTo(request.child ? childAck : kAckTopic, request.id, result.value,
                     request.value == result.value ? nullptr : "request_id_conflict");
        duplicate = true;
        break;
      }
    }
    if (duplicate) continue;
    if (!request.child) {
      switchState.store(request.value);
      publishState(request.id);
      publishAck(request.id, request.value);
      strcpy(recentCommands[nextCommand].id, request.id);
      recentCommands[nextCommand].value = request.value;
      nextCommand = (nextCommand + 1) % (sizeof(recentCommands) / sizeof(recentCommands[0]));
      continue;
    }
    if (pendingCommand.id[0]) {
      if (strcmp(pendingCommand.id, request.id) != 0) publishAckTo(childAck, request.id, false, "busy");
      continue;
    }
    if (!childKnown) { publishAckTo(childAck, request.id, false, "child_offline"); continue; }
    Packet command{kPacketMagic, kCommand, kRoleParent, ++espNowSequence, request.value, 0, 0, static_cast<uint8_t>(kOutdoorFirst + request.second)};
    if (esp_now_send(childMac, reinterpret_cast<const uint8_t *>(&command), sizeof(command)) != ESP_OK) {
      publishAckTo(childAck, request.id, false, "espnow_send");
      continue;
    }
    strncpy(pendingCommand.id, request.id, sizeof(pendingCommand.id) - 1);
    pendingCommand.sequence = command.sequence;
    pendingCommand.value = request.value;
    pendingCommand.second = request.second;
    pendingCommand.startedAt = millis();
    Serial.printf("ESP_NOW_COMMAND request=%s state=%s\n", request.id, request.value ? "ON" : "OFF");
  }
  if (!espNowReady) return;
  RxMessage message{};
  while (xQueueReceive(espNowQueue, &message, 0) == pdTRUE) {
    const Packet &packet = message.packet;
    if (packet.role != kRoleOutdoor) continue;
    const bool firstSeen = !childKnown;
    memcpy(childMac, message.mac, sizeof(childMac));
    childKnown = true;
    childLastSeenAt = millis();
    if (!esp_now_is_peer_exist(childMac)) {
      esp_now_peer_info_t peer{};
      memcpy(peer.peer_addr, childMac, sizeof(childMac));
      peer.ifidx = WIFI_IF_STA;
      wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
      if (esp_wifi_get_channel(&peer.channel, &second) != ESP_OK || esp_now_add_peer(&peer) != ESP_OK) {
        childKnown = false;
        continue;
      }
    }
    if (firstSeen) {
      publishChildPresence(true);
      Packet hello{kPacketMagic, kHello, kRoleParent, ++espNowSequence, switchState.load(), 0, 0, 1};
      esp_now_send(childMac, reinterpret_cast<const uint8_t *>(&hello), sizeof(hello));
    }
    if (packet.type == kHello) {
      Packet hello{kPacketMagic, kHello, kRoleParent, ++espNowSequence, switchState.load(), 0, 0, 1};
      esp_now_send(childMac, reinterpret_cast<const uint8_t *>(&hello), sizeof(hello));
      Serial.printf("ESP_NOW_CHILD mac=%02X:%02X:%02X:%02X:%02X:%02X\n",
                    childMac[0], childMac[1], childMac[2], childMac[3], childMac[4], childMac[5]);
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
    } else if (packet.type == kInfo && (packet.simulated & 0xf0) == 0x40) {
      using smart_home::ModuleKind;
      const bool second = (packet.simulated & 1) != 0;
      const auto kind = static_cast<ModuleKind>((packet.simulated >> 1) & 7);
      const bool available = kind == ModuleKind::SwitchHigh;
      const char *name = "invalid";
      switch (kind) {
        case ModuleKind::Empty: name = "empty"; break;
        case ModuleKind::Invalid: break;
        case ModuleKind::SwitchHigh: name = "switch"; break;
        case ModuleKind::Dht11: name = "dht11"; break;
        case ModuleKind::LightDigital: name = "light"; break;
      }
      char status[96];
      snprintf(status, sizeof(status), "{\"online\":%s,\"module_kind\":\"%s\"}",
               (available || kind == ModuleKind::Dht11) ? "true" : "false", name);
      Serial.printf("PORT_RX J%u module=%s opto=%u mqtt=%u\n", second ? 4 : 3, name, packet.switchState, mqttConnected.load());
      publishControl(second ? kSecondChannelStatusTopic : kChildStatusTopic, status, true);
      if (available)
        publishStateTo(second ? kSecondChannelStateTopic : kChildStateTopic, nullptr, packet.switchState);
#endif
    } else if (packet.type == kTelemetry) {
#ifndef SMART_HOME_TWO_OUTDOOR_SWITCHES
      publishStateTo(kChildStateTopic, nullptr, packet.switchState);
#endif
      publishChildTelemetry(packet);
    } else if (packet.type == kAck && pendingCommand.id[0] && packet.sequence == pendingCommand.sequence) {
      const auto channel = static_cast<uint8_t>(kOutdoorFirst + pendingCommand.second);
      if ((packet.simulated & 0x7f) != channel) continue;
      const bool available = (packet.simulated & 0x80) == 0;
      const char *ack = pendingCommand.second ? kSecondChannelAckTopic : kChildAckTopic;
      if (!available) {
        publishAckTo(ack, pendingCommand.id, false, "module_unavailable");
        pendingCommand = {};
        continue;
      }
      publishStateTo(pendingCommand.second ? kSecondChannelStateTopic : kChildStateTopic,
                     pendingCommand.id, packet.switchState);
      publishAckTo(ack, pendingCommand.id, packet.switchState,
                   packet.switchState == pendingCommand.value ? nullptr : "state_mismatch");
      strcpy(recentCommands[nextCommand].id, pendingCommand.id);
      recentCommands[nextCommand].value = packet.switchState;
      nextCommand = (nextCommand + 1) % (sizeof(recentCommands) / sizeof(recentCommands[0]));
      Serial.printf("ESP_NOW_ACK device=%s request=%s state=%s\n", CHILD_DEVICE_ID, pendingCommand.id, packet.switchState ? "ON" : "OFF");
      pendingCommand = {};
    }
  }
  if (childKnown && millis() - childLastSeenAt > 45000) {
    childKnown = false;
    publishChildPresence(false);
  }
  if (pendingCommand.id[0] && millis() - pendingCommand.startedAt > 3000) {
    publishAckTo(pendingCommand.second ? kSecondChannelAckTopic : kChildAckTopic, pendingCommand.id, false, "child_timeout");
    pendingCommand = {};
  }
}

void handleCommand(const esp_mqtt_event_t &event) {
#ifdef SMART_HOME_TWO_OUTDOOR_SWITCHES
  const bool second = event.topic_len == sizeof(kSecondChannelCommandTopic) - 1 &&
      memcmp(event.topic, kSecondChannelCommandTopic, sizeof(kSecondChannelCommandTopic) - 1) == 0;
#else
  const bool second = false;
#endif
#ifdef SMART_HOME_DIRECT_ONLY
  const bool child = false;
#else
  const bool child = second || (event.topic_len == sizeof(kChildCommandTopic) - 1 &&
      memcmp(event.topic, kChildCommandTopic, sizeof(kChildCommandTopic) - 1) == 0);
#endif
  const bool parent = event.topic_len == sizeof(kCommandTopic) - 1 &&
      memcmp(event.topic, kCommandTopic, sizeof(kCommandTopic) - 1) == 0;
  if (event.retain || event.current_data_offset || event.data_len != event.total_data_len ||
      (!parent && !child) ||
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
    publishAckTo(second ? kSecondChannelAckTopic : (child ? kChildAckTopic : kAckTopic), id, false, "invalid_command");
    return;
  }
  CommandRequest request{};
  strncpy(request.id, id, sizeof(request.id) - 1);
  request.value = cJSON_IsTrue(value);
  request.child = child;
  request.second = second;
  if (!commandQueue || xQueueSend(commandQueue, &request, 0) != pdTRUE)
    publishAckTo(second ? kSecondChannelAckTopic : (child ? kChildAckTopic : kAckTopic), id, false, "busy");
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
    commandSubscription = esp_mqtt_client_subscribe(mqtt, "home/+/cmd", 1);
#ifdef ENABLE_SW02_OTA_RELAY
    esp_mqtt_client_subscribe(mqtt, kSw02OtaFrameTopic, 1);
#endif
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
    if (childKnown) publishChildPresence(true);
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
#ifdef ENABLE_SW02_OTA_RELAY
    if (mqttEvent->topic_len == sizeof(kSw02OtaFrameTopic) - 1 &&
        memcmp(mqttEvent->topic, kSw02OtaFrameTopic, sizeof(kSw02OtaFrameTopic) - 1) == 0) {
      using namespace bench_ota;
      if (sw02OtaTx && !mqttEvent->retain && mqttEvent->current_data_offset == 0 &&
          mqttEvent->data_len == sizeof(Frame) && mqttEvent->total_data_len == sizeof(Frame)) {
        Frame frame{};
        memcpy(&frame, mqttEvent->data, sizeof(frame));
        if (frame.signature == magic && ((frame.kind >= begin && frame.kind <= cancel && frame.length <= capacity) ||
             (frame.kind == bootQuery && frame.length == 0)))
          xQueueSend(sw02OtaTx, &frame, 0);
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
      Serial.printf("mqtt transport error sdk=%d socket_errno=%d wifi=%d ip=%s target=%s:%u\n",
                    error->esp_tls_last_esp_err, error->esp_transport_sock_errno,
                    WiFi.status(), WiFi.localIP().toString().c_str(), network.host, network.port);
    }
  }
}

void startMqtt() {
  esp_mqtt_client_config_t config{};
#if ESP_IDF_VERSION_MAJOR >= 5
  config.broker.address.hostname = network.host;
  config.broker.address.port = network.port;
  config.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  config.credentials.client_id = "esp-" DEVICE_ID;
  config.credentials.username = network.username;
  config.credentials.authentication.password = network.mqttPassword;
  config.network.timeout_ms = 1500;
  config.network.reconnect_timeout_ms = 5000;
  config.session.keepalive = 20;
  config.session.last_will.topic = kStatusTopic;
  config.session.last_will.msg = "{\"online\":false}";
  config.session.last_will.qos = 1;
  config.session.last_will.retain = 1;
#else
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
#endif
  mqtt = esp_mqtt_client_init(&config);
  if (!mqtt) {
    Serial.println("mqtt init failed");
    return;
  }
  Serial.printf("mqtt target=%s:%u user=%s\n", network.host, network.port, network.username);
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
  if (!validDeviceId(DEVICE_ID) || !validDeviceId(CHILD_DEVICE_ID) ||
      strcmp(DEVICE_ID, CHILD_DEVICE_ID) == 0) {
    Serial.println("invalid device identity; use distinct 1-32 character IDs");
    return;
  }
  Serial.printf("device_id=%s firmware_version=%s\n", DEVICE_ID, FIRMWARE_VERSION);
  configured = network_config::load(network);
  if (!configured) {
    Serial.println("network configuration required in NVS");
    return;
  }
#ifdef ENABLE_SW02_OTA_RELAY
  sw02OtaTx = xQueueCreate(4, sizeof(bench_ota::Frame));
  sw02OtaRx = xQueueCreate(4, sizeof(bench_ota::Frame));
  if (!sw02OtaTx || !sw02OtaRx) Serial.println("SW02 OTA relay queue setup failed");
#endif
  espNowQueue = xQueueCreate(8, sizeof(RxMessage));
  commandQueue = xQueueCreate(8, sizeof(CommandRequest));
  if (!espNowQueue || !commandQueue) { Serial.println("command queue setup failed"); return; }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.begin(network.ssid, network.wifiPassword);
  wifiAttemptAt = millis();
}

void loop() {
#ifdef ENABLE_SW02_OTA_RELAY
  delay(sw02OtaRadioAwake ? 2 : 20);
#else
  delay(20);
#endif
  handleEspNow();
#ifdef ENABLE_SW02_OTA_RELAY
  pollSw02OtaRelay();
#endif
  if (!configured) {
    return;
  }
  const uint32_t now = millis();
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiWasConnected) {
      wifiWasConnected = false;
      mqttTcpProbeDone = false;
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
    Serial.printf("wifi connected ip=%s rssi=%ld channel=%u\n",
                  WiFi.localIP().toString().c_str(), static_cast<long>(WiFi.RSSI()), WiFi.channel());
  }
  if (!mqttTcpProbeDone) {
    WiFiClient probe;
    const bool reachable = probe.connect(network.host, network.port, 2000);
    Serial.printf("mqtt tcp probe=%s\n", reachable ? "PASS" : "FAIL");
    probe.stop();
    mqttTcpProbeDone = true;
  }
#ifndef SMART_HOME_DIRECT_ONLY
  if (!espNowReady && !startEspNow()) Serial.println("espnow start failed");
#endif
  if (!mqtt) {
    startMqtt();
  } else if (mqttConnected.load()) {
    uint32_t previousHeartbeat = lastHeartbeatAt.load();
    const uint32_t heartbeatNow = millis();
    if (heartbeatNow - previousHeartbeat >= kHeartbeatIntervalMs &&
        lastHeartbeatAt.compare_exchange_strong(previousHeartbeat, heartbeatNow)) {
      publishStatus();
    }
    if (heartbeatNow - lastSampleAt >= kSampleIntervalMs) {
      lastSampleAt = heartbeatNow;
      publishTelemetry();
    }
  }
}
#endif
