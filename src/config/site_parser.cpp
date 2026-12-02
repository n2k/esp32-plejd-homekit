#include "config/site_parser.h"

#include <cstdlib>
#include <cstring>

namespace cfg {

namespace {
constexpr int kTraitPower = 0x1, kTraitDim = 0x2, kTraitCover = 0x10, kTraitClimate = 0x20;

// 1 = dimmable light, 0 = relay, -1 = skip.
int classifyDevice(JsonVariantConst d) {
  int traits = d["traits"] | 0;
  const char* type = d["outputType"] | (const char*)nullptr;
  if (type) {
    if (!strcmp(type, "LIGHT")) return (traits & kTraitDim) ? 1 : 0;
    if (!strcmp(type, "RELAY")) return 0;
    if (!strcmp(type, "COVERABLE")) return -1;
  }
  if (traits & (kTraitClimate | kTraitCover)) return -1;
  if (traits & kTraitPower) return (traits & kTraitDim) ? 1 : 0;
  return -1;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseKey(const char* s, uint8_t key[16]) {
  if (!s) return false;
  int nibbles = 0;
  for (; *s; s++) {
    if (*s == '-') continue;
    int v = hexVal(*s);
    if (v < 0 || nibbles >= 32) return false;
    if (nibbles % 2 == 0) key[nibbles / 2] = (uint8_t)(v << 4);
    else key[nibbles / 2] |= (uint8_t)v;
    nibbles++;
  }
  return nibbles == 32;
}

struct Entry {
  const char* title;
  const char* room;
  uint8_t address;
  bool dimmable;
};
}  // namespace

void copyUtf8Truncated(const char* src, char* dst, size_t maxBytes) {
  size_t len = src ? strlen(src) : 0;
  if (len > maxBytes) {
    len = maxBytes;
    while (len > 0 && (((unsigned char)src[len]) & 0xC0) == 0x80) len--;
  }
  if (len) memcpy(dst, src, len);
  dst[len] = '\0';
}

ParseError classifySite(JsonVariantConst site, SiteInfo& out) {
  if (!site.is<JsonObjectConst>()) return ParseError::NoKey;
  SiteInfo tmp;
  memset(&tmp, 0, sizeof(tmp));
  if (!parseKey(site["plejdMesh"]["cryptoKey"] | (const char*)nullptr, tmp.key)) return ParseError::NoKey;

  static_assert(kMaxOutputs <= 64, "stack entry table");
  Entry entries[kMaxOutputs];
  size_t n = 0;

  JsonArrayConst settings = site["outputSettings"];
  JsonArrayConst devices = site["devices"];
  JsonArrayConst plejdDevices = site["plejdDevices"];
  JsonArrayConst rooms = site["rooms"];

  for (JsonPairConst dev : site["outputAddress"].as<JsonObjectConst>()) {
    const char* deviceId = dev.key().c_str();
    bool follower = false;
    for (JsonVariantConst p : plejdDevices) {
      const char* id = p["deviceId"] | (const char*)nullptr;
      if (id && !strcmp(id, deviceId)) {
        follower = p["isFellowshipFollower"] | false;
        break;
      }
    }
    if (follower) continue;
    for (JsonPairConst o : dev.value().as<JsonObjectConst>()) {
      if (n >= kMaxOutputs) break;
      int output = atoi(o.key().c_str());
      int address = o.value() | -1;
      if (address < 0 || address > 255) continue;
      JsonVariantConst st;
      for (JsonVariantConst s : settings) {
        const char* id = s["deviceId"] | (const char*)nullptr;
        if (id && !strcmp(id, deviceId) && s["output"].is<int>() && s["output"].as<int>() == output) {
          st = s;
          break;
        }
      }
      if (st.isNull()) continue;
      const char* parseId = st["deviceParseId"] | (const char*)nullptr;
      if (!parseId) continue;
      JsonVariantConst device;
      for (JsonVariantConst d : devices) {
        const char* oid = d["objectId"] | (const char*)nullptr;
        if (oid && !strcmp(oid, parseId)) {
          device = d;
          break;
        }
      }
      if (device.isNull()) continue;
      int cls = classifyDevice(device);
      if (cls < 0) continue;
      const char* room = "";
      const char* roomId = device["roomId"] | (const char*)nullptr;
      if (roomId) {
        for (JsonVariantConst r : rooms) {
          const char* rid = r["roomId"] | (const char*)nullptr;
          if (rid && !strcmp(rid, roomId)) {
            room = r["title"] | "";
            break;
          }
        }
      }
      entries[n++] = Entry{device["title"] | "", room, (uint8_t)address, cls == 1};
    }
  }
  if (n == 0) return ParseError::NoOutputs;

  for (size_t i = 0; i < n; i++) {
    bool dup = false;
    for (size_t j = 0; j < n && !dup; j++) dup = j != i && !strcmp(entries[i].title, entries[j].title);
    OutputInfo& oi = tmp.outputs[i];
    oi.address = entries[i].address;
    oi.dimmable = entries[i].dimmable;
    if (dup && entries[i].room[0]) {
      // Suffix is appended before truncating so the room part is kept when it fits.
      size_t tl = strlen(entries[i].title), rl = strlen(entries[i].room);
      char* full = (char*)malloc(tl + rl + 2);
      if (!full) return ParseError::BadJson;
      memcpy(full, entries[i].title, tl);
      full[tl] = ' ';
      memcpy(full + tl + 1, entries[i].room, rl + 1);
      copyUtf8Truncated(full, oi.name, kNameMax);
      free(full);
    } else {
      copyUtf8Truncated(entries[i].title, oi.name, kNameMax);
    }
  }
  tmp.count = (uint8_t)n;
  out = tmp;
  return ParseError::None;
}

void buildSiteFilter(JsonDocument& filter, bool wrapInResult) {
  JsonObject f = wrapInResult ? filter["result"].add<JsonObject>() : filter.to<JsonObject>();
  f["plejdMesh"]["cryptoKey"] = true;
  f["outputAddress"] = true;
  JsonObject s = f["outputSettings"].add<JsonObject>();
  s["deviceId"] = true;
  s["output"] = true;
  s["deviceParseId"] = true;
  JsonObject d = f["devices"].add<JsonObject>();
  d["objectId"] = true;
  d["deviceId"] = true;
  d["title"] = true;
  d["traits"] = true;
  d["outputType"] = true;
  d["roomId"] = true;
  JsonObject p = f["plejdDevices"].add<JsonObject>();
  p["deviceId"] = true;
  p["isFellowshipFollower"] = true;
  JsonObject r = f["rooms"].add<JsonObject>();
  r["roomId"] = true;
  r["title"] = true;
}

ParseError classifyDocument(const JsonDocument& doc, bool wrapInResult, SiteInfo& out) {
  if (wrapInResult) return classifySite(doc["result"][0], out);
  return classifySite(doc.as<JsonVariantConst>(), out);
}

}  // namespace cfg
