#include "config.h"

#if HAS_OLED

#include "display/status_display.h"

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>

#include <string.h>

#include "bridge/status.h"

namespace display {
namespace {

constexpr int kSdaPin = 5;
constexpr int kSclPin = 6;
constexpr uint32_t kRedrawMs = 500;
constexpr uint32_t kEventMs = 5000;
constexpr size_t kMaxChars = 12;  // 72 px / 6 px per glyph

U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, /*clock=*/kSclPin, /*data=*/kSdaPin);
bool gReady = false;

// Shared between showEvent() (HomeSpan task) and tick() (Arduino loop task).
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
char gEvent[48] = "";
uint32_t gEventAt = 0;
bool gHaveEvent = false;

// Copy at most `maxChars` UTF-8 characters of src into dst (never splits a sequence).
void truncateUtf8(char* dst, size_t dstSize, const char* src, size_t maxChars) {
  size_t o = 0, chars = 0;
  for (size_t i = 0; src[i] && chars < maxChars;) {
    size_t len = 1;
    uint8_t c = static_cast<uint8_t>(src[i]);
    if (c >= 0xF0) len = 4;
    else if (c >= 0xE0) len = 3;
    else if (c >= 0xC0) len = 2;
    size_t avail = strnlen(src + i, len);
    if (avail < len || o + len >= dstSize) break;
    memcpy(dst + o, src + i, len);
    o += len;
    i += len;
    chars++;
  }
  dst[o] = '\0';
}

const char* meshShort(plejd::LinkState s) {
  switch (s) {
    case plejd::LinkState::Connected: return "ok";
    case plejd::LinkState::Scanning: return "scan";
    case plejd::LinkState::Connecting: return "conn";
    case plejd::LinkState::Authenticating: return "auth";
    case plejd::LinkState::AuthFailed: return "Bad key";
  }
  return "?";
}

void draw3(const char* l1, const char* l2, const char* l3) {
  u8g2.clearBuffer();
  u8g2.drawUTF8(0, 10, l1);
  u8g2.drawUTF8(0, 23, l2);
  u8g2.drawUTF8(0, 36, l3);
  u8g2.sendBuffer();
}

}  // namespace

void begin() {
  Wire.begin(kSdaPin, kSclPin);
  u8g2.begin();
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.setContrast(128);
  gReady = true;
  draw3("Plejd", "HomeKit", "starting");
}

void showEvent(const char* name, bool on, int pct) {
  char text[48];
  if (on && pct >= 0) snprintf(text, sizeof(text), "%s %d%%", name, pct);
  else snprintf(text, sizeof(text), "%s %s", name, on ? "on" : "off");
  char cut[48];
  truncateUtf8(cut, sizeof(cut), text, kMaxChars);

  portENTER_CRITICAL(&gMux);
  strlcpy(gEvent, cut, sizeof(gEvent));
  gEventAt = millis();
  gHaveEvent = true;
  portEXIT_CRITICAL(&gMux);
}

void tick() {
  static uint32_t lastDraw = 0;
  static bool drawnOnce = false;
  if (!gReady) return;
  uint32_t now = millis();
  if (drawnOnce && now - lastDraw < kRedrawMs) return;
  lastDraw = now;
  drawnOnce = true;

  const bool wifi = wifiUp();
  const plejd::LinkState link = meshLink();

  if (!homekitPaired()) {
    // HOMEKIT_SETUP_CODE is 8 digits, shown as XXXX-XXXX.
    char code[16];
    snprintf(code, sizeof(code), "%.4s-%.4s", HOMEKIT_SETUP_CODE, HOMEKIT_SETUP_CODE + 4);
    char l3[24];
    snprintf(l3, sizeof(l3), "W:%s P:%s", wifi ? "ok" : "..", meshShort(link));
    draw3("HomeKit", code, l3);
    return;
  }

  char l2[24];
  if (link == plejd::LinkState::AuthFailed) strlcpy(l2, "Bad key", sizeof(l2));
  else snprintf(l2, sizeof(l2), "Plejd %s", meshShort(link));

  char l3[48];
  char ev[48];
  bool showEv;
  portENTER_CRITICAL(&gMux);
  showEv = gHaveEvent && (now - gEventAt) < kEventMs;
  strlcpy(ev, gEvent, sizeof(ev));
  portEXIT_CRITICAL(&gMux);
  if (showEv) strlcpy(l3, ev, sizeof(l3));
  else snprintf(l3, sizeof(l3), "%u lights", (unsigned)PLEJD_OUTPUT_COUNT);

  draw3(wifi ? "WiFi ok" : "WiFi ..", l2, l3);
}

}  // namespace display

#else  // !HAS_OLED

#include "display/status_display.h"

namespace display {
void begin() {}
void showEvent(const char*, bool, int) {}
void tick() {}
}  // namespace display

#endif
