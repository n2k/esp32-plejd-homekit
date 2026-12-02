# Plejd → HomeKit Bridge Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** ESP32 firmware that bridges Plejd lights/relays (BLE mesh) to Apple HomeKit, configured per user by a setup script.

**Architecture:** PlatformIO Arduino project. Pure-C++ Plejd protocol layer (crypto + payload encode/parse, unit-tested on host) under a NimBLE mesh client that runs its own FreeRTOS task with a command queue. HomeSpan exposes one bridge with a LightBulb accessory per Plejd output. Optional U8g2 OLED status screen behind `HAS_OLED`. `tools/fetch_plejd.py` (stdlib-only Python) logs into the Plejd cloud once and writes `include/config.h`.

**Tech Stack:** pioarduino platform 55.03.37 (Arduino-ESP32 core 3.3.x), HomeSpan 2.1.8, NimBLE-Arduino 2.x, U8g2, mbedTLS, Unity (PlatformIO test), Python 3 stdlib.

**Spec:** `docs/superpowers/specs/2026-12-02-plejd-homekit-bridge-design.md`

## Global Constraints

- HomeSpan 2.1.8 requires Arduino-ESP32 core **≥ 3.3.0** → `platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.37/platform-espressif32.zip` (already cached locally).
- BLE stack: NimBLE only (never Bluedroid) — RAM.
- Plejd service UUID `31ba0001-6085-4726-be45-040c957391b5`; characteristics (same suffix): LIGHTLEVEL `31ba0003`, DATA `31ba0004`, LASTDATA `31ba0005`, AUTH `31ba0009`, PING `31ba000a`.
- `include/config.h` is gitignored and never committed; `include/config.example.h` is committed.
- Default env `esp32c3-oled`: board `esp32-c3-devkitm-1`, `-DARDUINO_USB_CDC_ON_BOOT=1`, `HAS_OLED` from config. OLED: U8g2 SSD1306 72×40 (`U8G2_SSD1306_72X40_ER_F_HW_I2C`), SDA=GPIO5, SCL=GPIO6.
- v1 scope: outputs whose device `outputType` is `LIGHT` or `RELAY` (or traits POWER, with DIM → dimmable). Everything else skipped by the script.
- No cloud access from the ESP32.
- `fetch_plejd.py` uses only the Python standard library (PlatformIO already requires Python, so this adds no install).

## Review Focus

1. **BLE link drops / gateway node powered off** → bridge rescans and reconnects with backoff; HomeKit keeps last state. Test: `test_backoff_sequence` in Task 4.
2. **HomeKit command while disconnected** → command is queued (latest value per address wins) and sent after reconnect, not dropped or blocking HomeSpan. Test: `test_queue_coalesces_per_address` in Task 4.
3. **Brightness edges**: HomeKit 0 % with power on, 100 % → 255, Plejd dim byte 1 → HomeKit 1 % (never 0 while on). Test: `test_brightness_mapping` in Task 3.
4. **Wrong crypto key** → auth "succeeds" at GATT level but ping fails; must report `AuthFailed`, show "Bad key", retry slowly (60 s), not hammer. Test: `test_backoff_auth_failed` in Task 4.
5. **Plejd site with names that are long / non-ASCII (å ä ö)** → config.h must escape them as valid C string literals; HomeSpan names accept UTF-8. Test: `test_c_string_escaping` in Task 1.

---

## File Structure

