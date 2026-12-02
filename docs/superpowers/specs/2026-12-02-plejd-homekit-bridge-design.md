# Plejd → HomeKit bridge on ESP32-C3 — Design

Status: approved 2026-12-02

## Intent

Expose Plejd smart lights in Apple Home using a single ESP32 as the bridge, with
no Homebridge, Home Assistant, or always-on computer. The project will be shared
with a friend who builds his own firmware with his own Plejd key and Wi-Fi.

## Goals

- Plejd lights (dimmers) and relays appear as HomeKit Lightbulb accessories behind one bridge.
- Control from Home app reaches the lights; changes made from Plejd switches/app are reflected in HomeKit.
- Per-user setup: one script fetches the key + device list from the Plejd cloud and writes a config; then build and flash.
- Optional 0.42" OLED support for boards that have it (the owner's board); same firmware works without a screen.
- Fully local at runtime (cloud is only contacted once, from the computer, by the setup script).

## Non-goals (v1)

- Scenes, buttons, motion sensors, covers, thermostats.
- On-device setup portal / cloud login on the ESP32.
- OTA updates.

## Anti-goals

- Credentials or the Plejd key ending up in a shared repo.
- A bridge that silently stops working after a BLE drop (must reconnect by itself).

## Constraints

- Owner's hardware: ESP32-C3 SuperMini, 4 MB flash, single core, ~400 KB SRAM, ceramic antenna.
  OLED: SSD1306 0.42", visible 72×40, I2C SDA=GPIO5, SCL=GPIO6.
- Friend's board is unknown — any ESP32 with BLE (C3/S3/classic) should work; OLED off by default.
- Wi-Fi + BLE + HomeKit concurrently: RAM is the main risk; use NimBLE, not Bluedroid.
- BLE range: board must be within a few metres of at least one Plejd device.

## Approaches considered

1. **HomeSpan + PlatformIO (Arduino), NimBLE, custom Plejd C++ module, Python config generator. — CHOSEN.**
   HomeSpan already downloaded, mature, supports C3; PlatformIO installed; fewest moving parts.
2. ESPHome + community HomeKit component + custom Plejd component — YAML config is friendly, but
   ESPHome has no native HomeKit; adds a third-party dependency and component-framework overhead on a tight chip.
3. ESP-IDF + Apple esp-homekit-sdk — leanest memory, but much more code and discards HomeSpan.

## Design

### Setup flow
1. `python3 tools/fetch_plejd.py` — prompts for Plejd email/password, picks site (if several),
   Wi-Fi SSID/password, HomeKit setup code (8 digits, default generated), OLED yes/no.
   Logs into Plejd cloud (same API as pyplejd `cloud/`), writes `include/config.h`.
2. `pio run -t upload` (env per board: `esp32c3-oled` default, plus a generic env).
3. Home app → Add Accessory → enter setup code.

`include/config.h` is gitignored; `include/config.example.h` is committed.

`config.h` contains: `WIFI_SSID`, `WIFI_PASSWORD`, `HOMEKIT_SETUP_CODE`, `PLEJD_CRYPTO_KEY`
(16 bytes), `HAS_OLED`, and a device table `{ name, mesh_address, dimmable }`.

### Firmware modules
- **main**: HomeSpan bridge init (`homeSpan.begin(Category::Bridges, ...)`, Wi-Fi creds and
  pairing code from config), one Accessory per Plejd device with `Service::LightBulb`
  (+ `Characteristic::Brightness` if dimmable).
- **plejd_ble**: NimBLE client. Scan for Plejd service UUID `31ba0001-6085-4726-be45-040c957391b5`,
  pick strongest RSSI, connect, auth (write 0x00 to AUTH, read challenge, write
  `sha256(key XOR challenge)` folded to 16 bytes), read PING/subscribe LASTDATA.
  Encrypt/decrypt = AES-128-ECB over `addr|addr|addr[0:4]` (reversed MAC) as keystream, XOR.
  Uses mbedTLS (built into ESP32). Ping every ~3 s, reconnect with backoff on failure.
- **Commands**: on/off and brightness payloads as in pyplejd `payload_encode.py`; a small
  outgoing queue so HomeKit callbacks never block on BLE.
- **State updates**: parse LASTDATA notifications → update HomeSpan characteristics (`setVal`).
- **display** (compiled only if `HAS_OLED`): U8g2 SSD1306 72×40; shows setup code until paired,
  then Wi-Fi / Plejd status and brief "light X on 60%" events. No QR (too small to scan).

### Error handling
- BLE disconnect → status shown, automatic rescan/reconnect; HomeKit keeps last known state.
- Auth failure → log + display "Bad key", retry slowly (likely wrong config).
- Wi-Fi handled by HomeSpan.

### Testing
- Host-side unit tests (PlatformIO `native` env) for crypto (auth response, encrypt/decrypt)
  and payload encoding, using vectors generated from pyplejd.
- On-device: free-heap logging at boot and after BLE+HomeKit up; manual check with real lights.

## Left to the builder
- Exact Plejd cloud endpoints and parsing (port from pyplejd `cloud/`).
- Brightness scaling between HomeKit 0–100 and Plejd 0–255/0–65535 (follow pyplejd).
- Display layout details.
