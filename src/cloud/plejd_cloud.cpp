#include "cloud/plejd_cloud.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>

#include <cstring>

#include "cloud/amazon_root_ca1.h"
#include "config/site_parser.h"

namespace cloud {
namespace {

constexpr const char* kBase = "https://cloud.plejd.com";
constexpr const char* kAppId = "zHtVqXt8k4yFyk2QGmgp48D9xZr2G94xWYnF4dak";
constexpr uint32_t kTimeoutMs = 15000;

// Opens a POST and returns the HTTP status (or an HTTPClient error code < 0).
int openPost(HTTPClient& http, NetworkClientSecure& tls, const char* path, const char* token,
             const String& body) {
  tls.setCACert(AMAZON_ROOT_CA1);
  tls.setHandshakeTimeout(kTimeoutMs / 1000);  // seconds
  http.setConnectTimeout(kTimeoutMs);
  http.setTimeout(kTimeoutMs);
  http.useHTTP10(true);  // no chunked encoding: getStream() yields raw JSON
  String url = String(kBase) + path;
  if (!http.begin(tls, url)) return HTTPC_ERROR_CONNECTION_REFUSED;
  http.addHeader("X-Parse-Application-Id", kAppId);
  http.addHeader("Content-Type", "application/json");
  if (token && *token) http.addHeader("X-Parse-Session-Token", token);
  return http.POST(body);
}

// HTTPClient reports connect and handshake failures alike as an error code; the TLS
// client's last mbedTLS error distinguishes a failed handshake from a plain network fault.
Result mapTransportError(int code, NetworkClientSecure& tls) {
  char buf[64];
  if (code == HTTPC_ERROR_CONNECTION_REFUSED) {
    int e = tls.lastError(buf, sizeof(buf));
    // 0 = no TLS error (e.g. DNS), -1 = TCP connect failure/timeout; anything else is mbedTLS.
    if (e != 0 && e != -1) return Result::Tls;
  }
  return Result::Network;
}

}  // namespace

const char* describe(Result r) {
  switch (r) {
    case Result::Ok: return "OK";
    case Result::BadLogin: return "Wrong Plejd e-mail or password";
    case Result::Network: return "Could not reach Plejd cloud (network)";
    case Result::Tls: return "Secure connection to Plejd cloud failed";
    case Result::Http: return "Plejd cloud returned an error";
    case Result::Parse: return "Could not read Plejd cloud response";
    case Result::NoSites: return "No sites found on this Plejd account";
    case Result::NoKey: return "Site has no crypto key";
    case Result::NoOutputs: return "Site has no usable lights";
  }
  return "Unknown error";
}

Result PlejdCloud::login(const char* email, const char* password) {
  memset(token_, 0, sizeof(token_));
  JsonDocument req;
  req["username"] = email;
  req["password"] = password;
  String body;
  serializeJson(req, body);

  NetworkClientSecure tls;
  HTTPClient http;
  int code = openPost(http, tls, "/parse/login", nullptr, body);
  memset(body.begin(), 0, body.length());  // wipe the copy holding the password
  body = String();
  if (code <= 0) {
    Result r = mapTransportError(code, tls);
    http.end();
    return r;
  }
  JsonDocument filter;
  filter["sessionToken"] = true;
  filter["code"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  Serial.printf("[cloud] login HTTP %d\n", code);
  if (code != 200) {
    if (!err && doc["code"] == 101) return Result::BadLogin;
    return Result::Http;
  }
  if (err) return Result::Parse;
  const char* tok = doc["sessionToken"];
  if (!tok || !*tok || strlen(tok) >= sizeof(token_)) return Result::Parse;
  strcpy(token_, tok);
  return Result::Ok;
}

Result PlejdCloud::listSites(SiteRef* out, size_t cap, size_t& count) {
  count = 0;
  if (!token_[0]) return Result::Http;
  NetworkClientSecure tls;
  HTTPClient http;
  int code = openPost(http, tls, "/parse/functions/getSiteList", token_, "{}");
  if (code <= 0) {
    Result r = mapTransportError(code, tls);
    http.end();
    return r;
  }
  Serial.printf("[cloud] getSiteList HTTP %d\n", code);
  if (code != 200) {
    http.end();
    return Result::Http;
  }
  JsonDocument filter;
  filter["result"][0]["site"]["siteId"] = true;
  filter["result"][0]["site"]["title"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter),
                                             DeserializationOption::NestingLimit(32));
  http.end();
  if (err) return Result::Parse;
  for (JsonVariantConst e : doc["result"].as<JsonArrayConst>()) {
    const char* id = e["site"]["siteId"];
    if (!id || !*id || strlen(id) >= sizeof(out[0].id)) continue;
    if (count >= cap) break;
    const char* title = e["site"]["title"] | "";
    strncpy(out[count].id, id, sizeof(out[count].id) - 1);
    out[count].id[sizeof(out[count].id) - 1] = 0;
    cfg::copyUtf8Truncated(title, out[count].title, sizeof(out[count].title) - 1);
    count++;
  }
  return count ? Result::Ok : Result::NoSites;
}

Result PlejdCloud::fetchSite(const char* siteId, cfg::SiteInfo& out) {
  if (!token_[0]) return Result::Http;
  if (!siteId || !*siteId) return Result::Http;
  for (const char* c = siteId; *c; ++c) {
    bool ok = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-';
    if (!ok) return Result::Http;
  }
  NetworkClientSecure tls;
  HTTPClient http;
  String path = String("/parse/functions/getSiteById?siteId=") + siteId;
  int code = openPost(http, tls, path.c_str(), token_, "{}");
  if (code <= 0) {
    Result r = mapTransportError(code, tls);
    http.end();
    return r;
  }
  Serial.printf("[cloud] getSiteById HTTP %d\n", code);
  if (code != 200) {
    http.end();
    return Result::Http;
  }
  auto& stream = http.getStream();
  cfg::ParseError pe = cfg::parseSiteResponse(stream, out);
  http.end();
  switch (pe) {
    case cfg::ParseError::None: return Result::Ok;
    case cfg::ParseError::BadJson: return Result::Parse;
    case cfg::ParseError::NoKey: return Result::NoKey;
    case cfg::ParseError::NoOutputs: return Result::NoOutputs;
  }
  return Result::Parse;
}

void PlejdCloud::logout() {
  if (token_[0]) {
    NetworkClientSecure tls;
    HTTPClient http;
    int code = openPost(http, tls, "/parse/logout", token_, "{}");
    Serial.printf("[cloud] logout HTTP %d\n", code);
    http.end();
  }
  logoutLocal();
}

void PlejdCloud::logoutLocal() { memset(token_, 0, sizeof(token_)); }

}  // namespace cloud