```
platformio.ini                 envs: esp32c3-oled (default), esp32c3, esp32, native
.gitignore                     .pio/, include/config.h, reference checkouts (HomeSpan/ pyplejd/ hass-plejd/ homebridge-plejd/ plejd2mqtt/)
README.md                      setup for a new user (friend)
include/config.example.h       documented template
tools/fetch_plejd.py           cloud login → include/config.h
tools/test_fetch_plejd.py      unittest with fixture
tools/fixtures/site.json       trimmed getSiteById result
src/plejd/crypto.h/.cpp        auth response, keystream XOR
src/plejd/protocol.h/.cpp      command encode, LASTDATA/LIGHTLEVEL parse, brightness map
src/plejd/mesh.h/.cpp          NimBLE client task, connection state machine, command queue
src/plejd/backoff.h            pure reconnect-delay + queue logic (host-testable)
src/bridge/plejd_light.h       HomeSpan Service::LightBulb subclass
src/display/status_display.h/.cpp  OLED screen (compiled only with HAS_OLED)
src/main.cpp                   wiring
test/test_crypto/test_main.cpp
test/test_protocol/test_main.cpp
test/test_backoff/test_main.cpp
```

---

### Task 1: Project scaffold + config generator

**Files:**
- Create: `platformio.ini`, `.gitignore`, `include/config.example.h`, `tools/fetch_plejd.py`, `tools/test_fetch_plejd.py`, `tools/fixtures/site.json`

**Interfaces:**
- Produces `include/config.h` defining:
  ```cpp
  #define WIFI_SSID "..."
  #define WIFI_PASSWORD "..."
  #define HOMEKIT_SETUP_CODE "46637726"   // 8 digits, no dashes
  #define HAS_OLED 1                      // or 0
  static const uint8_t PLEJD_CRYPTO_KEY[16] = {0x..,...};
  struct PlejdOutputConfig { const char* name; uint8_t address; bool dimmable; };
  static const PlejdOutputConfig PLEJD_OUTPUTS[] = { {"Kök tak", 11, true}, ... };
  static const size_t PLEJD_OUTPUT_COUNT = N;
  ```
- Python: `build_outputs(details: dict) -> list[dict]` (keys `name`, `address`, `dimmable`), `render_config(cfg: dict) -> str`, `c_string(s: str) -> str`.

- [ ] **Step 1:** `git init`; write `.gitignore` (entries above) and `platformio.ini` with the four envs. `esp32c3-oled` and `esp32c3`: board `esp32-c3-devkitm-1`, `board_build.partitions = huge_app.csv`, `monitor_speed = 115200`, `build_flags = -DARDUINO_USB_CDC_ON_BOOT=1 -DCONFIG_BT_NIMBLE_ROLE_PERIPHERAL_DISABLED -DCONFIG_BT_NIMBLE_ROLE_BROADCASTER_DISABLED`, `lib_deps = homespan/HomeSpan@2.1.8, h2zero/NimBLE-Arduino@^2.1.0` (+ `olikraus/U8g2@^2.35` in `-oled`). `esp32`: board `esp32dev`, same deps minus U8g2. `native`: `platform = native`, `test_build_src = no`, `build_src_filter = +<plejd/crypto.cpp> +<plejd/protocol.cpp>`, `build_flags = -std=c++17 -Isrc -I/opt/homebrew/include -L/opt/homebrew/lib -lmbedcrypto`.
- [ ] **Step 2: Write failing tests** in `tools/test_fetch_plejd.py` (unittest, loads `fixtures/site.json`):
  - `test_build_outputs_light_and_relay`: fixture with one LIGHT device (traits 3, output address 11, title "Kök tak"), one RELAY (traits 1, address 12, "Uttag"), one COVERABLE (address 13) → result `[{"name":"Kök tak","address":11,"dimmable":True},{"name":"Uttag","address":12,"dimmable":False}]`.
  - `test_traits_fallback`: device with `outputType` null and traits `0x1|0x2` → dimmable light; traits `0x1` → relay.
  - `test_c_string_escaping`: `c_string('a"b\\c')` → `'"a\\"b\\\\c"'`; `c_string("Kök")` → `'"Kök"'` (UTF-8 kept as-is; source files are UTF-8); `c_string("a\nb")` → `'"a\\nb"'`.
  - `test_render_config_key_bytes`: cryptoKey `"00112233-4455-6677-8899-aabbccddeeff"` renders `{0x00,0x11,0x22,...,0xff}`; setup code `"466-37-726"` normalized to `"46637726"`; invalid codes (`"12345678"`, `"00000000"`, `"11111111"`, not 8 digits) raise `ValueError` (HomeKit disallows trivial codes: all-same digits, 12345678, 87654321).
