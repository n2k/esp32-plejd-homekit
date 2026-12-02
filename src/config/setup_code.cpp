#include "config/setup_code.h"

#include <cstdio>
#include <cstring>

namespace cfg {

bool validSetupCode(const char* code) {
  if (!code || strlen(code) != 8) return false;
  bool allSame = true;
  for (int i = 0; i < 8; i++) {
    if (code[i] < '0' || code[i] > '9') return false;
    if (code[i] != code[0]) allSame = false;
  }
  if (allSame) return false;
  if (!strcmp(code, "12345678") || !strcmp(code, "87654321")) return false;
  return true;
}

void generateSetupCode(uint32_t (*rng)(), char out[9]) {
  for (;;) {
    snprintf(out, 9, "%08u", (unsigned)(rng() % 100000000u));
    if (validSetupCode(out)) return;
  }
}

}  // namespace cfg
