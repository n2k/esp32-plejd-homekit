#pragma once
#include <cstddef>
#include <cstdint>

namespace plejd {

constexpr uint16_t CMD_STATE = 0x0097;
constexpr uint16_t CMD_STATE_LEVEL = 0x0098;
constexpr uint16_t CMD_OUTPUT_STATE_LEVEL = 0x00C8;

struct OutputState {
  uint8_t address;
  bool on;
  bool hasLevel;
  uint8_t level;  // 0-255
};

// Builds a plaintext light command frame. level < 0 means "no level".
// Returns frame length (6 or 8).
size_t encodeSet(uint8_t address, bool on, int level, uint8_t out[10]);

// Parses a decrypted LastData frame. Returns false if too short or unknown command.
bool parseLastData(const uint8_t* plain, size_t len, OutputState& out);

// Parses 10-byte LIGHTLEVEL records; at most 2. Returns number of records parsed.
size_t parseLightLevels(const uint8_t* raw, size_t len, OutputState out[2]);

uint8_t homekitToPlejd(int percent);  // 0-100 -> 0-255
int plejdToHomekit(uint8_t level);    // 0-255 -> 0-100

}  // namespace plejd
