#include <Arduino.h>

void setup() {
  Serial.begin(115200);
  Serial.println("SMART_HOME_PHASE0_BOOT");
  Serial.printf("flash_bytes=%lu psram_bytes=%lu\n",
                static_cast<unsigned long>(ESP.getFlashChipSize()),
                static_cast<unsigned long>(ESP.getPsramSize()));
}

void loop() {
  Serial.printf("heartbeat uptime_ms=%lu\n", millis());
  delay(1000);
}
