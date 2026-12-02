#pragma once
#include <cstdint>

namespace cfg {

// 8 ASCII digits, not all the same, not 12345678 / 87654321.
bool validSetupCode(const char* code8);
// Draws codes from rng() until one is valid. `out` receives 8 digits + NUL.
void generateSetupCode(uint32_t (*rng)(), char out[9]);

}  // namespace cfg
