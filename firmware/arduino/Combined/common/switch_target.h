#pragma once
#include <Arduino.h>

namespace switch_target {
constexpr bool outputForTarget(bool output, bool opto, bool target) {
  return opto == target ? output : !output;
}

template <typename Port>
void apply(Port &port, bool target) {
  const bool opto = digitalRead(port.pinStatus) == LOW;
  const bool output = outputForTarget(port.isOn, opto, target);
  if (output == port.isOn) return;
  port.isOn = output;
  digitalWrite(port.pinControl, output ? HIGH : LOW);
}

struct RadioRequest {
  char id[65] = {};
  uint32_t at = 0;

  bool duplicate(const char *request, uint32_t now) {
    if (!request[0]) return false;
    if (now - at < 4000 && strcmp(id, request) == 0) return true;
    strlcpy(id, request, sizeof(id));
    at = now;
    return false;
  }
};
}
