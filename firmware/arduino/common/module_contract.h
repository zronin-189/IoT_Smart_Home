#pragma once

#include <stdint.h>
#include <string.h>

namespace smart_home {

enum class ModuleKind : uint8_t { Empty, Invalid, SwitchHigh, Dht11, LightDigital };

constexpr ModuleKind classifyModule(int adc) {
  if (adc < 0) return ModuleKind::Invalid;
  if (adc < 300) return ModuleKind::Empty;
  if (adc >= 650 && adc <= 1150) return ModuleKind::SwitchHigh;
  // The bench DHT11 on J4 reads 2027–2028 with the current wiring.
  if (adc >= 2000 && adc <= 2550) return ModuleKind::Dht11;
  if (adc >= 2750 && adc <= 3250) return ModuleKind::LightDigital;
  return ModuleKind::Invalid;
}

constexpr int kUnavailablePort = -1;

inline int outdoorPortForChannel(const char* channel) {
  if (channel == nullptr) return kUnavailablePort;
  if (strcmp(channel, "SW01") == 0) return 0;  // J3 / P1
  if (strcmp(channel, "SW02") == 0) return 1;  // J4 / P2
  return kUnavailablePort;  // Includes reserved SW04.
}

}  // namespace smart_home
