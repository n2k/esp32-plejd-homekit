#pragma once
// Plejd site JSON -> SiteInfo. Pure (ArduinoJson only), host-testable.
#include <ArduinoJson.h>

#include <cstddef>

#include "config/site_model.h"

namespace cfg {

// Rules: see plan "Global Constraints" (port of tools/fetch_plejd.py).
ParseError classifySite(JsonVariantConst site, SiteInfo& out);
// Copies at most maxBytes of src into dst (capacity maxBytes+1), never
// splitting a UTF-8 code point.
void copyUtf8Truncated(const char* src, char* dst, size_t maxBytes);

// Filter documents keeping only the fields classifySite reads.
// `wrapInResult` shapes it for {"result":[ {site} ]} (getSiteById response).
void buildSiteFilter(JsonDocument& filter, bool wrapInResult);
// Diagnostics: text of the last deserializeJson error in parseSite/parseSiteResponse ("Ok" if none).
inline const char*& lastJsonError() { static const char* e = "Ok"; return e; }

// Final step after deserializing a filtered document.
ParseError classifyDocument(const JsonDocument& doc, bool wrapInResult, SiteInfo& out);

// Stream whose top level is the site object.
template <class Reader>
ParseError parseSite(Reader& in, SiteInfo& out) {
  JsonDocument filter;
  buildSiteFilter(filter, false);
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, in, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(32));
  lastJsonError() = err.c_str();
  if (err) return ParseError::BadJson;
  return classifyDocument(doc, false, out);
}

// getSiteById HTTP response: {"result":[ {site} ]}.
template <class Reader>
ParseError parseSiteResponse(Reader& in, SiteInfo& out) {
  JsonDocument filter;
  buildSiteFilter(filter, true);
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, in, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(32));
  lastJsonError() = err.c_str();
  if (err) return ParseError::BadJson;
  return classifyDocument(doc, true, out);
}

}  // namespace cfg
