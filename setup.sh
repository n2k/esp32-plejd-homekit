#!/usr/bin/env bash
# One-command setup for the Plejd -> HomeKit ESP32 bridge (macOS).
# Run from the repo root:  ./setup.sh   (safe to re-run)
set -euo pipefail

cd "$(dirname "$0")"

CONFIG="include/config.h"

step() { printf '\n==> %s\n' "$*"; }
info() { printf '    %s\n' "$*"; }
die()  { printf '\nERROR: %s\n' "$*" >&2; exit 1; }

# ask_yn "question" default(Y|N)  -> returns 0 for yes, 1 for no
ask_yn() {
  local prompt="$1" def="$2" hint reply
  if [ "$def" = "Y" ]; then hint="[Y/n]"; else hint="[y/N]"; fi
  printf '%s %s ' "$prompt" "$hint"
  read -r reply || reply=""
  [ -z "$reply" ] && reply="$def"
  case "$reply" in [Yy]*) return 0 ;; *) return 1 ;; esac
}

# --- Step 1: tools -----------------------------------------------------------
ensure_tools() {
  step "1/5 Checking tools"
  if command -v pio >/dev/null 2>&1; then
    info "PlatformIO found."
    return 0
  fi
  if ! command -v brew >/dev/null 2>&1; then
    cat >&2 <<'MSG'

Homebrew is not installed, and it is needed to install PlatformIO.
Install it by pasting this line into Terminal (it asks for your Mac password):

  /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"

(More info: https://brew.sh). When it finishes, run ./setup.sh again.
MSG
    exit 1
  fi
  info "Installing PlatformIO with Homebrew (a few minutes)..."
  brew install platformio
  command -v pio >/dev/null 2>&1 || die "PlatformIO installed but 'pio' is not on PATH. Open a new Terminal window and run ./setup.sh again."
}

# --- Step 2: config ----------------------------------------------------------
ensure_config() {
  step "2/5 Configuration ($CONFIG)"
  if [ ! -f "$CONFIG" ]; then
    info "No config yet. You will be asked for your Plejd login and Wi-Fi details."
    python3 tools/fetch_plejd.py
  elif ask_yn "    $CONFIG already exists. Use existing config?" Y; then
    info "Keeping existing config."
  else
    python3 tools/fetch_plejd.py --force
  fi
  [ -f "$CONFIG" ] || die "$CONFIG was not created."
}

# Only ever reads these two values from config.h (it contains secrets).
config_has_oled() { sed -n 's/^#define HAS_OLED[[:space:]]*\([01]\).*/\1/p' "$CONFIG" | head -n1; }
config_setup_code() { sed -n 's/^#define HOMEKIT_SETUP_CODE[[:space:]]*"\([0-9]*\)".*/\1/p' "$CONFIG" | head -n1; }

# --- Step 3: board -----------------------------------------------------------
# Prints "port<TAB>description" lines for real USB serial devices.
list_ports() {
  pio device list --serial --json-output 2>/dev/null | python3 -c '
import json, sys
try:
    data = json.load(sys.stdin)
except Exception:
    sys.exit(0)
for d in data:
    hwid = d.get("hwid") or "n/a"
    if hwid == "n/a":
        continue  # Bluetooth / debug pseudo-ports have no USB id
    print("%s\t%s" % (d.get("port", ""), d.get("description") or ""))
'
}

PORT=""
choose_port() {
  local lines line i choice
  local ports=() descs=()
  lines="$(list_ports || true)"
  while IFS= read -r line; do
    [ -z "$line" ] && continue
    ports+=("${line%%$'\t'*}")
    descs+=("${line#*$'\t'}")
  done <<EOF2
$lines
EOF2

  if [ "${#ports[@]}" -eq 0 ]; then
    cat >&2 <<'MSG'

No board found. Please:
  - plug the ESP32 into a USB port,
  - use a USB data cable (some cables only charge),
  - then run ./setup.sh again.
MSG
    exit 1
  fi

  if [ "${#ports[@]}" -eq 1 ]; then
    PORT="${ports[0]}"
    info "Found board on $PORT"
    return 0
  fi

  info "Several USB devices found:"
  i=0
  while [ "$i" -lt "${#ports[@]}" ]; do
    printf '      %d) %s  (%s)\n' "$((i + 1))" "${ports[$i]}" "${descs[$i]}"
    i=$((i + 1))
  done
  while :; do
    printf '    Which one is your board? [1-%d] ' "${#ports[@]}"
    read -r choice || die "No input."
    case "$choice" in
      ''|*[!0-9]*) ;;
      *) if [ "$choice" -ge 1 ] && [ "$choice" -le "${#ports[@]}" ]; then
           PORT="${ports[$((choice - 1))]}"
           return 0
         fi ;;
    esac
    info "Please enter a number between 1 and ${#ports[@]}."
  done
}

