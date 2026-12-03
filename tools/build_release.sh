#!/usr/bin/env bash
# Build a release image and publish it to GitHub.
#   tools/build_release.sh <version> [--dry-run]
# --dry-run: build + merge into dist/, print the gh command, skip dirty/tag checks, publish nothing.
set -euo pipefail

VERSION=""
DRY=0
for a in "$@"; do
  case "$a" in
    --dry-run) DRY=1 ;;
    -*) echo "unknown option: $a" >&2; exit 2 ;;
    *) VERSION="$a" ;;
  esac
done
if [ -z "$VERSION" ]; then
  echo "usage: $0 <version> [--dry-run]   (e.g. 0.1.0)" >&2
  exit 2
fi

case "$VERSION" in
  [0-9]*) ;;
  *) echo "version must start with a digit (no leading v): $VERSION" >&2; exit 2 ;;
esac
case "$VERSION" in
  *[!0-9A-Za-z.+-]*) echo "version may only contain 0-9 A-Z a-z . + - : $VERSION" >&2; exit 2 ;;
esac
REPO=n2k/esp32-plejd-homekit

cd "$(dirname "$0")/.."
ENV=esp32c3
TAG="v$VERSION"

if [ "$DRY" -eq 0 ]; then
  if [ -n "$(git status --porcelain)" ]; then
    echo "working tree is not clean; commit or stash first" >&2
    exit 1
  fi
  if git rev-parse -q --verify "refs/tags/$TAG" >/dev/null; then
    echo "tag $TAG already exists" >&2
    exit 1
  fi
  gh auth status >/dev/null 2>&1 || { echo "gh is not logged in (run: gh auth login)" >&2; exit 1; }
  git fetch -q
  if [ -z "$(git branch -r --contains HEAD)" ]; then
    echo "HEAD is not on the remote; push first so the tag matches the build" >&2
    exit 1
  fi
fi

# Clean first so no stale objects/flags leak into the release image.
pio run -e "$ENV" -t clean

# FW_VERSION is #ifndef-guarded in src/settings/settings_server.cpp (default "dev").
PLATFORMIO_BUILD_FLAGS="-DFW_VERSION=\\\"$VERSION\\\"" pio run -e "$ENV"

BUILD=".pio/build/$ENV"
PKGS="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages"
BOOT_APP0="$PKGS/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
[ -f "$BOOT_APP0" ] || { echo "boot_app0.bin not found at $BOOT_APP0" >&2; exit 1; }

mkdir -p dist
OUT="dist/esp32-plejd-homekit-esp32c3-$VERSION.bin"
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32c3 merge_bin -o "$OUT" \
  --flash_mode dio --flash_size 4MB \
  0x0 "$BUILD/bootloader.bin" \
  0x8000 "$BUILD/partitions.bin" \
  0xe000 "$BOOT_APP0" \
  0x10000 "$BUILD/firmware.bin"
ls -l "$OUT"

NOTES="Plejd to HomeKit bridge for ESP32-C3 SuperMini. Flash $OUT at offset 0 with https://web.esphome.io (Chrome/Edge). See the README."
if [ "$DRY" -eq 1 ]; then
  echo "[dry-run] would run:"
  printf '  gh release create %q %q --repo n2k/esp32-plejd-homekit --target <HEAD> --title %q --notes %q\n' "$TAG" "$OUT" "Plejd HomeKit bridge $TAG" "$NOTES"
  exit 0
fi
gh release create "$TAG" "$OUT" --repo "$REPO" --target "$(git rev-parse HEAD)" --title "Plejd HomeKit bridge $TAG" --notes "$NOTES"
