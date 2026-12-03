#include "portal/portal.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>

#include "cloud/plejd_cloud.h"
#include "config/setup_code.h"
#include "portal/portal_html.h"

namespace portal {
namespace {

constexpr uint32_t kJoinTimeoutMs = 20000;
constexpr uint32_t kWifiInactivityMs = 10UL * 60 * 1000;  // WifiOnly / WifiFallback
constexpr uint32_t kFallbackQuietMs = 2UL * 60 * 1000;    // no user requests for this long...
constexpr uint32_t kFallbackRetryEveryMs = 60UL * 1000;   // ...then retry the saved network this often
constexpr uint32_t kFallbackRetryWindowMs = 15000;        // per retry attempt
constexpr uint32_t kRestartDelayMs = 1000;
constexpr size_t kMaxSites = 8;
constexpr size_t kMaxScan = 25;

enum class State { Idle, Joining, Login, ChooseSite, Fetching, Done, Error };

const char* stateName(State s) {
  switch (s) {
    case State::Idle: return "idle";
    case State::Joining: return "joining";
    case State::Login: return "login";
    case State::ChooseSite: return "choose_site";
    case State::Fetching: return "fetching";
    case State::Done: return "done";
    case State::Error: return "error";
  }
  return "idle";
}

void wipe(void* p, size_t n) {
  memset(p, 0, n);
  asm volatile("" ::: "memory");  // keep the memset
}

void wipe(String& s) {
  if (s.length()) wipe(s.begin(), s.length());
  s = String();
}

// Copies src into dst[cap]; false if empty-and-required or too long.
bool take(const String& src, char* dst, size_t cap, bool required) {
  dst[0] = 0;
  if (src.length() >= cap) return false;
  if (required && src.length() == 0) return false;
  memcpy(dst, src.c_str(), src.length() + 1);
  return true;
}

bool hasCtl(const char* s) {
  for (; *s; ++s)
    if (static_cast<uint8_t>(*s) < 0x20 || *s == 0x7f) return true;
  return false;
}

// ArduinoJson 7 emits bytes < 0x20 (other than \b\f\n\r\t) raw -> invalid JSON. Replace them.
const char* clean(const char* src, char* buf, size_t cap) {
  size_t i = 0;
  for (; src[i] && i + 1 < cap; i++) {
    uint8_t c = static_cast<uint8_t>(src[i]);
    buf[i] = (c < 0x20 || c == 0x7f) ? '?' : src[i];
  }
  buf[i] = 0;
  return buf;
}

bool validSiteId(const char* id) {
  for (const char* c = id; *c; ++c) {
    bool ok = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') ||
              *c == '_' || *c == '-';
    if (!ok) return false;
  }
  return true;
}

struct Job {
  bool pending = false;
  char ssid[33] = {0};
  char pass[65] = {0};
  char email[96] = {0};
  char password[96] = {0};
  char siteId[40] = {0};
};

struct Ctx {
  Variant variant = Variant::Full;
  cfg::ConfigStore* store = nullptr;
  WebServer server{80};
  DNSServer dns;
  IPAddress apIp;
  char ap[18] = {0};
  String home;  // "http://<ap ip>/"

  State state = State::Idle;
  char message[112] = {0};
  Job job;

  // Results kept in RAM until /save.
  char joinedSsid[33] = {0};
  char joinedPass[65] = {0};
  cloud::SiteRef sites[kMaxSites];
  size_t siteCount = 0;
  cfg::SiteInfo* site = nullptr;  // heap (~2.2 KB)
  char siteId[40] = {0};
  char siteName[48] = {0};
  char code[9] = {0};  // generated once per portal session (Full)

  uint32_t lastRequest = 0;  // last real user request (captive probes excluded)
  bool restartPending = false;
  uint32_t restartAt = 0;

