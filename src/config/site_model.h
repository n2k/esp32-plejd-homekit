#pragma once
// Plain data model for a configured Plejd site (pure, no Arduino deps).
#include <cstddef>
#include <cstdint>

namespace cfg {

constexpr size_t kMaxOutputs = 64;
constexpr size_t kNameMax = 32;

struct OutputInfo {
  uint8_t address;
  bool dimmable;
  char name[kNameMax + 1];
};

struct SiteInfo {
  uint8_t key[16];
  OutputInfo outputs[kMaxOutputs];
  uint8_t count;
};

enum class ParseError { None, BadJson, NoKey, NoOutputs };

}  // namespace cfg
