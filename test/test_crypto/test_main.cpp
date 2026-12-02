#include <unity.h>
#include <string.h>
#include "plejd/crypto.h"

static const uint8_t KEY[16] = {0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,
                                0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};

void setUp() {}
void tearDown() {}

void test_auth_response() {
  uint8_t ch[16];
  for (int i = 0; i < 16; i++) ch[i] = i;
  const uint8_t expected[16] = {0x0b,0x31,0xc0,0x67,0xa9,0xe9,0x7b,0x42,
                                0x69,0x79,0x22,0x7c,0x72,0x27,0xce,0x7a};
  uint8_t out[16];
  plejd::authResponse(KEY, ch, out);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, out, 16);
}

void test_crypt_payload() {
  const uint8_t addrLE[6] = {0xFF,0xEE,0xDD,0xCC,0xBB,0xAA};
  uint8_t data[8] = {0x0b,0x01,0x10,0x00,0x98,0x01,0xff,0xff};
  const uint8_t expected[8] = {0x20,0x65,0xf9,0x20,0x18,0xbf,0x48,0x11};
  plejd::cryptPayload(KEY, addrLE, data, 8);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, data, 8);
}

void test_crypt_roundtrip_long() {
  const uint8_t addrLE[6] = {0xFF,0xEE,0xDD,0xCC,0xBB,0xAA};
  uint8_t orig[20], buf[20];
  for (int i = 0; i < 20; i++) orig[i] = buf[i] = (uint8_t)(i * 7 + 1);
  plejd::cryptPayload(KEY, addrLE, buf, 20);
  TEST_ASSERT_TRUE(memcmp(orig, buf, 20) != 0);
  plejd::cryptPayload(KEY, addrLE, buf, 20);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(orig, buf, 20);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_auth_response);
  RUN_TEST(test_crypt_payload);
  RUN_TEST(test_crypt_roundtrip_long);
  return UNITY_END();
}
