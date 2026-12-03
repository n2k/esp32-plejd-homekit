#include "settings/settings_server.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>

#include <cstdarg>
#include <cstring>

#include "bridge/status.h"
#include "settings/auth.h"

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

namespace settings {
namespace {

constexpr uint16_t kPort = 8080;
constexpr uint32_t kRestartDelayMs = 1000;

enum class Pending { None, Restart, FactoryReset };

WebServer* gServer = nullptr;
Auth* gAuth = nullptr;
cfg::ConfigStore* gStore = nullptr;
RunInfo gInfo{};
Pending gPending = Pending::None;
uint32_t gPendingAt = 0;

uint32_t rng() { return esp_random(); }

const char* linkName(plejd::LinkState s) {
  switch (s) {
    case plejd::LinkState::Scanning: return "searching for a Plejd device";
    case plejd::LinkState::Connecting: return "connecting";
    case plejd::LinkState::Authenticating: return "authenticating";
    case plejd::LinkState::Connected: return "connected";
    case plejd::LinkState::AuthFailed: return "wrong crypto key (refresh lights)";
  }
  return "?";
}

// Streams a chunked HTML response through a small stack buffer (no big Strings).
class Out {
 public:
  explicit Out(WebServer& s) : s_(s) {}

  void begin(int code) {
    s_.sendHeader("Cache-Control", "no-store");
    s_.sendHeader("X-Frame-Options", "DENY");
    s_.sendHeader("X-Content-Type-Options", "nosniff");
    s_.sendHeader("Referrer-Policy", "no-referrer");
    s_.setContentLength(CONTENT_LENGTH_UNKNOWN);
    s_.send(code, "text/html; charset=utf-8", "");
    raw(kHead);
  }

  void raw(const char* t) {
    while (*t) put(*t++);
  }

  // HTML-escaped text (names, messages, SSIDs).
  void esc(const char* t) {
    for (; t && *t; t++) {
      switch (*t) {
        case '&': raw("&amp;"); break;
        case '<': raw("&lt;"); break;
        case '>': raw("&gt;"); break;
        case '"': raw("&quot;"); break;
        case '\'': raw("&#39;"); break;
        default: put(*t);
      }
    }
  }

  // Formatted trusted text (numbers, fixed strings). Not for untrusted input.
  void fmt(const char* f, ...) __attribute__((format(printf, 2, 3))) {
    char tmp[96];
    va_list ap;
    va_start(ap, f);
    vsnprintf(tmp, sizeof(tmp), f, ap);
    va_end(ap);
    raw(tmp);
  }

  void end() {
    raw("</body></html>");
    flush();
    s_.sendContent("");  // terminating chunk
  }

 private:
  static constexpr const char* kHead =
      "<!DOCTYPE html><html lang=en><head><meta charset=utf-8>"
      "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
      "<title>Plejd Bridge</title><style>"
      "body{font:16px -apple-system,system-ui,sans-serif;margin:0 auto;padding:12px 16px;"
      "max-width:460px;background:#f2f2f7;color:#111}"
      "h1{font-size:22px;margin:8px 0}h2{font-size:17px;margin:0 0 8px}"
      ".c{background:#fff;border-radius:12px;padding:14px 16px;margin:12px 0}"
      "label{display:block;margin:10px 0 4px;font-weight:600}"
      "input,button{width:100%;box-sizing:border-box;font-size:16px;padding:11px;"
      "border:1px solid #bbb;border-radius:9px}"
      "button{background:#007a5a;color:#fff;border:0;font-weight:600;margin-top:12px}"
      "button.w{background:#b3261e}button.g{background:#666}"
      ".m{color:#555}.e{color:#c00;font-weight:600}"
      "table{border-collapse:collapse;width:100%}td{padding:3px 0;vertical-align:top}"
      "td:first-child{color:#555;width:42%}ul{padding-left:20px;margin:4px 0}"
      "</style></head><body><h1>Plejd Bridge</h1>";

  void put(char c) {
    buf_[n_++] = c;
    if (n_ == sizeof(buf_)) flush();
  }
  void flush() {
    if (n_) s_.sendContent(buf_, n_);
    n_ = 0;
  }

