#include "app/wifi_fallback.h"

#include <Arduino.h>

namespace app {

void requestWifiFallback(cfg::ConfigStore& store) {
  Serial.println("[wifi] no Wi-Fi for 5 min: restarting into the Wi-Fi setup hotspot");
  store.setModeWifiFallback();
  delay(100);
  ESP.restart();
  for (;;) {}
}

}  // namespace app
