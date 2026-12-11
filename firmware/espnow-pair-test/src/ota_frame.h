#pragma once
#include <stdint.h>

namespace bench_ota {
constexpr uint32_t magic = 0x3241544f;
constexpr uint16_t capacity = 224;
enum : uint8_t { begin = 1, data, finish, cancel, ack, bootQuery, bootReport };

struct __attribute__((packed)) BootInfo {
    uint32_t bootId;
    uint8_t slot;
    uint8_t state;
    uint8_t otherState;
    char version[33];
};
static_assert(sizeof(BootInfo) == 40, "SW02 boot report layout");

struct __attribute__((packed)) Frame {
    uint32_t signature;
    uint32_t session;
    uint32_t offset;
    uint8_t kind;
    uint8_t length;
    uint8_t bytes[capacity];
};
static_assert(sizeof(Frame) <= 250, "ESP-NOW v1 frame limit");

constexpr uint8_t parentMac[] = {0x98,0x3d,0xae,0xea,0x6b,0x90};
constexpr uint8_t childMac[] = {0xfc,0xe8,0xc0,0x7b,0x8a,0x88};

}