- [ ] **Step 3:** Run `python3 -m unittest tools/test_fetch_plejd.py` → FAIL (import error).
- [ ] **Step 4: Implement `tools/fetch_plejd.py`.** HTTP via `urllib.request`, base `https://cloud.plejd.com`, header `X-Parse-Application-Id: zHtVqXt8k4yFyk2QGmgp48D9xZr2G94xWYnF4dak`, `Content-Type: application/json`.
  - `POST /parse/login` body `{"username","password"}` → `sessionToken` (code 101 → "Invalid username/password"); then header `X-Parse-Session-Token`.
  - `POST /parse/functions/getSiteList` → `result[].site.{siteId,title}`; prompt to choose if >1.
  - `POST /parse/functions/getSiteById?siteId=…` → `result[0]` = details.
  - `build_outputs`: mirror pyplejd `cloud.outputs` + `interface.outputDeviceClass`: for each `deviceId, outputs in details["outputAddress"]`, each `output, address`: find `outputSettings` with same `deviceId` and `output == int(output)`; find `devices` entry with `objectId == settings["deviceParseId"]`; skip if `plejdDevices[deviceId].isFellowshipFollower`; classify by `outputType` (`LIGHT` → dimmable iff traits & 0x2; `RELAY` → not dimmable) else traits (POWER 0x1 required, DIM 0x2 → dimmable); skip COVER 0x10 / CLIMATE 0x20. Name = device `title`; de-duplicate identical names by appending room title.
  - Interactive prompts (`getpass` for passwords) with CLI flags `--email --site --ssid --setup-code --oled/--no-oled` to skip prompts; generate a random valid setup code if none given. Write `include/config.h` (refuse to overwrite without `--force`) and print the setup code.
- [ ] **Step 5:** Run unittest → PASS. Write `include/config.example.h` (same shape, dummy values, comments).
- [ ] **Step 6:** Commit `chore: scaffold project and Plejd config generator`.

### Task 2: Plejd crypto

**Files:** Create `src/plejd/crypto.h`, `src/plejd/crypto.cpp`, `test/test_crypto/test_main.cpp`

**Interfaces — Produces:**
```cpp
namespace plejd {
void authResponse(const uint8_t key[16], const uint8_t challenge[16], uint8_t out[16]);
// addrLE: BLE MAC in little-endian byte order (as NimBLEAddress::getVal() returns,
// i.e. "AA:BB:CC:DD:EE:FF" -> {0xFF,0xEE,0xDD,0xCC,0xBB,0xAA}). In-place XOR.
void cryptPayload(const uint8_t key[16], const uint8_t addrLE[6], uint8_t* data, size_t len);
}
```

- [ ] **Step 1:** `brew install mbedtls` (dev machine only, for `native` tests).
- [ ] **Step 2: Failing tests** (vectors generated from pyplejd `crypto.py`):
  - `test_auth_response`: key `00112233445566778899aabbccddeeff`, challenge `000102…0f` → `0b31c067a9e97b426979227c7227ce7a`.
  - `test_crypt_payload`: same key, addr `AA:BB:CC:DD:EE:FF`, plaintext `0b0110009801ffff` → `2065f92018bf4811`.
  - `test_crypt_roundtrip_long`: 20-byte buffer encrypted twice equals original (keystream wraps at 16).
