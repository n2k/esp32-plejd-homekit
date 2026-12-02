# Plejd → HomeKit bridge (ESP32)

Firmware that turns a small ESP32 board into a HomeKit bridge for **Plejd** lights.
Your Plejd dimmers and relays show up in Apple's **Home** app, with no Homebridge,
Home Assistant or always-on computer needed.

- The ESP32 talks to your Plejd lights over **Bluetooth**, and to your iPhone/HomePod over **Wi-Fi** (HomeKit).
- Everything runs locally. The Plejd cloud is only contacted **once, from your computer**, to fetch your site's
  encryption key and list of lights.

Supported in this version: Plejd **dimmers** (on/off + brightness) and **relays** (on/off).
Not supported yet: scenes, wall buttons as triggers, motion sensors, covers, thermostats.

---

## Quick start (Mac)

On a Mac, one command does steps 1-5 below (install tools, create your config, detect the board, build and flash):

```bash
./setup.sh
```

It asks for your Plejd login and Wi-Fi details, finds the board on USB by itself, and prints your HomeKit
setup code at the end. It is safe to run again. On Windows/Linux, or if you want to know what it does,
follow the manual steps below.

---

## What you need

- An ESP32 board with Bluetooth LE, for example:
  - **ESP32-C3 SuperMini** (with or without the tiny 0.42" OLED screen), or
  - any classic **ESP32** dev board (ESP32-WROOM / "ESP32 DevKit").
- A USB **data** cable (some cables only charge — if the computer doesn't see the board, try another cable).
- A Mac, Windows or Linux computer (only needed for setup).
- Your **Plejd app login** (email + password).
- Your **Wi-Fi** name and password (2.4 GHz — ESP32 can't use 5 GHz).

---

## 1. Install the tools (one time)

You need **Python 3** and **PlatformIO Core** (the command-line build tool, called `pio`).

### macOS

1. Open **Terminal**.
2. If you don't have Homebrew, install it from <https://brew.sh> (copy the command on that page into Terminal).
3. Install PlatformIO:

   ```bash
   brew install platformio
   ```

4. Check that it works:

   ```bash
   pio --version
   python3 --version
   ```

### Windows

1. Install **Python 3** from <https://www.python.org/downloads/>. In the installer, tick **"Add python.exe to PATH"**.
2. Open **PowerShell** and install PlatformIO:

   ```bash
   python -m pip install --user platformio
   ```

3. Close and reopen PowerShell, then check: `pio --version`.
   If `pio` isn't found, use `python -m platformio` instead of `pio` in every command below.

### Linux

```bash
python3 -m pip install --user platformio
```

(Then make sure `~/.local/bin` is on your `PATH`.) On Linux you may also need PlatformIO's udev rules so you
can access the USB port: see <https://docs.platformio.org/en/latest/core/installation/udev-rules.html>.

> Prefer a GUI? Install **VS Code** and the **PlatformIO IDE** extension instead; it includes the same `pio`
> tool in its built-in terminal. The commands below are the same.

---

## 2. Get the project

Unzip the project folder you were given (or `git clone` it), then open a terminal **in that folder**:

```bash
cd path/to/esp32-plejd-homekit
```

All commands below are run from this folder.

---

## 3. Create your personal config (one time)

This step logs in to Plejd once and writes `include/config.h` with **your** encryption key, your lights,
your Wi-Fi details and your HomeKit setup code.

```bash
python3 tools/fetch_plejd.py
```

(On Windows: `python tools\fetch_plejd.py`.)

It asks for:

| Question | What to answer |
|---|---|
| Plejd email / password | Your Plejd app login (the password isn't shown while typing — that's normal) |
| Site | Only asked if your account has more than one Plejd home |
| Wi-Fi SSID / password | Your 2.4 GHz Wi-Fi network |
| Has OLED display? | `y` only if your board has the little screen |

A random HomeKit setup code is generated for you (or choose your own with `--setup-code 12344321`).

At the end it prints your **HomeKit setup code** — write it down, you need it in step 6.

> `include/config.h` contains your Wi-Fi password and your Plejd key. **Don't share or upload it.**
> It's already excluded from git.
>
> To change something later, run the script again with `--force` to overwrite the file.

---

## 4. Pick your board

| Your board | Use this environment (`-e`) |
|---|---|
| ESP32-C3 SuperMini **with** 0.42" OLED | `esp32c3-oled` |
| ESP32-C3 SuperMini / other ESP32-C3 **without** screen | `esp32c3` |
| Classic ESP32 dev board (WROOM, "ESP32 DevKit") | `esp32` |

---

## 5. Build and flash

Plug in the board with USB, then (replace `esp32c3` with your environment from step 4):

```bash
pio run -e esp32c3 -t upload
```

- The **first build takes a while** (5–10 minutes) because PlatformIO downloads the ESP32 toolchain and
  libraries (several hundred MB). Later builds take under a minute.
- PlatformIO finds the board's USB port automatically. If you have several, add `--upload-port <port>`
  (find ports with `pio device list`).

**If the upload fails** ("No serial data received", "Failed to connect"):

- ESP32-C3: unplug the board, **hold the BOOT button**, plug it back in, release BOOT, and run the command again.
- Classic ESP32: hold **BOOT** while the upload says "Connecting...".
- Classic ESP32 on Windows/macOS may need a USB driver for its USB chip: **CP210x**
  (<https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers>) or **CH340**
  (search "CH340 driver" + your OS). ESP32-C3 boards need no driver.

### Watch it start (optional, recommended the first time)

```bash
pio device monitor
```

You should see, within ~30 seconds:

```
WiFi Connected!
...
[mesh] best node xx:xx:xx:xx:xx:xx rssi -60
Plejd link: Connected
```

Press `Ctrl+C` to exit the monitor.

---

## 6. Add it to the Home app

1. On your iPhone, open **Home** → **+** → **Add Accessory**.
2. Tap **More options…** — "Plejd Bridge" should appear. Tap it.
3. Enter the **8-digit setup code** from step 3 (also shown on the OLED screen, if you have one).
4. iOS warns that it's an **uncertified accessory** — tap **Add Anyway**.
5. Assign rooms to your lights. Done!

Your iPhone must be on the same Wi-Fi as the bridge, and you need a **home hub** (HomePod or Apple TV) for
control when you're away from home and for automations.

---

## Where to put the board

The bridge talks to Plejd over Bluetooth, so it must be **close to at least one Plejd device**: a few
metres, ideally with no thick walls in between. Plejd devices relay commands to each other, so one nearby
device is enough to reach all your lights. Small boards like the C3 SuperMini have a weak antenna — if the
log shows `rssi` worse than about -85, move the board closer.

Power it from any USB phone charger once it's set up.

---

## Troubleshooting

Open the serial monitor (`pio device monitor`) to see what's happening.

| You see | Meaning / fix |
|---|---|
| `no Plejd node found` | No Plejd device in Bluetooth range. Move the board closer. |
| `connect failed` repeating | Weak signal or a busy Plejd device. Move closer; it retries automatically. |
| `Bad key` (screen) / `link: auth failed` (log) | Wrong Plejd key — re-run `python3 tools/fetch_plejd.py --force`, then build and flash again. |
| Wi-Fi never connects | Check SSID/password (re-run the script with `--force`); network must be 2.4 GHz. |
| Lights missing in Home | Only dimmers and relays are supported. After adding lights in the Plejd app, re-run the script with `--force`, flash again, then remove and re-add the bridge in Home. |
| Want to pair again from scratch | In the serial monitor, type `U` + Enter (forgets HomeKit pairing). `E` + Enter erases all stored settings. |

---

## For developers

- Host unit tests: `pio test -e native` (needs Homebrew `mbedtls@3` on macOS: `brew install mbedtls@3`).
- Config generator tests: `python3 -m unittest tools/test_fetch_plejd.py`.
- Design and plan: `docs/superpowers/`.
