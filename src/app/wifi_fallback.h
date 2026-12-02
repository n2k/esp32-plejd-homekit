#pragma once
#include "config/config_store.h"

namespace app {

// RUN mode without Wi-Fi for 5 min (Task 5): set mode "wififb" and restart into the
// Wi-Fi-only portal, which keeps retrying the saved network.
[[noreturn]] void requestWifiFallback(cfg::ConfigStore& store);

}  // namespace app