- [ ] **Step 3:** `pio test -e native -f test_crypto` → FAIL.
- [ ] **Step 4: Implement** with mbedTLS: auth = `sha256(key XOR challenge)` then `out[i] = h[i] ^ h[i+16]`; crypt = AES-128-ECB encrypt of `addrLE ‖ addrLE ‖ addrLE[0..3]`, XOR `data[i] ^= ks[i % 16]`.
- [ ] **Step 5:** Tests PASS. Commit `feat: Plejd crypto`.

### Task 3: Plejd protocol encode/parse

**Files:** Create `src/plejd/protocol.h`, `src/plejd/protocol.cpp`, `test/test_protocol/test_main.cpp`

**Interfaces — Produces:**
```cpp
namespace plejd {
constexpr uint16_t CMD_STATE = 0x0097, CMD_STATE_LEVEL = 0x0098, CMD_OUTPUT_STATE_LEVEL = 0x00C8;
struct OutputState { uint8_t address; bool on; bool hasLevel; uint8_t level; }; // level 0-255
size_t encodeSet(uint8_t address, bool on, int level /*-1 = none*/, uint8_t out[10]); // returns length
bool parseLastData(const uint8_t* plain, size_t len, OutputState& out);
size_t parseLightLevels(const uint8_t* raw, size_t len, OutputState out[2]); // 10-byte records
uint8_t homekitToPlejd(int percent);   // 0-100 -> 0-255
int plejdToHomekit(uint8_t level);     // 0-255 -> 0-100
}
```

- [ ] **Step 1: Failing tests:**
  - `test_encode_on_with_level`: `encodeSet(11,true,200)` → `0b 01 10 00 98 01 c8 c8` (len 8).
  - `test_encode_on_no_level`: `encodeSet(11,true,-1)` → `0b 01 10 00 97 01` (len 6).
  - `test_encode_off`: `encodeSet(11,false,-1)` → `0b 01 10 00 97 00`.
  - `test_parse_lastdata_state_level`: `0b 01 10 00 98 01 80 80` → addr 11, on, hasLevel, level 0x80; same with `00 c8` command.
  - `test_parse_lastdata_state_only`: `0c 01 10 00 97 00` → addr 12, off, !hasLevel.
  - `test_parse_lastdata_unknown`: command `0x0021` → returns false; length < 6 → false.
  - `test_parse_lightlevels`: 20 bytes: rec1 `0b 01 00 00 00 00 9a 00 00 00` (addr 11, on, level = bytes[5..6] LE /256 → 0x9a), rec2 `0c 00 …` → 2 states.
  - `test_brightness_mapping`: `homekitToPlejd(0)=0, (1)=3, (50)=128, (100)=255`; `plejdToHomekit(0)=0, (1)=1, (128)=50, (255)=100`.
- [ ] **Step 2:** `pio test -e native -f test_protocol` → FAIL.
- [ ] **Step 3: Implement.** Frame = `address, 0x01 (version), 0x10 (CMDT_DONT_RESPOND), cmd_hi, cmd_lo, payload…`. Level payload `[0x01, level, level]`. Parse: command = big-endian bytes 3–4, payload from byte 5; for 0x0098/0x00C8 level = payload[2] if present. Brightness: `round(p*255/100)`; reverse `round(l*100/255)` but at least 1 when `l > 0`.
- [ ] **Step 4:** PASS. Commit `feat: Plejd protocol encode/parse`.

### Task 4: Mesh client (NimBLE)

**Files:** Create `src/plejd/backoff.h`, `test/test_backoff/test_main.cpp`, `src/plejd/mesh.h`, `src/plejd/mesh.cpp`