  // WifiFallback: retry the saved network while the user is not using the page.
  char savedSsid[33] = {0};
  char savedPass[65] = {0};
  bool retrying = false;
  uint32_t retryStart = 0;
  uint32_t lastRetry = 0;
};

Ctx* g = nullptr;

bool jobBusy() {
  return g->job.pending || g->state == State::Joining || g->state == State::Login ||
         g->state == State::Fetching;
}

void setState(State s, const char* msg = "") {
  g->state = s;
  snprintf(g->message, sizeof(g->message), "%s", msg);
  Serial.printf("[portal] state=%s %s\n", stateName(s), msg);
}

void pump() {
  g->dns.processNextRequest();
  g->server.handleClient();
}

void pumpFor(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    pump();
    delay(5);
  }
}

void touch() { g->lastRequest = millis(); }

void noCache() {
  g->server.sendHeader("Cache-Control", "no-store");
}

void stopRetry() {
  if (!g->retrying) return;
  WiFi.disconnect();
  g->retrying = false;
  g->lastRetry = millis();
}

void clearJoined() {
  wipe(g->joinedPass, sizeof(g->joinedPass));
  g->joinedSsid[0] = 0;
}

// ---- job (runs from the portal loop, never inside a request handler) ----

void failJob(const char* msg) {
  wipe(&g->job, sizeof(g->job));
  setState(State::Error, msg);
}

bool joinWifi(Job& j) {
  if (WiFi.status() == WL_CONNECTED && strcmp(g->joinedSsid, j.ssid) == 0 &&
      strcmp(g->joinedPass, j.pass) == 0) {
    return true;  // e.g. re-post with siteId after choosing a site
  }
  clearJoined();
  WiFi.disconnect();
  pumpFor(100);
  Serial.printf("[portal] joining \"%s\"\n", j.ssid);
  WiFi.begin(j.ssid, j.pass[0] ? j.pass : nullptr);
  bool noSsid = false, authFail = false;
  uint32_t t0 = millis();
  while (millis() - t0 < kJoinTimeoutMs) {
    wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) break;
    if (st == WL_NO_SSID_AVAIL) noSsid = true;
    if (st == WL_CONNECT_FAILED) authFail = true;
    pump();
    delay(10);
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();  // stop the STA scanning channels (it disturbs the hotspot)
    Serial.printf("[portal] join failed (noSsid=%d authFail=%d)\n", noSsid, authFail);
    // core 3.3.x rarely reports a wrong WPA2 password as CONNECT_FAILED, and NO_SSID can latch
    // transiently: one combined message is more honest than a guess.
    char m[112];
    snprintf(m, sizeof(m), "Couldn't join %s \xE2\x80\x94 check the password and that it's a 2.4 GHz network.",
             j.ssid);
    failJob(m);
    return false;
  }
  snprintf(g->joinedSsid, sizeof(g->joinedSsid), "%s", j.ssid);
  memcpy(g->joinedPass, j.pass, sizeof(g->joinedPass));
  Serial.printf("[portal] joined \"%s\" ip=%s channel=%d\n", j.ssid, WiFi.localIP().toString().c_str(),
                (int)WiFi.channel());
  return true;
}

uint32_t rng() { return esp_random(); }

