// Plejd -> HomeKit bridge. Boot-mode dispatch:
//   SETUP / Wi-Fi setup -> captive portal (portal::run, never returns)
//   FETCH               -> headless Plejd refresh (app::runFetch, never returns)
//   RUN                 -> HomeSpan bridge with one LightBulb per stored Plejd output,
//                          settings page on :8080, Wi-Fi fallback after 5 min offline.
#include <Arduino.h>
#include <HomeSpan.h>
#include <WiFi.h>
#include <esp_mac.h>

#include <atomic>
#include <new>

#include "app/fetch_mode.h"
#include "app/reset_button.h"
#include "app/wifi_fallback.h"
#include "bridge/plejd_light.h"
#include "bridge/status.h"
#include "config/boot_mode.h"
#include "config/config_store.h"
#include "config/setup_code.h"
#include "config/site_model.h"
#include "display/status_display.h"
#include "plejd/mesh.h"
#include "portal/portal.h"
#include "settings/settings_server.h"

plejd::Mesh gMesh;

namespace {

constexpr uint32_t kWifiFallbackMs = 5UL * 60UL * 1000UL;
constexpr uint32_t kHeapLogMs = 60UL * 1000UL;

cfg::ConfigStore gStore;
cfg::SiteInfo* gSite = nullptr;  // heap (~2.2 KB); lives for the whole RUN boot (light names)
char gCode[9] = "";
char gSiteName[48] = "";
char gHost[18] = "";  // plejd-bridge-xxxx
char gAp[18] = "";    // Plejd-Bridge-XXXX

PlejdLight* gLights[cfg::kMaxOutputs] = {};
size_t gLightCount = 0;

std::atomic<bool> gPaired{false};
std::atomic<bool> gNetUp{false};  // set by HomeSpan's connection callback (event task)

// Bridge AccessoryInformation whose loop() (HomeSpan task) caches the pairing
// state, since HomeSpan's controller list must not be read from other tasks.
struct BridgeInfo : Service::AccessoryInformation {
  BridgeInfo() : Service::AccessoryInformation() { new Characteristic::Identify(); }
  void loop() override {
    gPaired.store(homeSpan.controllerListBegin() != homeSpan.controllerListEnd());
  }
};

// Mesh task: must not block or touch HomeSpan. Hand off to the matching light(s).
void onState(const plejd::OutputState& s) {
  for (size_t i = 0; i < gLightCount; i++) {
    if (gLights[i] && gLights[i]->address == s.address) gLights[i]->applyFromMesh(s);
  }
}

// Mesh task: nothing to do; loop() logs link changes via gMesh.link().
void onLink(plejd::LinkState) {}

// HomeSpan event task, after it started mDNS. Only flags; loop() does the work.
void onConnection(int) { gNetUp.store(true); }

const char* linkName(plejd::LinkState s) {
  switch (s) {
    case plejd::LinkState::Scanning: return "Scanning";
    case plejd::LinkState::Connecting: return "Connecting";
    case plejd::LinkState::Authenticating: return "Authenticating";
    case plejd::LinkState::Connected: return "Connected";
    case plejd::LinkState::AuthFailed: return "AuthFailed";
  }
  return "?";
}

// mDNS host "plejd-bridge-xxxx": same MAC suffix as portal::apName(), lower hex.
void hostName(char out[18]) {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(out, 18, "plejd-bridge-%02x%02x", mac[4], mac[5]);
}

[[noreturn]] void runSetupPortal() {
  display::showSetup(gAp);
  portal::run(portal::Variant::Full, gStore);
}

void startRun() {
  char ssid[33] = "";
  char pass[65] = "";
  gSite = new (std::nothrow) cfg::SiteInfo;
  // HomeSpan's setPairingCode() halts forever on a code it rejects: validate first.
  if (!gSite || !gStore.loadRun(ssid, pass, gCode, *gSite, gSiteName) ||
      !cfg::validSetupCode(gCode)) {
    Serial.println("[run] stored config unreadable or invalid: starting setup");
    memset(pass, 0, sizeof(pass));
    runSetupPortal();
  }
  hostName(gHost);

  homeSpan.setPairingCode(gCode)
      .setWifiCredentials(ssid, pass)
      .setHostNameSuffix("")
      .setConnectionCallback(onConnection)
      .setLogLevel(1)
      .begin(Category::Bridges, "Plejd Bridge", gHost);
  memset(pass, 0, sizeof(pass));

  new SpanAccessory(1);
  new BridgeInfo();

  for (uint8_t i = 0; i < gSite->count; i++) {
    const cfg::OutputInfo& o = gSite->outputs[i];
    bool dup = false;
    for (size_t j = 0; j < gLightCount; j++) dup = dup || gLights[j]->address == o.address;
    if (dup) {  // HomeKit accessory IDs must be unique
      LOG0("[run] skipping duplicate Plejd address %u\n", o.address);
      continue;
    }
    new SpanAccessory(static_cast<uint32_t>(o.address) + 2);
    new Service::AccessoryInformation();
    new Characteristic::Identify();
    new Characteristic::Name(o.name);
    gLights[gLightCount++] = new PlejdLight(o);
  }
  LOG0("[run] %u light(s), site \"%s\"\n", (unsigned)gLightCount, gSiteName);

  display::setRun(gCode, gLightCount);
  gMesh.begin(gSite->key, onState, onLink);
  homeSpan.autoPoll();
}

}  // namespace

