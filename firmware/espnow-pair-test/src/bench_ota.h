#pragma once

#include <Arduino.h>
#include <esp_now.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <mbedtls/version.h>
#include <mbedtls/sha256.h>
#include "ota_frame.h"

namespace bench_ota {
constexpr uint32_t idleMs = 15000;
struct Inbox {
    Frame frame;
    uint8_t sender[6];
};

inline QueueHandle_t inbox = nullptr;
inline esp_ota_handle_t handle = 0;
inline const esp_partition_t *slot = nullptr;
inline uint32_t session = 0, size = 0, written = 0, activity = 0, rebootAt = 0;
inline uint8_t expectedHash[32] = {};
inline uint8_t lastChunk[capacity] = {};
inline uint8_t lastLength = 0;
inline mbedtls_sha256_context hash;
inline bool active = false, committed = false;
#if MBEDTLS_VERSION_MAJOR >= 3
#define BENCH_SHA(op) mbedtls_sha256_ ## op
#else
#define BENCH_SHA(op) mbedtls_sha256_ ## op ## _ret
#endif

inline void abort() {
    if (!active) return;
    esp_ota_abort(handle);
    mbedtls_sha256_free(&hash);
    active = false;
}

inline bool receive(const uint8_t *sender, const uint8_t *bytes, int length) {
    if (length != sizeof(Frame)) return false;
    Inbox msg{};
    memcpy(&msg.frame, bytes, sizeof(Frame));
    if (msg.frame.signature != magic) return false;
    if (inbox && msg.frame.length <= capacity) {
        memcpy(msg.sender, sender, sizeof(msg.sender));
        xQueueSend(inbox, &msg, 0);
    }
    return true;
}

inline void reply(const Frame &request, uint8_t status) {
    const Frame response{magic, request.session, request.offset, ack, 2, {request.kind, status}};
    esp_now_send(parentMac, reinterpret_cast<const uint8_t *>(&response), sizeof(response));
}

inline uint8_t apply(const Frame &f) {
    if (committed) return f.kind == finish && f.session == session ? 0 : 1;
    if (f.kind == begin) {
        if (active && f.session == session && f.offset == size && f.length == 32 &&
            memcmp(f.bytes, expectedHash, 32) == 0) return 0;
        if (active || f.session == 0 || f.length != 32 || f.offset == 0) return 1;
        slot = esp_ota_get_next_update_partition(nullptr);
        if (!slot || slot == esp_ota_get_running_partition() || f.offset > slot->size) return 2;
        if (esp_ota_begin(slot, f.offset, &handle) != ESP_OK) return 3;
        session = f.session; size = f.offset; written = 0; lastLength = 0;
        memcpy(expectedHash, f.bytes, sizeof(expectedHash));
        mbedtls_sha256_init(&hash);
        active = true;
        if (BENCH_SHA(starts)(&hash, 0) != 0) { abort(); return 3; }
        return 0;
    }
    if (!active || f.session != session) return 1;
    if (f.kind == cancel) { abort(); return 0; }
    if (f.kind == data) {
        if (!f.length || f.offset > size || f.length > size - f.offset) return 4;
        if (f.offset < written && written - f.offset == f.length && f.length == lastLength)
            return memcmp(lastChunk, f.bytes, f.length) == 0 ? 0 : 4;
        if (f.offset != written) return 4;
        if (esp_ota_write(handle, f.bytes, f.length) != ESP_OK ||
            BENCH_SHA(update)(&hash, f.bytes, f.length) != 0) { abort(); return 3; }
        memcpy(lastChunk, f.bytes, f.length);
        lastLength = f.length;
        written += f.length;
        return 0;
    }
    if (f.kind != finish || f.length || f.offset != size || written != size) return 4;
    uint8_t digest[32];
    if (BENCH_SHA(finish)(&hash, digest) != 0 || memcmp(digest, expectedHash, 32) != 0) {
        abort();
        return 5;
    }
    mbedtls_sha256_free(&hash);
    active = false;
    if (esp_ota_end(handle) != ESP_OK || esp_ota_set_boot_partition(slot) != ESP_OK) return 6;
    committed = true;
    rebootAt = millis() + 8000;
    Serial.printf("OTA_COMMITTED slot=%s size=%lu\n", slot->label, static_cast<unsigned long>(size));
    return 0;
}
#undef BENCH_SHA

inline bool ensurePeer(const uint8_t *mac) {
    if (esp_now_is_peer_exist(mac)) return true;
    esp_now_peer_info_t peer{};
    memcpy(peer.peer_addr, mac, 6);
    peer.ifidx = WIFI_IF_STA;
    return esp_now_add_peer(&peer) == ESP_OK;
}

inline uint8_t imageState(const esp_partition_t *partition) {
    esp_ota_img_states_t state{};
    return partition && esp_ota_get_state_partition(partition, &state) == ESP_OK &&
        state <= ESP_OTA_IMG_ABORTED ? static_cast<uint8_t>(state) : 255;
}

inline void replyBoot(const Frame &request, const char *version) {
    static const uint32_t bootId = esp_random();
    const auto *running = esp_ota_get_running_partition();
    if (!running || (running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
                     running->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1)) return;
    const auto *other = esp_ota_get_next_update_partition(nullptr);
    BootInfo info{bootId, static_cast<uint8_t>(running->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0),
                  imageState(running), imageState(other), {}};
    strncpy(info.version, version, sizeof(info.version) - 1);
    Frame response{magic, request.session, request.offset, bootReport, sizeof(info), {}};
    memcpy(response.bytes, &info, sizeof(info));
    esp_now_send(parentMac, reinterpret_cast<const uint8_t *>(&response), sizeof(response));
}

inline void poll(bool parent, const char *version) {
    if (!inbox) return;
    Inbox msg{};
    for (unsigned count = 0; count < 8 && xQueueReceive(inbox, &msg, 0) == pdTRUE; ++count) {
        const auto &f = msg.frame;
        if (memcmp(msg.sender, parent ? childMac : parentMac, 6) != 0) continue;
        if (parent) {
            if (f.kind == ack && f.length == 2)
                Serial.printf("OTA_ACK %lu %u %lu %u\n", static_cast<unsigned long>(f.session),
                              f.bytes[0], static_cast<unsigned long>(f.offset), f.bytes[1]);
        } else if (f.kind == bootQuery && f.length == 0 && ensurePeer(parentMac)) {
            replyBoot(f, version);
        } else if (f.kind >= begin && f.kind <= cancel && ensurePeer(parentMac)) {
            if (!active || f.session == session) activity = millis();
            reply(f, apply(f));
        }
    }
    if (!parent && active && millis() - activity >= idleMs) abort();
    if (!parent && committed && static_cast<int32_t>(millis() - rebootAt) >= 0) ESP.restart();
}

inline int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

inline bool relay(const String &line) {
    if (!line.startsWith("OTA FRAME ")) return false;
    Frame f{};
    if (line.length() != 10 + 2 * sizeof(f)) return true;
    auto raw = reinterpret_cast<uint8_t *>(&f);
    for (size_t i = 0; i < sizeof(f); ++i) {
        int a = hex(line[10 + i * 2]), b = hex(line[11 + i * 2]);
        if (a < 0 || b < 0) return true;
        raw[i] = (a << 4) | b;
    }
    if (f.signature == magic && f.kind >= begin && f.kind <= cancel &&
        f.length <= capacity && ensurePeer(childMac))
        esp_now_send(childMac, raw, sizeof(f));
    return true;
}
}