**Interfaces — Produces:**
```cpp
namespace plejd {
enum class LinkState { Scanning, Connecting, Authenticating, Connected, AuthFailed };
// backoff.h (header-only, pure)
uint32_t nextDelayMs(uint8_t failures, bool authFailed); // 1000,2000,4000..cap 30000; authFailed -> 60000
class CommandQueue {           // fixed capacity 16, latest command per address wins
 public: bool push(uint8_t address, bool on, int level); bool pop(uint8_t& a, bool& on, int& level); size_t size() const;
};
// mesh.h
class Mesh {
 public:
  using StateCb = void(*)(const OutputState&);
  using LinkCb  = void(*)(LinkState);
  void begin(const uint8_t key[16], StateCb onState, LinkCb onLink); // starts FreeRTOS task (stack 6144, prio 1)
  void set(uint8_t address, bool on, int level);                     // thread-safe, non-blocking
  LinkState link() const;
};
}
```
Callbacks fire on the mesh task; consumers must not block in them.

- [ ] **Step 1: Failing tests** (`native`; `backoff.h` is header-only, so no `build_src_filter` change):
  - `test_backoff_sequence`: failures 0..6 → 1000,2000,4000,8000,16000,30000,30000.
  - `test_backoff_auth_failed`: `nextDelayMs(0,true)=60000`.
  - `test_queue_coalesces_per_address`: push(11,on,10), push(12,on,-1), push(11,off,-1) → size 2; pops yield 11 off (in original slot order), then 12.
  - `test_queue_full`: 16 distinct addresses accepted, 17th returns false.
- [ ] **Step 2:** FAIL → implement `backoff.h` → PASS.
- [ ] **Step 3: Implement `Mesh`** (no host tests; verified on device in Task 6). Task loop:
  1. **Scan** 5 s active scan filtered on service UUID; pick highest RSSI. None → backoff.
  2. **Connect**, then set conn params (min 24, max 40, latency 0, timeout 800).
  3. **Auth**: write `0x00` to AUTH (with response), read 16-byte challenge, write `authResponse`. Then **ping**: write random byte to PING, read; expect `(b+1)&0xFF`. Ping failure right after auth → `AuthFailed`.
  4. Subscribe LASTDATA (decrypt with `cryptPayload` using gateway `getAddress().getVal()`, `parseLastData` → `onState`) and LIGHTLEVEL (plain, `parseLightLevels` → `onState`). Write `0x01` to LIGHTLEVEL to poll all states.
  5. **Connected loop**: drain `CommandQueue` (encode → encrypt → write DATA with response); ping every 3 s; poll LIGHTLEVEL every 60 s; any write/ping failure or disconnect callback → disconnect, `failures++`, back to Scan after `nextDelayMs`. Reset `failures` on successful auth.
  `set()` pushes into the queue under a `portMUX`/mutex; when the queue is full it logs a warning and returns false (the command is dropped).
- [ ] **Step 4:** `pio run -e esp32c3` compiles (main.cpp temporarily just calls `Mesh::begin` and logs states). Commit `feat: NimBLE Plejd mesh client`.

### Task 5: HomeKit bridge + main

**Files:** Create `src/bridge/plejd_light.h`, `src/main.cpp`

**Interfaces:**
- Consumes `config.h` (Task 1), `plejd::Mesh` (Task 4), `plejd::homekitToPlejd/plejdToHomekit` (Task 3).
- Produces: `struct PlejdLight : Service::LightBulb { PlejdLight(const PlejdOutputConfig&); boolean update() override; void loop() override; void applyFromMesh(const plejd::OutputState&); uint8_t address; }` and `const char* statusLine()`-style accessors used by Task 6: `bool homekitPaired()` (via `homeSpan.controllerListBegin() != controllerListEnd()`), `plejd::LinkState`, `bool wifiUp()`.

