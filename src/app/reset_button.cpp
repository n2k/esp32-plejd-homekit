#include "app/reset_button.h"

#include <Arduino.h>

#include "config/config_store.h"

namespace app {
namespace {
constexpr uint8_t kBootPin = 9;
constexpr uint32_t kHoldMs = 5000;

void watcher(void*) {
  pinMode(kBootPin, INPUT_PULLUP);
  uint32_t downSince = 0;
  for (;;) {
    if (digitalRead(kBootPin) == LOW) {
      if (downSince == 0) downSince = millis();
      if (millis() - downSince >= kHoldMs) {
        Serial.println("BOOT held 5 s: factory reset");
        cfg::ConfigStore::factoryReset();
      }
    } else {
      downSince = 0;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
}  // namespace

void startResetButtonWatcher() { xTaskCreate(watcher, "reset_btn", 4096, nullptr, 1, nullptr); }

}  // namespace app
