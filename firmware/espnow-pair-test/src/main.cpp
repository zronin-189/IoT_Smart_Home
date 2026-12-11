#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <atomic>
#include <cstring>
#ifdef SMART_HOME_OUTDOOR_PORTS
#include "../../arduino/common/module_contract.h"
#include <DHT.h>
#endif
#ifdef BENCH_ESPNOW_OTA
#include "bench_ota.h"
#endif

#ifndef DEVICE_ROLE
#error DEVICE_ROLE must be defined by the build environment
#endif
#ifndef ESPNOW_CHANNEL
#define ESPNOW_CHANNEL 1
#endif
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "mock-0.1"
#endif

#ifdef BENCH_ROLLBACK_PROBE
extern "C" bool verifyRollbackLater() { return true; }
#endif

namespace {
constexpr uint32_t kPacketMagic = 0x53484E31;
constexpr uint8_t kParent = 1;
constexpr uint8_t kOutdoor = 2;
constexpr uint8_t kHello = 1;
constexpr uint8_t kInfo = 2;
constexpr uint8_t kTelemetry = 3;
constexpr uint8_t kCommand = 4;
constexpr uint8_t kAck = 5;
constexpr uint8_t kOtaCheck = 6;
constexpr uint8_t kOtaStatus = 7;
constexpr uint32_t kTelemetryIntervalMs = 2000;
constexpr uint32_t kHelloIntervalMs = 1000;
constexpr uint8_t kBroadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

struct __attribute__((packed)) Packet {
    uint32_t magic;
    uint8_t type;
    uint8_t role;
    uint32_t sequence;
    bool switchState;
    float temperature;
    float humidity;
    uint8_t simulated;
};

struct RxMessage {
    uint8_t mac[6];
    Packet packet;
};

QueueHandle_t rxQueue = nullptr;
uint8_t peerMac[6] = {};
bool peerKnown = false;
bool peerRegistered = false;
bool switchState = false;
uint32_t txSequence = 0;
uint32_t lastTelemetryAt = 0;
uint32_t lastHelloAt = 0;
uint32_t lastStatsAt = 0;
std::atomic<uint32_t> receivedPackets{0};
std::atomic<uint32_t> sendFailures{0};

uint8_t localRole() {
    return strcmp(DEVICE_ROLE, "indoor-parent") == 0 ? kParent : kOutdoor;
}

void sendPacket(Packet packet) {
    packet.magic = kPacketMagic;
    packet.role = localRole();
    const uint8_t *target = peerKnown ? peerMac : kBroadcast;
    if (esp_now_send(target, reinterpret_cast<const uint8_t *>(&packet), sizeof(packet)) != ESP_OK) {
        ++sendFailures;
    }
}

#if ESP_IDF_VERSION_MAJOR >= 5
void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int length) {
    if (!info) return;
    const uint8_t *senderMac = info->src_addr;
#else
void onReceive(const uint8_t *senderMac, const uint8_t *data, int length) {
#endif
#ifdef BENCH_ESPNOW_OTA
    if (bench_ota::receive(senderMac, data, length)) return;
#endif
    if (length != sizeof(Packet) || !rxQueue) return;
    RxMessage message{};
    memcpy(message.mac, senderMac, sizeof(message.mac));
    memcpy(&message.packet, data, sizeof(message.packet));
    if (message.packet.magic == kPacketMagic) xQueueSend(rxQueue, &message, 0);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onSend(const esp_now_send_info_t *, esp_now_send_status_t status) {
#else
void onSend(const uint8_t *, esp_now_send_status_t status) {
#endif
    if (status != ESP_NOW_SEND_SUCCESS) ++sendFailures;
}

void registerPeer(const uint8_t *mac) {
    memcpy(peerMac, mac, sizeof(peerMac));
    peerKnown = true;
    if (esp_now_is_peer_exist(peerMac)) {
        peerRegistered = true;
        return;
    }
    esp_now_peer_info_t peer{};
    memcpy(peer.peer_addr, peerMac, sizeof(peerMac));
    peer.channel = 0;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;
    peerRegistered = esp_now_add_peer(&peer) == ESP_OK;
}

#ifdef SMART_HOME_OUTDOOR_PORTS
struct SwitchPort { uint8_t id, feedback, control; bool outputEnabled; int adc = 0; uint32_t dhtSince = 0; bool dhtActive = false; };
SwitchPort switchPorts[] = {{33, 16, 17, false}, {32, 25, 18, false}};
DHT dhtSensors[] = {{17, DHT11}, {18, DHT11}};

smart_home::ModuleKind scanPort(SwitchPort &port) {
    int sum = 0;
    for (int i = 0; i < 20; ++i) {
        sum += analogRead(port.id);
        delayMicroseconds(200);
    }
    port.adc = sum / 20;
    const auto kind = smart_home::classifyModule(port.adc);
    const bool available = kind == smart_home::ModuleKind::SwitchHigh;
    if (!available && port.outputEnabled) {
        digitalWrite(port.control, LOW);
        pinMode(port.control, INPUT);
        port.outputEnabled = false;
    }
    if (kind != smart_home::ModuleKind::Dht11) port.dhtActive = false;
    return kind;
}
#endif

void sendInfo() {
#ifdef SMART_HOME_OUTDOOR_PORTS
    for (uint8_t index = 0; index < 2; ++index) {
        auto &port = switchPorts[index];
        const auto kind = scanPort(port);
        const bool available = kind == smart_home::ModuleKind::SwitchHigh;
        if (available) pinMode(port.feedback, INPUT_PULLUP);
        const bool actual = available && digitalRead(port.feedback) == LOW;
        const uint8_t flags = static_cast<uint8_t>(0x40 + index + (static_cast<uint8_t>(kind) << 1));
        Serial.printf("PORT J%u adc=%d kind=%u opto=%u\n", index + 3, port.adc, static_cast<unsigned>(kind), actual);
        sendPacket(Packet{kPacketMagic, kInfo, localRole(), ++txSequence, actual, 0, 0, flags});
        if (kind == smart_home::ModuleKind::Dht11) {
            auto &sensor = dhtSensors[index];
            if (!port.dhtActive) {
                sensor.begin();
                port.dhtActive = true;
                port.dhtSince = millis();
            } else if (millis() - port.dhtSince >= 2000) {
                const float humidity = sensor.readHumidity();
                const float temperature = sensor.readTemperature();
                if (isfinite(temperature) && isfinite(humidity)) {
                    const auto channel = static_cast<uint8_t>(0x40 | index);
                    sendPacket(Packet{kPacketMagic, kTelemetry, localRole(), ++txSequence,
                                      false, temperature, humidity, channel});
                }
            }
        }
        delay(15);
    }
#else
    sendPacket(Packet{kPacketMagic, kInfo, localRole(), ++txSequence, switchState, 0, 0, 1});
#endif
}

void sendCommand(bool value) {
    sendPacket(Packet{kPacketMagic, kCommand, localRole(), ++txSequence, value, 0, 0, 0});
    Serial.printf("CMD outdoor request=%lu switch=%s\n", static_cast<unsigned long>(txSequence), value ? "ON" : "OFF");
}

void handlePacket(const RxMessage &message) {
    const Packet &packet = message.packet;
    const uint8_t expectedPeer = localRole() == kParent ? kOutdoor : kParent;
    if (packet.role != expectedPeer) return;
    registerPeer(message.mac);
    ++receivedPackets;

    if (packet.type == kHello && localRole() == kParent) {
        Serial.printf("PEER_DISCOVERED role=outdoor mac=%02X:%02X:%02X:%02X:%02X:%02X\n",
                      peerMac[0], peerMac[1], peerMac[2], peerMac[3], peerMac[4], peerMac[5]);
        sendInfo();
    } else if (packet.type == kHello && localRole() == kOutdoor) {
        sendInfo();
    } else if (packet.type == kInfo && localRole() == kParent) {
        Serial.printf("INFO outdoor fw=%s simulated=%u\n", FIRMWARE_VERSION, packet.simulated);
    } else if (packet.type == kTelemetry && localRole() == kParent) {
        Serial.printf("TELEMETRY outdoor seq=%lu temp=%.1fC humidity=%.1f%% switch=%s simulated=%u\n",
                      static_cast<unsigned long>(packet.sequence), packet.temperature, packet.humidity,
                      packet.switchState ? "ON" : "OFF", packet.simulated);
    } else if (packet.type == kCommand && localRole() == kOutdoor) {
#ifdef SMART_HOME_OUTDOOR_PORTS
        const uint8_t channel = packet.simulated;
        if (channel != 0x40 && channel != 0x41) return;
        auto &port = switchPorts[channel - 0x40];
        const bool available = scanPort(port) == smart_home::ModuleKind::SwitchHigh;
        bool actual = false;
        if (available) {
            if (!port.outputEnabled) {
                pinMode(port.feedback, INPUT_PULLUP);
                digitalWrite(port.control, LOW);
                pinMode(port.control, OUTPUT);
                port.outputEnabled = true;
            }
            digitalWrite(port.control, packet.switchState ? HIGH : LOW);
            delay(25);
            actual = digitalRead(port.feedback) == LOW;
        }
        const uint8_t result = available ? channel : static_cast<uint8_t>(channel | 0x80);
        Serial.printf("SW0%u requested=%u opto=%u available=%u\n",
                      channel - 0x40 + 2, packet.switchState, actual, available);
        sendPacket(Packet{kPacketMagic, kAck, localRole(), packet.sequence, actual, 0, 0, result});
#else
        switchState = packet.switchState;
        Serial.printf("COMMAND outdoor request=%lu switch=%s simulated=YES\n",
                      static_cast<unsigned long>(packet.sequence), switchState ? "ON" : "OFF");
        sendPacket(Packet{kPacketMagic, kAck, localRole(), packet.sequence, switchState, 0, 0, 0});
#endif
    } else if (packet.type == kAck && localRole() == kParent) {
        Serial.printf("ACK outdoor request=%lu switch=%s\n",
                      static_cast<unsigned long>(packet.sequence), packet.switchState ? "ON" : "OFF");
    } else if (packet.type == kOtaCheck && localRole() == kOutdoor) {
        sendPacket(Packet{kPacketMagic, kOtaStatus, localRole(), packet.sequence, switchState, 0, 0, 1});
    } else if (packet.type == kOtaStatus && localRole() == kParent) {
        Serial.printf("OTA_STATUS outdoor request=%lu current=%s simulated_only=YES\n",
                      static_cast<unsigned long>(packet.sequence), FIRMWARE_VERSION);
    }
}

void handleSerial() {
    if (!Serial.available() || localRole() != kParent) return;
    String command = Serial.readStringUntil('\n');
    command.trim();
    command.toUpperCase();
#ifdef BENCH_ESPNOW_OTA
    if (bench_ota::relay(command)) return;
#endif
    if (command == "OUT ON") sendCommand(true);
    else if (command == "OUT OFF") sendCommand(false);
    else if (command == "OTA CHECK") {
        sendPacket(Packet{kPacketMagic, kOtaCheck, localRole(), ++txSequence, false, 0, 0, 0});
        Serial.println("OTA_CHECK_SENT simulated_status_only");
    } else if (command == "INFO") sendInfo();
    else Serial.println("Commands: INFO, OUT ON, OUT OFF, OTA CHECK");
}

void sendOutdoorTelemetry() {
    const uint32_t sequence = ++txSequence;
    const float temperature = 27.0f + static_cast<float>(sequence % 8) * 0.25f;
    const float humidity = 60.0f + static_cast<float>(sequence % 10) * 0.5f;
    sendPacket(Packet{kPacketMagic, kTelemetry, localRole(), sequence, switchState, temperature, humidity, 1});
    lastTelemetryAt = millis();
}

bool startEspNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, false);
    delay(100);
    if (esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE) != ESP_OK) return false;
    if (esp_now_init() != ESP_OK) return false;
    esp_now_register_recv_cb(onReceive);
    esp_now_register_send_cb(onSend);
    esp_now_peer_info_t broadcast{};
    memcpy(broadcast.peer_addr, kBroadcast, sizeof(kBroadcast));
    broadcast.channel = ESPNOW_CHANNEL;
    broadcast.ifidx = WIFI_IF_STA;
    broadcast.encrypt = false;
    if (esp_now_add_peer(&broadcast) != ESP_OK) return false;
    Serial.printf("ESPNOW_READY role=%s mac=%s channel=%u baud=115200\n", DEVICE_ROLE,
                  WiFi.macAddress().c_str(), ESPNOW_CHANNEL);
    return true;
}
}  // namespace