void runJob() {
  Job& j = g->job;
  j.pending = false;
  setState(State::Joining);
  if (!joinWifi(j)) return;

  if (g->variant != Variant::Full) {
    char m[64];
    snprintf(m, sizeof(m), "Connected to %s", j.ssid);
    wipe(&j, sizeof(j));
    setState(State::Done, m);
    return;
  }

  setState(State::Login);
  pump();
  cloud::PlejdCloud c;
  cloud::Result r = c.login(j.email, j.password);
  wipe(j.password, sizeof(j.password));
  Serial.printf("[portal] login: %s\n", cloud::describe(r));
  if (r != cloud::Result::Ok) {
    c.logout();
    failJob(cloud::describe(r));
    return;
  }
  pump();

  size_t n = 0;
  r = c.listSites(g->sites, kMaxSites, n);
  if (r != cloud::Result::Ok) {
    c.logout();
    failJob(cloud::describe(r));
    return;
  }
  Serial.printf("[portal] %u site(s)\n", (unsigned)n);
  for (size_t i = 0; i < n; i++) Serial.printf("[portal]   site \"%s\"\n", g->sites[i].title);

  const cloud::SiteRef* chosen = nullptr;
  if (j.siteId[0]) {
    for (size_t i = 0; i < n; i++)
      if (strcmp(g->sites[i].id, j.siteId) == 0) chosen = &g->sites[i];
    if (!chosen) {
      c.logout();
      failJob("That home was not found on this Plejd account.");
      return;
    }
  } else if (n == 1) {
    chosen = &g->sites[0];
  } else {
    g->siteCount = n;
    c.logout();
    wipe(&j, sizeof(j));
    setState(State::ChooseSite, "Choose your home");
    return;
  }
  pump();

  setState(State::Fetching);
  pump();
  if (!g->site) g->site = static_cast<cfg::SiteInfo*>(malloc(sizeof(cfg::SiteInfo)));
  if (!g->site) {
    c.logout();
    failJob("Out of memory");
    return;
  }
  memset(g->site, 0, sizeof(cfg::SiteInfo));
  r = c.fetchSite(chosen->id, *g->site);
  if (r == cloud::Result::Ok && g->site->count == 0) r = cloud::Result::NoOutputs;
  c.logout();
  Serial.printf("[portal] fetch \"%s\": %s, %u light(s)\n", chosen->title, cloud::describe(r),
                (unsigned)g->site->count);
  if (r != cloud::Result::Ok) {
    wipe(g->site, sizeof(cfg::SiteInfo));
    failJob(cloud::describe(r));
    return;
  }
  snprintf(g->siteId, sizeof(g->siteId), "%s", chosen->id);
  snprintf(g->siteName, sizeof(g->siteName), "%s", chosen->title);
  if (!cfg::validSetupCode(g->code)) cfg::generateSetupCode(rng, g->code);
  wipe(&j, sizeof(j));
  setState(State::Done);
}

// ---- HTTP handlers ----

void handleRoot() {
  touch();
  noCache();
  g->server.send(200, "text/html; charset=utf-8", kPage);
}

void handleRedirect() {  // captive probes and any unknown path
  g->server.sendHeader("Location", g->home, true);
  g->server.send(302, "text/plain", "");
}

void handleScan() {
  touch();
  noCache();
  if (jobBusy() || g->restartPending) {
    g->server.send(409, "text/plain", "Busy");
    return;
  }
  stopRetry();
  int n = WiFi.scanNetworks(false, false);
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  if (n > 0) {
    // Order indices by RSSI (strongest first), then emit unique, non-hidden SSIDs.
    static int16_t idx[64];
    int m = n > 64 ? 64 : n;
    for (int i = 0; i < m; i++) idx[i] = i;
    for (int i = 1; i < m; i++)
      for (int k = i; k > 0 && WiFi.RSSI(idx[k]) > WiFi.RSSI(idx[k - 1]); k--) {
        int16_t t = idx[k];
        idx[k] = idx[k - 1];
        idx[k - 1] = t;
      }
    for (int i = 0; i < m && arr.size() < kMaxScan; i++) {
      String s = WiFi.SSID(idx[i]);
      if (s.length() == 0 || s.length() > 32 || hasCtl(s.c_str())) continue;
      bool dup = false;
      for (JsonObject o : arr)
        if (s == o["ssid"].as<const char*>()) dup = true;
      if (dup) continue;
      JsonObject o = arr.add<JsonObject>();
      o["ssid"] = s;
      o["rssi"] = WiFi.RSSI(idx[i]);
      o["secure"] = WiFi.encryptionType(idx[i]) != WIFI_AUTH_OPEN;
    }
  }
  WiFi.scanDelete();
  String out;
  serializeJson(doc, out);
  g->server.send(200, "application/json", out);
}