  WebServer& s_;
  char buf_[512];
  size_t n_ = 0;
};

// Extract the `sid` cookie value (at most 40 chars; Auth::check rejects anything but 32 hex).
void sessionToken(char out[41]) {
  out[0] = 0;
  String h = gServer->header("Cookie");
  const char* c = h.c_str();
  for (const char* p = c; (p = strstr(p, "sid=")) != nullptr; p += 4) {
    if (p != c && p[-1] != ' ' && p[-1] != ';') continue;
    p += 4;
    size_t n = 0;
    while (p[n] && p[n] != ';' && p[n] != ' ' && n < 40) {
      out[n] = p[n];
      n++;
    }
    out[n] = 0;
    return;
  }
}

// DNS-rebinding guard: only answer requests addressed to this bridge by its mDNS name or IP.
bool hostOk() {
  String h = gServer->hostHeader();
  h.toLowerCase();
  if (h.endsWith(":8080")) h.remove(h.length() - 5);
  if (h.length() == 0) return false;
  char local[32];
  snprintf(local, sizeof(local), "%s.local", gInfo.hostName);
  if (h == local) return true;
  return wifiUp() && h == WiFi.localIP().toString();
}

// Call first in every handler; answers 403 and returns false for a foreign Host header.
bool guard() {
  if (hostOk()) return true;
  char body[200];
  if (wifiUp()) {
    snprintf(body, sizeof(body), "<p>Open http://%s.local:%u or http://%s:%u</p>", gInfo.hostName, (unsigned)kPort,
             WiFi.localIP().toString().c_str(), (unsigned)kPort);
  } else {
    snprintf(body, sizeof(body), "<p>Open http://%s.local:%u</p>", gInfo.hostName, (unsigned)kPort);
  }
  gServer->send(403, "text/html; charset=utf-8", body);
  return false;
}

bool authed() {
  char tok[41];
  sessionToken(tok);
  return gAuth->check(tok, millis());
}

void redirectHome() {
  gServer->sendHeader("Location", "/");
  gServer->sendHeader("Cache-Control", "no-store");
  gServer->send(303, "text/plain", "");
}

// Wipe a String's characters in place (used for the Plejd password copy).
void wipe(String& s) {
  if (s.length()) memset(s.begin(), 0, s.length());
}

// A one-message page.
void messagePage(int code, const char* title, const char* msg) {
  Out o(*gServer);
  o.begin(code);
  o.raw("<div class=c><h2>");
  o.esc(title);
  o.raw("</h2><p>");
  o.esc(msg);
  o.raw("</p><p><a href=/>Back to the bridge</a></p></div>");
  o.end();
}

void loginPage(const char* error) {
  Out o(*gServer);
  o.begin(error ? 401 : 200);
  o.raw("<form class=c method=post action=/login><h2>Log in</h2>"
        "<p class=m>Enter the HomeKit setup code (8 digits) that was shown during setup.</p>");
  if (error) {
    o.raw("<p class=e>");
    o.esc(error);
    o.raw("</p>");
  }
  o.raw("<label for=code>Setup code</label>"
        "<input id=code name=code inputmode=numeric autocomplete=off required maxlength=12>"
        "<button>Log in</button></form>");
  o.end();
}

void row(Out& o, const char* k, const char* v) {
  o.raw("<tr><td>");
  o.esc(k);
  o.raw("</td><td>");
  o.esc(v);
  o.raw("</td></tr>");
}

void statusPage() {
  Out o(*gServer);
  o.begin(200);
  char tmp[96];

  o.raw("<div class=c><h2>Status</h2><table>");
  row(o, "Firmware", FW_VERSION);
  if (wifiUp()) {
    snprintf(tmp, sizeof(tmp), "connected to %s (%d dBm)", WiFi.SSID().c_str(), (int)WiFi.RSSI());
    row(o, "Wi-Fi", tmp);
    row(o, "IP address", WiFi.localIP().toString().c_str());
  } else {
    row(o, "Wi-Fi", "not connected");
  }
  snprintf(tmp, sizeof(tmp), "%s.local:%u", gInfo.hostName, (unsigned)kPort);
  row(o, "Address", tmp);
  row(o, "Plejd", linkName(meshLink()));
  row(o, "HomeKit", homekitPaired() ? "paired" : "not paired yet");
  row(o, "Plejd site", gInfo.siteName && gInfo.siteName[0] ? gInfo.siteName : "-");
  char last[96];
  gStore->lastResult(last, sizeof(last));
  row(o, "Last refresh", last[0] ? last : "-");
  snprintf(tmp, sizeof(tmp), "%u KB (lowest %u KB, largest block %u KB)", (unsigned)(ESP.getFreeHeap() / 1024),
           (unsigned)(ESP.getMinFreeHeap() / 1024), (unsigned)(ESP.getMaxAllocHeap() / 1024));
  row(o, "Free memory", tmp);
  uint32_t up = millis() / 1000;
  snprintf(tmp, sizeof(tmp), "%lud %luh %lum", (unsigned long)(up / 86400),
           (unsigned long)(up / 3600 % 24), (unsigned long)(up / 60 % 60));
  row(o, "Uptime", tmp);
  o.raw("</table></div>");

  const cfg::SiteInfo* site = gInfo.site;
  o.fmt("<div class=c><h2>Lights (%u)</h2><ul>", site ? (unsigned)site->count : 0u);
  for (uint8_t i = 0; site && i < site->count; i++) {
    o.raw("<li>");
    o.esc(site->outputs[i].name);
    o.fmt(" <span class=m>%s, address %u</span></li>",
          site->outputs[i].dimmable ? "dimmer" : "on/off", (unsigned)site->outputs[i].address);
  }
  o.raw("</ul></div>");

  o.raw("<form class=c method=post action=/refresh><h2>Refresh lights from Plejd</h2>"
        "<p class=m>Use this after adding, removing or renaming lights in the Plejd app. "
        "The bridge restarts and is back in about a minute. Your Plejd password is only "
        "kept until that restart.</p>"
        "<label for=email>Plejd email</label>"
        "<input id=email name=email type=email autocomplete=username required maxlength=95>"
        "<label for=pw>Plejd password</label>"
        "<input id=pw name=password type=password autocomplete=current-password required "
        "maxlength=95><button>Refresh lights</button></form>");

  o.raw("<form class=c method=post action=/wifi><h2>Change Wi-Fi</h2>"
        "<p class=m>The bridge restarts and opens the Wi-Fi network <b>");
  o.esc(gInfo.apName);
  o.raw("</b>. Join it from your phone and pick the new network. If nothing is changed within "
        "10 minutes it goes back to the current Wi-Fi. Lights and HomeKit pairing are kept.</p>"
        "<button class=g>Change Wi-Fi</button></form>");

  o.raw("<div class=c><h2>Factory reset</h2><p class=m>Erases everything, including the HomeKit "
        "pairing.</p><form method=get action=/reset><button class=w>Factory reset...</button>"
        "</form></div>"
        "<form method=post action=/logout><button class=g>Log out</button></form>");
  o.end();
}

void handleRoot() {
  if (!guard()) return;
  if (authed()) statusPage();
  else loginPage(nullptr);
}

void handleLogin() {
  if (!guard()) return;
  // Keep digits only, so "1234-5678" and "123-45-678" both work.
  char code[16];
  size_t n = 0;
  {
    String in = gServer->arg("code");
    for (size_t i = 0; i < in.length() && n < sizeof(code) - 1; i++)
      if (in[i] >= '0' && in[i] <= '9') code[n++] = in[i];
    wipe(in);
  }
  code[n] = 0;
  uint32_t now = millis();
  char tok[33];
  bool ok = gAuth->login(code, now, tok, rng);
  memset(code, 0, sizeof(code));
  if (!ok) {
    Serial.println("[settings] login failed");
    loginPage(gAuth->locked(now) ? "Too many attempts. Wait a minute and try again."
                                 : "Wrong setup code.");
    return;
  }
  Serial.println("[settings] login ok");
  char cookie[96];
  snprintf(cookie, sizeof(cookie), "sid=%s; HttpOnly; SameSite=Strict; Path=/", tok);
  memset(tok, 0, sizeof(tok));
  gServer->sendHeader("Set-Cookie", cookie);
  memset(cookie, 0, sizeof(cookie));
  redirectHome();
}

void handleLogout() {
  if (!guard()) return;
  char tok[41];
  sessionToken(tok);
  gAuth->logout(tok);
  gServer->sendHeader("Set-Cookie", "sid=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0");
  redirectHome();
}

void schedule(Pending p) {
  gPending = p;
  gPendingAt = millis();
}

void handleRefresh() {
  if (!guard()) return;
  if (!authed()) return redirectHome();
  if (gPending != Pending::None) return messagePage(409, "Busy", "The bridge is restarting.");
  String email = gServer->arg("email");
  String pass = gServer->arg("password");
  email.trim();
  bool ok = email.length() <= 95 && pass.length() <= 95 &&
            gStore->setTmpCreds(email.c_str(), pass.c_str());
  wipe(pass);
  wipe(email);
  if (!ok) {
    Serial.println("[settings] refresh: could not store temporary login");
    messagePage(400, "Refresh not started",
                "Enter both your Plejd email and password (or the bridge could not save them). "
                "Nothing was changed.");
    return;
  }
  Serial.println("[settings] refresh requested: restarting into FETCH");
  messagePage(200, "Refreshing",
              "Refreshing lights from Plejd. The bridge restarts and is back in about a minute; "
              "then reload this page to see the result.");
  schedule(Pending::Restart);
}

void handleWifi() {
  if (!guard()) return;
  if (!authed()) return redirectHome();
  if (gPending != Pending::None) return messagePage(409, "Busy", "The bridge is restarting.");
  if (!gStore->setModeWifi(true)) {
    Serial.println("[settings] change Wi-Fi: could not save the mode");
    messagePage(500, "Change Wi-Fi failed",
                "The bridge could not save the setting. Nothing was changed; try again.");
    return;
  }
  Serial.println("[settings] change Wi-Fi requested: restarting into the Wi-Fi portal");
  char msg[200];
  snprintf(msg, sizeof(msg),
           "The bridge is restarting. Join the Wi-Fi network %s from your phone within 10 minutes "
           "and choose the new network.",
           gInfo.apName);
  messagePage(200, "Change Wi-Fi", msg);
  schedule(Pending::Restart);
}

void handleResetConfirm() {  // GET: shows the confirm form only, changes nothing
  if (!guard()) return;
  if (!authed()) return redirectHome();
  Out o(*gServer);
  o.begin(200);
  o.raw("<form class=c method=post action=/reset><h2>Factory reset?</h2>"
        "<p>This erases the Wi-Fi settings, the Plejd lights and the HomeKit pairing. Afterwards "
        "remove the bridge from the Home app and set it up again from scratch.</p>"
        "<input type=hidden name=confirm value=yes>"
        "<button class=w>Yes, erase everything</button></form>"
        "<p><a href=/>Cancel</a></p>");
  o.end();
}

void handleReset() {
  if (!guard()) return;
  if (!authed()) return redirectHome();
  if (gServer->arg("confirm") != "yes") return redirectHome();
  if (gPending != Pending::None) return messagePage(409, "Busy", "The bridge is restarting.");
  Serial.println("[settings] factory reset requested");
  char msg[160];
  snprintf(msg, sizeof(msg),
           "Erasing everything and restarting. Then join the Wi-Fi network %s to set it up again.",
           gInfo.apName);
  messagePage(200, "Factory reset", msg);
  schedule(Pending::FactoryReset);
}

}  // namespace

void begin(cfg::ConfigStore& store, const RunInfo& info) {
  if (gServer) return;
  gStore = &store;
  gInfo = info;
  gAuth = new Auth(info.setupCode);
  gServer = new WebServer(kPort);
  static const char* kHeaders[] = {"Cookie"};
  gServer->collectHeaders(kHeaders, 1);
  gServer->on("/", HTTP_GET, handleRoot);
  gServer->on("/login", HTTP_POST, handleLogin);
  gServer->on("/logout", HTTP_POST, handleLogout);
  gServer->on("/refresh", HTTP_POST, handleRefresh);
  gServer->on("/wifi", HTTP_POST, handleWifi);
  gServer->on("/reset", HTTP_GET, handleResetConfirm);
  gServer->on("/reset", HTTP_POST, handleReset);
  gServer->onNotFound([] { gServer->send(404, "text/plain", "Not found"); });
  gServer->begin();
  if (MDNS.addService("_http", "_tcp", kPort))
    Serial.printf("[settings] http://%s.local:%u/\n", info.hostName, (unsigned)kPort);
  else
    Serial.println("[settings] mDNS _http service not added");
}

void loop() {
  if (!gServer) return;
  // ACCEPTED RISK (controller ruling, review I2): the arduino-esp32 WebServer buffers a whole
  // POST body (up to the client's Content-Length) and unbounded header lines before routing and
  // auth. A LAN client can therefore exhaust the heap with one large request and crash/reboot
  // the bridge; it recovers by restarting (config is in NVS). Not fixed: LAN-only exposure.
  gServer->handleClient();
  static uint32_t lastExpire = 0;
  if (millis() - lastExpire >= 5000) {  // keeps Auth wrap-safe when nobody logs in for weeks
    lastExpire = millis();
    gAuth->expire(lastExpire);
  }
  if (gPending != Pending::None && millis() - gPendingAt >= kRestartDelayMs) {
    if (gPending == Pending::FactoryReset) cfg::ConfigStore::factoryReset();
    ESP.restart();
  }
}

}  // namespace settings
