#include "plejd/protocol.h"

namespace plejd {

size_t encodeSet(uint8_t address, bool on, int level, uint8_t out[10]) {
  out[0] = address;
  out[1] = 0x01;
  out[2] = 0x10;
  out[3] = 0x00;
  if (level >= 0) {
    if (level > 255) level = 255;
    out[4] = 0x98;
    out[5] = on ? 0x01 : 0x00;
    out[6] = static_cast<uint8_t>(level);
    out[7] = static_cast<uint8_t>(level);
    return 8;
  }
  out[4] = 0x97;
  out[5] = on ? 0x01 : 0x00;
  return 6;
}

bool parseLastData(const uint8_t* plain, size_t len, OutputState& out) {
  if (!plain || len < 6) return false;
  uint16_t cmd = static_cast<uint16_t>((plain[3] << 8) | plain[4]);
  if (cmd != CMD_STATE && cmd != CMD_STATE_LEVEL && cmd != CMD_OUTPUT_STATE_LEVEL)
    return false;
  out.address = plain[0];
  out.on = plain[5] != 0;
  out.hasLevel = false;
  out.level = 0;
  if (cmd != CMD_STATE && len >= 8) {
    out.hasLevel = true;
    out.level = plain[7];
  }
  return true;
}

size_t parseLightLevels(const uint8_t* raw, size_t len, OutputState out[2]) {
  size_t n = 0;
  for (size_t off = 0; off + 10 <= len && n < 2; off += 10, n++) {
    const uint8_t* r = raw + off;
    out[n].address = r[0];
    out[n].on = r[1] != 0;
    out[n].hasLevel = true;
    // dim = LE16 of bytes 5..6, divided by 256 -> high byte
    out[n].level = r[6];
  }
  return n;
}

uint8_t homekitToPlejd(int percent) {
  if (percent <= 0) return 0;
  if (percent >= 100) return 255;
  return static_cast<uint8_t>((percent * 255 + 50) / 100);
}

int plejdToHomekit(uint8_t level) {
  if (level == 0) return 0;
  int p = (level * 100 + 127) / 255;
  return p < 1 ? 1 : p;
}

}  // namespace plejd
