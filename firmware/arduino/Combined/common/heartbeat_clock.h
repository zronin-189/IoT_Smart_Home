#pragma once

#include <stdint.h>

constexpr uint32_t kOnlineHeartbeatMs = 5000;

class HeartbeatClock {
 public:
  bool update(uint32_t now) {
    const uint32_t steps = (now - boundary_) / kOnlineHeartbeatMs;
    boundary_ += steps * kOnlineHeartbeatMs;
    sequence_ += steps;
    return steps != 0;
  }

  uint32_t sequence() const { return sequence_; }

 private:
  uint32_t boundary_ = 0;
  uint32_t sequence_ = 0;
};
