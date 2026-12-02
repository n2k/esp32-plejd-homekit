#pragma once
// RUN-mode settings page on port 8080 (plain HTTP on the LAN), login with the HomeKit setup code.
// Session cookie `sid` (RAM only, 30 min sliding); all state changes are POST + valid session.
#include "config/config_store.h"
#include "config/site_model.h"

namespace settings {

// What the status page shows; pointers must stay valid for the whole RUN boot.
struct RunInfo {
  const char* setupCode;      // 8 digits (login secret; never logged or echoed)
  const char* siteName;
  const cfg::SiteInfo* site;  // lights list
  const char* hostName;       // "plejd-bridge-xxxx" (mDNS, without .local)
  const char* apName;         // "Plejd-Bridge-XXXX" (Wi-Fi setup hotspot)
};

// Start the WebServer on :8080 and advertise `_http._tcp` via mDNS. Call once from the Arduino
// loop task after Wi-Fi is up and HomeSpan has started mDNS. `store` is only used from loop().
void begin(cfg::ConfigStore& store, const RunInfo& info);

// Serve requests and run a pending restart / factory reset. Call from Arduino loop().
void loop();

}  // namespace settings
