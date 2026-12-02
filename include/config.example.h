// Example config. Copy to include/config.h, or generate it with:
//   python3 tools/fetch_plejd.py
// include/config.h contains secrets and is gitignored.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define WIFI_SSID "my-wifi"
#define WIFI_PASSWORD "my-wifi-password"
#define HOMEKIT_SETUP_CODE "46637726"  // 8 digits, no dashes
#define HAS_OLED 1                     // 1 if an SSD1306 OLED is attached, else 0

// Plejd mesh crypto key (16 bytes) from the Plejd cloud site details.
static const uint8_t PLEJD_CRYPTO_KEY[16] = {0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,
                                             0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};

struct PlejdOutputConfig {
  const char* name;
  uint8_t address;
  bool dimmable;
};

static const PlejdOutputConfig PLEJD_OUTPUTS[] = {
    {"Kitchen ceiling", 11, true},
    {"Outlet", 12, false},
};
static const size_t PLEJD_OUTPUT_COUNT = 2;
