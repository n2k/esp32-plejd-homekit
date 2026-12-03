#include "config/config_store.h"

#include <Arduino.h>
#include <esp_system.h>
#include <nvs_flash.h>

#include <cstdlib>
#include <cstring>

#include "config/outputs_blob.h"

namespace cfg {
namespace {
constexpr const char* kNs = "plejdcfg";
constexpr size_t kMaxBlob = 1 + kMaxOutputs * (3 + kNameMax);

void copyStr(Preferences& p, const char* key, char* dst, size_t cap) {
  if (cap == 0) return;
  dst[0] = 0;
  if (!p.isKey(key)) return;
  size_t n = p.getString(key, dst, cap);
  if (n >= cap) n = cap - 1;
  dst[n] = 0;
}
}  // namespace

bool ConfigStore::begin() {
  open_ = p_.begin(kNs, false);
  return open_;
}

// Blob must be present and decode cleanly (decode into heap temp; SiteInfo is ~2.2 KB).
bool ConfigStore::outputsValid() {
  size_t len = p_.isKey("outputs") ? p_.getBytesLength("outputs") : 0;
  if (len == 0 || len > kMaxBlob) return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(len));
  SiteInfo* tmp = static_cast<SiteInfo*>(malloc(sizeof(SiteInfo)));
  bool ok = false;
  if (buf && tmp && p_.getBytes("outputs", buf, len) == len) {
    memset(tmp, 0, sizeof(SiteInfo));
    ok = decodeOutputs(buf, len, *tmp) && tmp->count > 0;
  }
  free(buf);
  free(tmp);
  return ok;
}

StoredState ConfigStore::state() {
  StoredState s{};
  if (!open_) return s;
  s.hasWifi = p_.isKey("wifi_ssid") && p_.getString("wifi_ssid", "").length() > 0;
  s.hasKey = p_.isKey("crypto_key") && p_.getBytesLength("crypto_key") == 16;
  s.hasOutputs = outputsValid();
  s.hasSetupCode = p_.isKey("setup_code") && p_.getString("setup_code", "").length() == 8;
  s.version = p_.isKey("cfg_version") ? p_.getUChar("cfg_version", 0) : 0;
  String mode = p_.isKey("mode") ? p_.getString("mode", "") : String();
  s.modeWifi = mode == "wifi";
  s.modeWifiFallback = mode == "wififb";
  s.hasTmpCreds = p_.isKey("tmp_email") && p_.isKey("tmp_pass") && p_.getString("tmp_email", "").length() > 0 &&
                  p_.getString("tmp_pass", "").length() > 0;
  return s;
}

bool ConfigStore::loadRun(char ssid[33], char pass[65], char code[9], SiteInfo& site, char siteName[48]) {
  if (!open_) return false;
  if (!p_.isKey("crypto_key") || p_.getBytesLength("crypto_key") != 16) return false;
  size_t len = p_.isKey("outputs") ? p_.getBytesLength("outputs") : 0;
  if (len == 0 || len > kMaxBlob) return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(len));
  if (!buf) return false;
  bool ok = p_.getBytes("outputs", buf, len) == len;
  memset(&site, 0, sizeof(site));
  ok = ok && decodeOutputs(buf, len, site) && site.count > 0;
  free(buf);
  if (!ok) return false;
  if (p_.getBytes("crypto_key", site.key, 16) != 16) return false;
  copyStr(p_, "wifi_ssid", ssid, 33);
  copyStr(p_, "wifi_pass", pass, 65);
  copyStr(p_, "setup_code", code, 9);
  copyStr(p_, "site_name", siteName, 48);
  return ssid[0] != 0 && strlen(code) == 8;
}

bool ConfigStore::saveWifi(const char* ssid, const char* pass) {
  if (!open_) return false;
  if (p_.putString("wifi_ssid", ssid) == 0) return false;
  p_.putString("wifi_pass", pass);  // empty password (open network) is valid
  return true;
}

bool ConfigStore::loadWifi(char ssid[33], char pass[65]) {
  ssid[0] = 0;
  pass[0] = 0;
  if (!open_) return false;
  copyStr(p_, "wifi_ssid", ssid, 33);
  copyStr(p_, "wifi_pass", pass, 65);
  return ssid[0] != 0;
}

bool ConfigStore::saveSite(const SiteInfo& site) {
  if (!open_) return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(kMaxBlob));
  if (!buf) return false;
  size_t n = encodeOutputs(site, buf, kMaxBlob);
  bool ok = n > 0 && p_.putBytes("outputs", buf, n) == n;
  free(buf);
  return ok && p_.putBytes("crypto_key", site.key, 16) == 16;
}

bool ConfigStore::saveAll(const char* ssid, const char* pass, const char* code, const char* siteId,
                          const char* siteName, const SiteInfo& site) {
  if (!open_) return false;
  if (p_.isKey("cfg_version")) p_.remove("cfg_version");
  if (!saveWifi(ssid, pass)) return false;
  if (p_.putString("setup_code", code) == 0) return false;
  p_.putString("site_id", siteId);
  p_.putString("site_name", siteName);
  if (!saveSite(site)) return false;
  return p_.putUChar("cfg_version", 1) == 1;  // last
}

bool ConfigStore::setModeWifi(bool on) {
  if (!open_) return false;
  if (on) return p_.putString("mode", "wifi") > 0;
  if (p_.isKey("mode")) p_.remove("mode");
  return !p_.isKey("mode");
}

void ConfigStore::setModeWifiFallback() {
  if (open_) p_.putString("mode", "wififb");
}

bool ConfigStore::setTmpCreds(const char* email, const char* pass) {
  if (!open_) return false;
  if (!email || !pass || !email[0] || !pass[0] || p_.putString("tmp_email", email) == 0 ||
      p_.putString("tmp_pass", pass) == 0) {
    clearTmpCreds();
    return false;
  }
  return true;
}

void ConfigStore::clearTmpCreds() {
  if (!open_) return;
  if (p_.isKey("tmp_email")) p_.remove("tmp_email");
  if (p_.isKey("tmp_pass")) p_.remove("tmp_pass");
}

bool ConfigStore::takeTmpCreds(char email[96], char pass[96]) {
  if (!open_) return false;
  copyStr(p_, "tmp_email", email, 96);
  copyStr(p_, "tmp_pass", pass, 96);
  if (p_.isKey("tmp_email")) p_.remove("tmp_email");
  if (p_.isKey("tmp_pass")) p_.remove("tmp_pass");
  return email[0] != 0 && pass[0] != 0;
}

void ConfigStore::setLastResult(const char* msg) {
  if (open_) p_.putString("last_result", msg);
}

void ConfigStore::lastResult(char* out, size_t cap) {
  if (cap == 0) return;
  out[0] = 0;
  if (open_) copyStr(p_, "last_result", out, cap);
}

void ConfigStore::getSiteId(char out[40]) {
  out[0] = 0;
  if (open_) copyStr(p_, "site_id", out, 40);
}

void ConfigStore::factoryReset() {
  esp_err_t err = nvs_flash_erase();
  if (err != ESP_OK) Serial.printf("nvs_flash_erase failed: %d\n", (int)err);
  // de-inits the default partition; also wipes HomeSpan pairing data (intended)
  esp_restart();
}

}  // namespace cfg
