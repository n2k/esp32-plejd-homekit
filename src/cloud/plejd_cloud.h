#pragma once
// On-device Plejd cloud client (HTTPS). Used only in SETUP/FETCH modes.
#include <cstddef>

#include "config/site_model.h"

namespace cloud {

enum class Result { Ok, BadLogin, Network, Tls, Http, Parse, NoSites, NoKey, NoOutputs };
const char* describe(Result);  // short user-facing English text

struct SiteRef {
  char id[40];
  char title[48];
};

class PlejdCloud {
 public:
  ~PlejdCloud() { logoutLocal(); }
  Result login(const char* email, const char* password);  // session token kept in RAM only
  Result listSites(SiteRef* out, size_t cap, size_t& count);
  Result fetchSite(const char* siteId, cfg::SiteInfo& out);  // stream-parses the response
  void logout();                                             // wipes token

 private:
  void logoutLocal();
  char token_[96] = {0};
};

}  // namespace cloud
