#pragma once
// Pure boot-mode decision logic (header-only, host-testable).
#include <cstdint>

namespace cfg {

enum class BootMode { Setup, WifiSetup, Fetch, Run };

struct StoredState {
  bool hasWifi;
  bool hasKey;
  bool hasOutputs;
  bool hasSetupCode;
  uint8_t version;
  bool modeWifi;          // mode == "wifi"   (Change Wi-Fi from settings)
  bool modeWifiFallback;  // mode == "wififb" (RUN lost Wi-Fi for 5 min)
  bool hasTmpCreds;
};

inline BootMode chooseMode(const StoredState& s) {
  if (!(s.hasWifi && s.hasKey && s.hasOutputs && s.hasSetupCode) || s.version != 1)
    return BootMode::Setup;
  if (s.modeWifi || s.modeWifiFallback) return BootMode::WifiSetup;  // variant: see modeWifiFallback
  if (s.hasTmpCreds) return BootMode::Fetch;
  return BootMode::Run;
}

// A FETCH result replaces the stored site only on success with >= 1 output.
inline bool shouldApplyFetch(bool fetchOk, uint8_t newCount) { return fetchOk && newCount > 0; }

}  // namespace cfg
