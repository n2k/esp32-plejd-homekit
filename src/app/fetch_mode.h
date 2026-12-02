#pragma once
// Headless FETCH mode (after "Refresh lights" in settings). Runs before HomeSpan and BLE.
#include "config/config_store.h"

namespace app {

// takeTmpCreds (erases them) -> join saved Wi-Fi -> login -> fetch saved site -> apply if
// shouldApplyFetch -> setLastResult -> logout -> restart. Never touches Wi-Fi or setup code.
[[noreturn]] void runFetch(cfg::ConfigStore& store);

}  // namespace app
