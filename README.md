# Plejd → HomeKit bridge (ESP32-C3)

A small ESP32-C3 board that makes your **Plejd** lights show up in Apple's **Home** app. No Homebridge,
Home Assistant or always-on computer needed. You flash it once from your browser, then set it up from your
phone.

- The board talks to your Plejd lights over **Bluetooth** and to your iPhone/HomePod over **Wi-Fi** (HomeKit).
- Everything runs locally. The Plejd cloud is contacted only once, during setup, to fetch your lights.
  **At setup your Plejd password only lives in the board's memory (RAM) and is never saved.** During a later
  **Refresh** it is stored briefly on the board until the restart a minute later, then deleted.

Supported: Plejd **dimmers** (on/off + brightness) and **relays** (on/off).
Not supported yet: scenes, wall buttons as triggers, motion sensors, covers, thermostats.

---

## What you need

- An **ESP32-C3 SuperMini** board (a tiny screen on it is optional; most boards have none).
- A USB **data** cable (some cables only charge. If your computer doesn't see the board, try another cable).
- A computer with **Chrome** or **Edge** (Safari and Firefox don't work for flashing).
- Your **Plejd app login** (email + password).
- Your **Wi-Fi** name and password. It must be **2.4 GHz**; the board can't use 5 GHz.
- An iPhone, and a HomePod or Apple TV as home hub if you want control away from home and automations.

---

## 1. Download the firmware

Go to the project's **Releases** page on GitHub and download the latest file named
`esp32-plejd-homekit-esp32c3-<version>.bin`. The repository is private, so you need to be logged in to
GitHub with an account that has access.

## 2. Flash the board (from the browser)

1. Plug the board into your computer with the USB cable.
2. Open <https://web.esphome.io> in Chrome or Edge.
3. Click **Connect** and pick the board's port in the list (it usually mentions "USB JTAG" or "ESP32-C3").
4. Click **Install**, choose the `.bin` file you downloaded, and confirm. Wait until it says it's done
   (about a minute). Don't unplug before that.

**If the board doesn't show up in the port list or the install fails:** unplug the board and plug it back in (without holding BOOT). If it is still stuck, unplug the board, **hold the BOOT
button**, plug it back in, release BOOT, and try again. Also try another USB cable or port.

## 3. Set it up from your phone

1. Power the board (it's already plugged in). After a few seconds it opens a Wi-Fi network called
   **`Plejd-Bridge-XXXX`** (the XXXX differs per board). It's an open network with no password.
2. On your phone, join that Wi-Fi network. A setup page opens by itself. If it doesn't, open any web
   address (for example `http://192.168.4.1`) in the browser.
3. On the page: pick your **home Wi-Fi** and type its password, then type your **Plejd email and password**
   and press **Connect**. If your Plejd account has more than one home, choose the right one.
4. The bridge fetches your lights and shows how many it found, plus your **HomeKit code (8 digits)**.
   **Write this code down.** It's also the login for the settings page later. Boards without a screen
   only show it here.
5. Press **Save and restart**. The board restarts and joins your Wi-Fi.

## 4. Add it to the Home app

1. On your iPhone (on the same Wi-Fi as the bridge), open **Home** → **+** → **Add Accessory**.
2. Tap **More options…**. "Plejd Bridge" should appear. Tap it.
3. Enter the 8-digit code from step 3.
4. iOS warns that it's an **uncertified accessory**. Tap **Add Anyway**.
5. Give your lights rooms and names. Done!

## 5. Where to put the board

The bridge talks to Plejd over Bluetooth, so it must be **close to at least one Plejd device**: a few
metres, ideally without thick walls in between. Plejd devices relay commands to each other, so one nearby
device is enough to reach all your lights. The C3 SuperMini has a small antenna, so closer is better.

Power it from any USB phone charger.

---

## Settings page

Open **`http://plejd-bridge-XXXX.local:8080`** (same XXXX as the setup network) from a phone or computer on
your home Wi-Fi, and log in with your **HomeKit code**. If `.local` doesn't work on your device, use the
board's IP address from your router with `:8080`. There you can:

- see the firmware version, Wi-Fi and Plejd connection status, and your lights;
- **Refresh lights from Plejd** after adding or renaming lights in the Plejd app (asks for your Plejd
  email and password again). The password goes from your browser to the bridge over your home network
  unencrypted, and the bridge deletes it on its next restart (about a minute). The page then restarts the
  bridge to fetch the lights, so reload it after a minute;
- **Change Wi-Fi** if you get a new router or password. The HomeKit pairing is kept. The board waits 10 minutes for you to finish and then goes back to the old Wi-Fi;
- **Factory reset**, which erases everything, including the HomeKit pairing.

**Good to know**

- The settings page is plain HTTP on your home network (not encrypted). Anyone on your Wi-Fi who knows the
  HomeKit code can log in, so don't give that code to people you don't trust.
- Known limitation: a device on your home network can make the bridge restart. It recovers by itself.
- If the board can't reach your Wi-Fi for 5 minutes (for example you changed the router), it opens the
  `Plejd-Bridge-XXXX` setup network again so you can enter the new Wi-Fi, and it keeps trying the old
  one meanwhile. Your lights and HomeKit pairing are kept.
- After 5 wrong codes the login locks for 60 seconds.
- **Factory reset without the settings page:** hold the **BOOT** button on the board for **5 seconds**.
  The board erases its settings and starts the setup from step 3. Remove the old "Plejd Bridge" in the Home
  app and add it again.

---

## Troubleshooting

| You see | Meaning / fix |
|---|---|
| Board not listed on web.esphome.io | Try another cable (it must carry data). Hold BOOT while plugging in, then Connect again. |
| No `Plejd-Bridge-XXXX` Wi-Fi network | Wait 10-20 seconds after power-up. If it still doesn't appear, hold BOOT 5 s to reset it. |
| Setup page says it can't join your Wi-Fi | Check the Wi-Fi password and that the network is 2.4 GHz. |
| Setup page says Plejd login failed | Check email and password (the same as in the Plejd app). |
| "Plejd Bridge" not found in Home | Phone must be on the same Wi-Fi as the bridge. If it was added before, remove it in Home, then do a factory reset (hold BOOT 5 s) and set up again. |
| Lights don't respond | Move the board closer to a Plejd device. It reconnects by itself. The settings page shows the Plejd link status. |
| Lights missing in Home | Only dimmers and relays are supported. After changing lights in the Plejd app, use **Refresh lights** on the settings page. |
| Bridge joined a Wi-Fi that works but isn't the one your iPhone/home hub uses (e.g. a guest network) | Hold BOOT 5 s to reset, set it up again on the right Wi-Fi, then re-add it in Home. |
| Forgot the HomeKit code | Hold BOOT 5 s to reset and set up again (a new code is created). |
| Optional screen shows "Setup" | The bridge is waiting for setup: join the `Plejd-Bridge-XXXX` network shown on it. |

---

## For developers

- Build: `pio run -e esp32c3`. Host unit tests: `pio test -e native` (on macOS: `brew install mbedtls@3`).
- Release (needs `gh` and a clean tree): `tools/build_release.sh <version>` builds, merges the flashable
  `.bin` into `dist/`, and creates a GitHub release. Use `--dry-run` to skip the release step.