bool homekitPaired() { return gPaired.load(); }
bool wifiUp() { return WiFi.status() == WL_CONNECTED; }
plejd::LinkState meshLink() { return gMesh.link(); }

void setup() {
  Serial.begin(115200);
  app::startResetButtonWatcher();  // BOOT held 5 s -> factory reset, in every mode
  display::begin();
  portal::apName(gAp);

  if (!gStore.begin()) Serial.println("[boot] NVS namespace could not be opened");
  const cfg::StoredState st = gStore.state();
  const cfg::BootMode mode = cfg::chooseMode(st);
  // The Plejd password must never outlive one boot: only FETCH may consume it.
  if (mode != cfg::BootMode::Fetch) gStore.clearTmpCreds();

  switch (mode) {
    case cfg::BootMode::Setup:
      Serial.println("[boot] mode SETUP");
      runSetupPortal();
    case cfg::BootMode::WifiSetup:
      Serial.printf("[boot] mode WIFI SETUP (%s)\n", st.modeWifiFallback ? "fallback" : "change");
      display::showSetup(gAp);
      portal::run(st.modeWifiFallback ? portal::Variant::WifiFallback : portal::Variant::WifiOnly,
                  gStore);
    case cfg::BootMode::Fetch:
      Serial.println("[boot] mode FETCH");
      display::showFetch();
      app::runFetch(gStore);
    case cfg::BootMode::Run:
      Serial.println("[boot] mode RUN");
      break;
  }
  startRun();
}

void loop() {
  static bool settingsStarted = false;
  static uint32_t lastHeap = 0;
  static uint32_t wifiDownSince = 0;  // 0 boot counts as "down since boot"
  static plejd::LinkState lastLink = plejd::LinkState::Scanning;
  static bool linkLogged = false;
  const uint32_t now = millis();

  if (!settingsStarted && gNetUp.load()) {
    settings::RunInfo info{gCode, gSiteName, gSite, gHost, gAp};
    settings::begin(gStore, info);
    settingsStarted = true;
  }
  settings::loop();

  // Wi-Fi fallback: 5 continuous minutes without Wi-Fi (since boot or last disconnect).
  if (wifiUp()) wifiDownSince = now;
  else if (now - wifiDownSince >= kWifiFallbackMs) app::requestWifiFallback(gStore);

  plejd::LinkState link = gMesh.link();
  if (!linkLogged || link != lastLink) {
    LOG0("Plejd link: %s\n", linkName(link));
    lastLink = link;
    linkLogged = true;
  }

  if (now - lastHeap >= kHeapLogMs) {
    lastHeap = now;
    LOG0("Heap: free=%u min=%u maxblock=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
         (unsigned)ESP.getMaxAllocHeap());
  }

  display::tick();
  delay(5);
}