# Prints the chip name (e.g. ESP32-C3, ESP32) or nothing if it can't be read.
# Uses the esptool bundled with PlatformIO (installed on demand by 'pio pkg exec').
detect_chip() {
  local port="$1" out
  out="$(pio pkg exec -p tool-esptoolpy -- esptool.py --port "$port" chip_id 2>&1)" || true
  # esptool prints "Chip type: ESP32-C3 (...)" (v5) or "Chip is ESP32-C3 (...)" (v4).
  printf '%s\n' "$out" | sed -nE 's/^.*Chip (type:|is)[[:space:]]*(ESP32[A-Za-z0-9-]*).*$/\2/p' | head -n1
}

ENV_NAME=""
select_env() {
  local chip="$1" oled
  case "$chip" in
    ESP32-C3)
      oled="$(config_has_oled)"
      if [ "$oled" = "1" ]; then
        ENV_NAME="esp32c3-oled"
      else
        ENV_NAME="esp32c3"
      fi ;;
    ESP32|ESP32-D*|ESP32-PICO*)
      ENV_NAME="esp32" ;;
    *)
      die "Unsupported chip '$chip'. This project supports ESP32-C3 and classic ESP32 boards." ;;
  esac
}

detect_board() {
  local chip
  step "3/5 Finding your board"
  choose_port
  info "Identifying chip (this takes a few seconds)..."
  chip="$(detect_chip "$PORT")"
  if [ -z "$chip" ]; then
    cat >&2 <<MSG

Could not talk to the board on $PORT.
Try: hold the BOOT button while plugging the USB cable in, then run ./setup.sh again.
MSG
    exit 1
  fi
  select_env "$chip"
  info "Chip: $chip  ->  build target: $ENV_NAME"
}

# --- Step 4: flash -----------------------------------------------------------
flash() {
  step "4/5 Building and flashing (first build downloads toolchains; can take 5-10 minutes)"
  if ! pio run -e "$ENV_NAME" -t upload --upload-port "$PORT"; then
    cat >&2 <<'MSG'

Flashing failed. Try this:
  1. Unplug the board.
  2. Hold the BOOT button, plug it back in, then release BOOT.
  3. Run ./setup.sh again (your config is kept).
Also make sure no other program (a serial monitor) is using the board.
MSG
    exit 1
  fi
}

# --- Step 5: finish ----------------------------------------------------------
finish() {
  local code
  step "5/5 Done"
  code="$(config_setup_code)"
  if [ "${#code}" -eq 8 ]; then
    info "HomeKit setup code:  ${code:0:4}-${code:4:4}"
  else
    info "HomeKit setup code: see HOMEKIT_SETUP_CODE in $CONFIG"
  fi
  info "In the Home app: Add Accessory -> More options -> pick the bridge -> enter the code."
  echo
  if ask_yn "Open the serial monitor to watch it start? (Ctrl+C to quit)" N; then
    pio device monitor --port "$PORT" --baud 115200
  fi
}

main() {
  ensure_tools
  ensure_config
  detect_board
  flash
  finish
}

# Allow sourcing for tests: SETUP_SH_SOURCE_ONLY=1 . ./setup.sh
if [ "${SETUP_SH_SOURCE_ONLY:-0}" != "1" ]; then
  main "$@"
fi