void handleConnect() {
  touch();
  noCache();
  WebServer& s = g->server;
  if (g->restartPending) {
    s.send(409, "text/plain", "Settings are saved; the bridge is restarting.");
    return;
  }
  if (jobBusy()) {
    s.send(409, "text/plain", "The bridge is busy. Please wait.");
    return;
  }
  Job& j = g->job;
  wipe(&j, sizeof(j));
  String pass = s.arg("pass");
  String password = s.arg("password");
  const char* err = nullptr;
  if (!take(s.arg("ssid"), j.ssid, sizeof(j.ssid), true) || hasCtl(j.ssid)) err = "Choose a Wi-Fi network (max 32 characters).";
  else if (!take(pass, j.pass, sizeof(j.pass), false) || (j.pass[0] && strlen(j.pass) < 8))
    err = "A Wi-Fi password has 8 to 64 characters.";
  else if (g->variant == Variant::Full) {
    if (!take(s.arg("email"), j.email, sizeof(j.email), true) ||
        !take(password, j.password, sizeof(j.password), true))
      err = "Enter your Plejd e-mail and password.";
    else if (!take(s.arg("siteId"), j.siteId, sizeof(j.siteId), false) || !validSiteId(j.siteId))
      err = "Invalid home selection.";
  }
  wipe(pass);
  wipe(password);
  if (err) {
    wipe(&j, sizeof(j));
    s.send(400, "text/plain", err);
    return;
  }
  stopRetry();
  // A new attempt invalidates earlier results (the setup code is kept for the session).
  g->siteCount = 0;
  g->siteId[0] = g->siteName[0] = 0;
  if (g->site) wipe(g->site, sizeof(cfg::SiteInfo));
  j.pending = true;
  setState(State::Joining);
  s.send(202, "text/plain", "Started");
}

void handleStatus() {
  touch();
  noCache();
  JsonDocument doc;
  doc["variant"] = g->variant == Variant::Full ? "full" : g->variant == Variant::WifiOnly ? "wifi" : "wififb";
  doc["ap"] = g->ap;
  doc["state"] = stateName(g->state);
  char msg[sizeof(g->message)];
  doc["message"] = clean(g->message, msg, sizeof(msg));
  JsonArray sites = doc["sites"].to<JsonArray>();
  JsonArray lights = doc["lights"].to<JsonArray>();
  if (g->state == State::ChooseSite) {
    for (size_t i = 0; i < g->siteCount; i++) {
      JsonObject o = sites.add<JsonObject>();
      o["id"] = g->sites[i].id;
      char t[sizeof(g->sites[i].title)];
      o["title"] = clean(g->sites[i].title, t, sizeof(t));
    }
  }
  if (g->state == State::Done) {
    doc["ssid"] = g->joinedSsid;
    if (g->variant == Variant::Full && g->site) {
      for (uint8_t i = 0; i < g->site->count; i++) {
        JsonObject o = lights.add<JsonObject>();
        char n[sizeof(g->site->outputs[i].name)];
        o["name"] = clean(g->site->outputs[i].name, n, sizeof(n));
        o["dimmable"] = g->site->outputs[i].dimmable;
      }
      char f[10];
      snprintf(f, sizeof(f), "%.4s-%.4s", g->code, g->code + 4);
      doc["setupCode"] = f;
      char t[sizeof(g->siteName)];
      doc["siteName"] = clean(g->siteName, t, sizeof(t));
    }
  }
  String out;
  serializeJson(doc, out);
  g->server.send(200, "application/json", out);
}

