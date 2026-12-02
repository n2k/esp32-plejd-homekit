#pragma once
#include <Preferences.h>

#include <cstddef>
#include <cstdint>

#include "config/boot_mode.h"
#include "config/site_model.h"

namespace cfg {

// NVS namespace "plejdcfg". Never logs secrets.
class ConfigStore {
 public:
  bool begin();
  StoredState state();
  bool loadRun(char ssid[33], char pass[65], char code[9], SiteInfo& site, char siteName[48]);
  // cfg_version is written last: a power cut mid-save leaves an incomplete config -> Setup.
  bool saveAll(const char* ssid, const char* pass, const char* code, const char* siteId,
               const char* siteName, const SiteInfo& site);
  bool saveWifi(const char* ssid, const char* pass);
  bool loadWifi(char ssid[33], char pass[65]);  // false if no SSID saved
  bool saveSite(const SiteInfo& site);  // outputs first, then crypto_key
  bool setModeWifi(bool on);    // on: mode="wifi"; off: clears any mode (also "wififb"). false on NVS error
  void setModeWifiFallback();   // mode="wififb"
  // Rejects empty email/pass; writes email then pass; on any failure removes both and returns false.
  // NOTE for boot dispatcher: call clearTmpCreds() whenever the chosen mode != Fetch.
  bool setTmpCreds(const char* email, const char* pass);
  void clearTmpCreds();
  bool takeTmpCreds(char email[96], char pass[96]);  // reads AND erases
  void setLastResult(const char* msg);
  void lastResult(char* out, size_t cap);
  void getSiteId(char out[40]);
  static void factoryReset();  // nvs_flash_erase(); esp_restart()

 private:
  bool outputsValid();
  Preferences p_;
  bool open_ = false;
};

}  // namespace cfg
