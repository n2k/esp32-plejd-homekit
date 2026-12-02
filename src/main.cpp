// Plejd -> HomeKit bridge: one HomeSpan bridge with a LightBulb accessory per
// Plejd output (PLEJD_OUTPUTS in include/config.h).
#include <Arduino.h>
#include <HomeSpan.h>
#include <WiFi.h>

#include <atomic>

#include "bridge/plejd_light.h"
#include "bridge/status.h"
#include "config.h"
#include "display/status_display.h"
#include "plejd/mesh.h"

plejd::Mesh gMesh;

static PlejdLight* gLights[PLEJD_OUTPUT_COUNT] = {};
static std::atomic<bool> gPaired{false};

// Bridge AccessoryInformation whose loop() (HomeSpan task) caches the pairing
// state, since HomeSpan's controller list must not be read from other tasks.
struct BridgeInfo : Service::AccessoryInformation {
  BridgeInfo() : Service::AccessoryInformation() { new Characteristic::Identify(); }
  void loop() override {
    gPaired.store(homeSpan.controllerListBegin() != homeSpan.controllerListEnd());
  }
};

bool homekitPaired() { return gPaired.load(); }
bool wifiUp() { return WiFi.status() == WL_CONNECTED; }
plejd::LinkState meshLink() { return gMesh.link(); }

// Mesh task: must not block or touch HomeSpan. Hand off to the matching light(s).
static void onState(const plejd::OutputState& s) {
  for (size_t i = 0; i < PLEJD_OUTPUT_COUNT; i++) {
    if (gLights[i] && gLights[i]->address == s.address) gLights[i]->applyFromMesh(s);
  }
}

// Mesh task: nothing to do; loop() logs link changes via gMesh.link().
static void onLink(plejd::LinkState) {}

static const char* linkName(plejd::LinkState s) {
  switch (s) {
    case plejd::LinkState::Scanning: return "Scanning";
    case plejd::LinkState::Connecting: return "Connecting";
    case plejd::LinkState::Authenticating: return "Authenticating";
    case plejd::LinkState::Connected: return "Connected";
    case plejd::LinkState::AuthFailed: return "AuthFailed";
  }
  return "?";
}

void setup() {
  Serial.begin(115200);
  display::begin();

  homeSpan.setPairingCode(HOMEKIT_SETUP_CODE)
      .setWifiCredentials(WIFI_SSID, WIFI_PASSWORD)
      .setLogLevel(1)
      .begin(Category::Bridges, "Plejd Bridge");

  new SpanAccessory();
  new BridgeInfo();

  for (size_t i = 0; i < PLEJD_OUTPUT_COUNT; i++) {
    const PlejdOutputConfig& cfg = PLEJD_OUTPUTS[i];
    new SpanAccessory();
    new Service::AccessoryInformation();
    new Characteristic::Identify();
    new Characteristic::Name(cfg.name);
    gLights[i] = new PlejdLight(cfg);
  }

  gMesh.begin(PLEJD_CRYPTO_KEY, onState, onLink);
  homeSpan.autoPoll();
}

void loop() {
  static uint32_t lastHeap = 0;
  static plejd::LinkState lastLink = plejd::LinkState::Scanning;
  static bool linkLogged = false;

  plejd::LinkState link = gMesh.link();
  if (!linkLogged || link != lastLink) {
    LOG1("Plejd link: %s\n", linkName(link));
    lastLink = link;
    linkLogged = true;
  }

  uint32_t now = millis();
  if (now - lastHeap >= 30000) {
    lastHeap = now;
    LOG1("Heap: free=%u min=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
  }

  display::tick();
  delay(100);
}
