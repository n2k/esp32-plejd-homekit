#pragma once
// Captive setup portal (SETUP / WifiSetup modes). Standalone: runs before HomeSpan and BLE.
#include "config/config_store.h"

namespace portal {

enum class Variant {
  Full,          // unconfigured: Wi-Fi + Plejd login + site fetch -> saveAll
  WifiOnly,      // "Change Wi-Fi" from settings: join only -> saveWifi
  WifiFallback,  // RUN lost Wi-Fi: WifiOnly + keeps retrying the saved network
};

// Soft-AP SSID "Plejd-Bridge-XXXX" (last 2 STA MAC bytes, upper hex).
void apName(char out[18]);

// Never returns; restarts when done (or on timeout for the Wi-Fi variants).
[[noreturn]] void run(Variant v, cfg::ConfigStore& store);

}  // namespace portal
