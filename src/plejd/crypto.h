#pragma once
#include <stddef.h>
#include <stdint.h>

namespace plejd {

// Challenge-response: sha256(key XOR challenge), folded: out[i] = h[i] ^ h[i+16].
void authResponse(const uint8_t key[16], const uint8_t challenge[16], uint8_t out[16]);

// addrLE: BLE MAC in little-endian byte order (as NimBLEAddress::getVal() returns,
// i.e. "AA:BB:CC:DD:EE:FF" -> {0xFF,0xEE,0xDD,0xCC,0xBB,0xAA}). In-place XOR.
void cryptPayload(const uint8_t key[16], const uint8_t addrLE[6], uint8_t* data, size_t len);

}  // namespace plejd
