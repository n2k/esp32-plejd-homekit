#include "plejd/crypto.h"

#include <mbedtls/aes.h>
#include <mbedtls/sha256.h>

namespace plejd {

void authResponse(const uint8_t key[16], const uint8_t challenge[16], uint8_t out[16]) {
  uint8_t x[16];
  for (int i = 0; i < 16; i++) x[i] = key[i] ^ challenge[i];
  uint8_t h[32];
  mbedtls_sha256(x, sizeof(x), h, 0);
  for (int i = 0; i < 16; i++) out[i] = h[i] ^ h[i + 16];
}

void cryptPayload(const uint8_t key[16], const uint8_t addrLE[6], uint8_t* data, size_t len) {
  uint8_t buf[16];
  for (int i = 0; i < 6; i++) {
    buf[i] = addrLE[i];
    buf[i + 6] = addrLE[i];
  }
  for (int i = 0; i < 4; i++) buf[12 + i] = addrLE[i];

  uint8_t ks[16];
  mbedtls_aes_context ctx;
  mbedtls_aes_init(&ctx);
  mbedtls_aes_setkey_enc(&ctx, key, 128);
  mbedtls_aes_crypt_ecb(&ctx, MBEDTLS_AES_ENCRYPT, buf, ks);
  mbedtls_aes_free(&ctx);

  for (size_t i = 0; i < len; i++) data[i] ^= ks[i % 16];
}

}  // namespace plejd
