#include "app/fetch_mode.h"

#include <Arduino.h>
#include <WiFi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cloud/plejd_cloud.h"

namespace app {
namespace {

constexpr uint32_t kJoinTimeoutMs = 30000;

void wipe(void* p, size_t n) {
  memset(p, 0, n);
  asm volatile("" ::: "memory");
}

[[noreturn]] void finish(cfg::ConfigStore& store, const char* result) {
  Serial.printf("[fetch] result: %s\n", result);
  store.setLastResult(result);
  delay(100);
  ESP.restart();
  for (;;) {}
}

}  // namespace

void runFetch(cfg::ConfigStore& store) {
  char email[96], pass[96];
  bool haveCreds = store.takeTmpCreds(email, pass);  // erased from NVS before anything else
  if (!haveCreds) {
    wipe(pass, sizeof(pass));
    finish(store, "Refresh failed: no Plejd login given");
  }

  char siteId[40];
  store.getSiteId(siteId);
  char ssid[33], wpass[65];
  if (!siteId[0] || !store.loadWifi(ssid, wpass)) {
    wipe(pass, sizeof(pass));
    wipe(wpass, sizeof(wpass));
    finish(store, "Refresh failed: incomplete configuration");
  }

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  Serial.printf("[fetch] joining \"%s\"\n", ssid);
  WiFi.begin(ssid, wpass[0] ? wpass : nullptr);
  wipe(wpass, sizeof(wpass));
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < kJoinTimeoutMs) delay(100);
  if (WiFi.status() != WL_CONNECTED) {
    wipe(pass, sizeof(pass));
    finish(store, "Wi-Fi not reachable");
  }

  cloud::PlejdCloud c;
  cloud::Result r = c.login(email, pass);
  wipe(pass, sizeof(pass));
  wipe(email, sizeof(email));
  Serial.printf("[fetch] login: %s\n", cloud::describe(r));

  char result[64];
  if (r == cloud::Result::Ok) {
    auto* site = static_cast<cfg::SiteInfo*>(malloc(sizeof(cfg::SiteInfo)));
    if (!site) {
      snprintf(result, sizeof(result), "Refresh failed: out of memory");
    } else {
      memset(site, 0, sizeof(cfg::SiteInfo));
      r = c.fetchSite(siteId, *site);
      Serial.printf("[fetch] fetch: %s, %u light(s)\n", cloud::describe(r), (unsigned)site->count);
      if (cfg::shouldApplyFetch(r == cloud::Result::Ok, site->count)) {
        if (store.saveSite(*site)) snprintf(result, sizeof(result), "Updated: %u lights", (unsigned)site->count);
        else snprintf(result, sizeof(result), "Refresh failed: could not save");
      } else {
        if (r == cloud::Result::Ok) r = cloud::Result::NoOutputs;
        snprintf(result, sizeof(result), "%s", cloud::describe(r));
      }
      wipe(site, sizeof(cfg::SiteInfo));  // holds the crypto key
      free(site);
    }
  } else {
    snprintf(result, sizeof(result), "%s", cloud::describe(r));
  }
  c.logout();
  finish(store, result);
}

}  // namespace app