void handleSave() {
  touch();
  noCache();
  WebServer& s = g->server;
  if (g->restartPending) {
    s.send(200, "text/plain", "Restarting");  // retried /save after a lost response
    return;
  }
  if (g->state != State::Done) {
    s.send(409, "text/plain", "Nothing to save yet. Press Connect first.");
    return;
  }
  bool ok;
  if (g->variant == Variant::Full) {
    ok = g->site && g->site->count > 0 &&
         g->store->saveAll(g->joinedSsid, g->joinedPass, g->code, g->siteId, g->siteName, *g->site);
    if (ok) g->store->setModeWifi(false);  // clear any stale "wifi"/"wififb"
  } else {
    ok = g->store->saveWifi(g->joinedSsid, g->joinedPass);
    if (ok) g->store->setModeWifi(false);
  }
  Serial.printf("[portal] save: %s\n", ok ? "ok" : "FAILED");
  if (!ok) {
    s.send(500, "text/plain", "Could not save the settings. Try again. If this keeps happening, hold BOOT for 5 seconds to reset the bridge.");
    return;
  }
  s.send(200, "text/plain", "Restarting");
  g->restartPending = true;
  g->restartAt = millis();
}

// ---- timers ----

[[noreturn]] void leaveWifiMode(const char* why) {
  Serial.printf("[portal] %s: back to normal mode\n", why);
  g->store->setModeWifi(false);  // clears "wifi" and "wififb"; old credentials kept
  delay(100);
  ESP.restart();
  for (;;) {}
}

void fallbackTick(uint32_t now) {
  if (g->retrying) {
    if (WiFi.status() == WL_CONNECTED) leaveWifiMode("saved Wi-Fi is back");
    if (now - g->retryStart >= kFallbackRetryWindowMs) {
      WiFi.disconnect();
      g->retrying = false;
      g->lastRetry = now;
      Serial.println("[portal] saved Wi-Fi still unreachable");
    }
    return;
  }
  bool idle = g->state == State::Idle || g->state == State::Error;
  if (idle && !g->job.pending && now - g->lastRequest >= kFallbackQuietMs &&
      now - g->lastRetry >= kFallbackRetryEveryMs) {
    Serial.printf("[portal] retrying saved Wi-Fi \"%s\"\n", g->savedSsid);
    WiFi.begin(g->savedSsid, g->savedPass[0] ? g->savedPass : nullptr);
    g->retrying = true;
    g->retryStart = now;
  }
}

}  // namespace

void apName(char out[18]) {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(out, 18, "Plejd-Bridge-%02X%02X", mac[4], mac[5]);
}

void run(Variant v, cfg::ConfigStore& store) {
  g = new Ctx();
  g->variant = v;
  g->store = &store;
  apName(g->ap);
  if (v == Variant::WifiFallback) store.loadWifi(g->savedSsid, g->savedPass);

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(g->ap);  // open network
  delay(100);
  g->apIp = WiFi.softAPIP();
  g->home = String("http://") + g->apIp.toString() + "/";
  g->dns.setErrorReplyCode(DNSReplyCode::NoError);
  g->dns.start(53, "*", g->apIp);

  WebServer& s = g->server;
  s.on("/", HTTP_GET, handleRoot);
  s.on("/scan", HTTP_GET, handleScan);
  s.on("/status", HTTP_GET, handleStatus);
  s.on("/connect", HTTP_POST, handleConnect);
  s.on("/save", HTTP_POST, handleSave);
  s.onNotFound(handleRedirect);  // /generate_204, /hotspot-detect.html, /connecttest.txt, /ncsi.txt, ...
  s.begin();

  const char* vn = v == Variant::Full ? "full" : v == Variant::WifiOnly ? "wifi-only" : "wifi-fallback";
  Serial.printf("[portal] %s portal on \"%s\" at %s\n", vn, g->ap, g->apIp.toString().c_str());

  g->lastRequest = g->lastRetry = millis();
  for (;;) {
    pump();
    if (g->job.pending) runJob();
    uint32_t now = millis();
    if (g->restartPending) {
      if (now - g->restartAt >= kRestartDelayMs) {
        Serial.println("[portal] restarting");
        delay(50);
        ESP.restart();
      }
    } else if (v != Variant::Full) {
      if (!jobBusy() && now - g->lastRequest >= kWifiInactivityMs) leaveWifiMode("10 min without activity");
      if (v == Variant::WifiFallback) fallbackTick(now);
    }
    delay(2);
  }
}

}  // namespace portal
