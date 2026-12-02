#pragma once
namespace app {
// Task polling GPIO9 (BOOT, active low) every 50 ms; held >= 5 s -> factory reset.
void startResetButtonWatcher();
}  // namespace app