- [ ] **Step 1:** `main.cpp setup()`: `homeSpan.setPairingCode(HOMEKIT_SETUP_CODE).setWifiCredentials(WIFI_SSID, WIFI_PASSWORD).setLogLevel(1).begin(Category::Bridges, "Plejd Bridge")`; bridge accessory (`AccessoryInformation` + `Identify`); then per `PLEJD_OUTPUTS` entry a `SpanAccessory` with `AccessoryInformation` (Name = output name) and `new PlejdLight(cfg)`. `mesh.begin(PLEJD_CRYPTO_KEY, onState, onLink)`; `homeSpan.autoPoll()` at end of `setup()`.
- [ ] **Step 2:** `PlejdLight::update()`: read `power->getNewVal()` and (if dimmable) `level->getNewVal()`; call `mesh.set(address, on, dimmable ? homekitToPlejd(pct) : -1)`; return true. HomeKit brightness 0 with power on → send on with level `homekitToPlejd(1)`.
- [ ] **Step 3:** Mesh → HomeKit: `onState` (mesh task) writes into a per-output pending slot guarded by a spinlock; `PlejdLight::loop()` (HomeSpan thread) applies it with `setVal()` only when the value differs. Never call `setVal` from the mesh task.
- [ ] **Step 4:** Log `ESP.getFreeHeap()` and `ESP.getMinFreeHeap()` every 30 s at log level 1. Build `pio run -e esp32c3`; RAM report < 90 % static.
- [ ] **Step 5: On-device check** (owner's board): `pio run -e esp32c3 -t upload && pio device monitor`. Expect: Wi-Fi up, `Connected` link state, states logged for every output; free heap after everything is up ≥ 40 KB. Pair in Home app with setup code; toggle and dim a light from Home → physical light follows; toggle from a Plejd wall switch → Home app updates within ~2 s. Power-cycle the Plejd gateway node → reconnect logged, control resumes.
- [ ] **Step 6:** Commit `feat: HomeKit bridge for Plejd lights`.

### Task 6: OLED status display

**Files:** Create `src/display/status_display.h`, `src/display/status_display.cpp`; modify `src/main.cpp`

**Interfaces — Produces:** `namespace display { void begin(); void showEvent(const char* name, bool on, int pct); void tick(); }` — all no-ops when `HAS_OLED == 0` (whole .cpp wrapped in `#if HAS_OLED`).

- [ ] **Step 1:** U8g2 `U8G2_SSD1306_72X40_ER_F_HW_I2C(U8G2_R0, U8X8_PIN_NONE, /*clock=*/6, /*data=*/5)`; font `u8g2_font_6x10_tf` (UTF-8 via `drawUTF8`).
- [ ] **Step 2:** Screens (redraw max every 500 ms in `tick()`, called from `loop()` — `autoPoll` leaves `loop()` free):
  - Not paired: line1 `HomeKit`, line2 setup code as `4663-7726`, line3 Wi-Fi/BLE short status.
  - Paired: line1 `WiFi ok`/`WiFi ..`, line2 `Plejd ok`/`scan`/`Bad key`, line3 last event for 5 s (`showEvent`, truncated to 12 chars) else `N lights`.
- [ ] **Step 3:** Build both `esp32c3-oled` and `esp32c3` (`HAS_OLED 0`) clean. Flash `esp32c3-oled` to owner's board; verify each screen by unpairing (HomeSpan `U` command in serial monitor) and pairing again.
- [ ] **Step 4:** Commit `feat: optional OLED status display`.

### Task 7: README for a new user

**Files:** Create `README.md`

- [ ] **Step 1:** Sections: what it is; supported boards (ESP32-C3 SuperMini ± OLED, any ESP32 with BLE via `esp32` env); prerequisites (PlatformIO); setup (`python3 tools/fetch_plejd.py`, choose env, `pio run -e <env> -t upload`, pair with code); placement (within a few metres of a Plejd device); troubleshooting (serial monitor, `Bad key` → re-run script, reset pairing with HomeSpan `U` / `E` serial commands); what's not supported (scenes, buttons, sensors, covers, thermostats). Note that `include/config.h` contains secrets and is gitignored.
- [ ] **Step 2:** Follow the README from a clean clone (`git clone . /tmp/x && cd /tmp/x`) up to a successful `pio run -e esp32c3` using `config.example.h` copied to `config.h`. Commit `docs: README`.