void setup() {
    Serial.begin(115200);
    Serial.setTimeout(100);
    delay(300);
    Serial.println("SMART_HOME_ESPNOW_PAIR_TEST");
    rxQueue = xQueueCreate(8, sizeof(RxMessage));
#ifdef BENCH_ESPNOW_OTA
    bench_ota::inbox = xQueueCreate(8, sizeof(bench_ota::Inbox));
    const auto *running = esp_ota_get_running_partition();
    Serial.printf("OTA_BOOT version=%s slot=%s\n", FIRMWARE_VERSION, running ? running->label : "unknown");
#ifdef BENCH_ROLLBACK_PROBE
    esp_ota_img_states_t state{};
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        Serial.println("ROLLBACK_PROBE_RESET_PENDING_VERIFY");
        Serial.flush();
        ESP.restart();
    }
    Serial.println("ROLLBACK_PROBE_NOT_PENDING");
#endif
    if (!bench_ota::inbox) return;
#endif
    if (!rxQueue || !startEspNow()) {
        Serial.println("ESPNOW_INIT_FAILED");
        return;
    }
    if (localRole() == kOutdoor) sendInfo();
}

void loop() {
    RxMessage message{};
    while (rxQueue && xQueueReceive(rxQueue, &message, 0) == pdTRUE) handlePacket(message);
    const uint32_t now = millis();
#ifdef SMART_HOME_OUTDOOR_PORTS
    static uint32_t scannedAt = 0;
    if (now - scannedAt >= 250) {
        scannedAt = now;
        for (auto &port : switchPorts) scanPort(port);
    }
#else
    handleSerial();
#endif
#ifdef BENCH_ESPNOW_OTA
    bench_ota::poll(localRole() == kParent, FIRMWARE_VERSION);
#endif
    if (localRole() == kOutdoor && now - lastTelemetryAt >= kTelemetryIntervalMs) {
#ifdef SMART_HOME_OUTDOOR_PORTS
        sendInfo();
        lastTelemetryAt = now;
#else
        sendOutdoorTelemetry();
#endif
    }
    if (now - lastHelloAt >= kHelloIntervalMs && !peerKnown) {
        lastHelloAt = now;
        sendPacket(Packet{kPacketMagic, kHello, localRole(), ++txSequence, switchState, 0, 0, 1});
    }
    if (now - lastStatsAt >= 5000) {
        lastStatsAt = now;
        Serial.printf("STATS role=%s rx=%lu send_failures=%lu peer=%s\n", DEVICE_ROLE,
                      static_cast<unsigned long>(receivedPackets.load()),
                      static_cast<unsigned long>(sendFailures.load()), peerRegistered ? "known" : "discovering");
    }
    delay(10);
}
