#include <unity.h>

#include <cstring>

#include "config/outputs_blob.h"
#include "config/site_parser.h"

void setUp() {}
void tearDown() {}

static void setOut(cfg::SiteInfo& s, int i, uint8_t addr, bool dim, const char* name) {
  s.outputs[i].address = addr;
  s.outputs[i].dimmable = dim;
  cfg::copyUtf8Truncated(name, s.outputs[i].name, cfg::kNameMax);
}

void test_outputs_blob_roundtrip() {
  cfg::SiteInfo a;
  memset(&a, 0, sizeof(a));
  setOut(a, 0, 11, true, "Kök tak");
  setOut(a, 1, 12, false, "Uttag");
  setOut(a, 2, 200, true, "");
  a.count = 3;
  uint8_t buf[256];
  size_t n = cfg::encodeOutputs(a, buf, sizeof(buf));
  TEST_ASSERT_EQUAL(1 + 3 * 3 + strlen("Kök tak") + strlen("Uttag"), n);
  TEST_ASSERT_EQUAL(3, buf[0]);
  TEST_ASSERT_EQUAL(0, cfg::encodeOutputs(a, buf, n - 1));

  cfg::SiteInfo b;
  memset(&b, 0, sizeof(b));
  TEST_ASSERT_TRUE(cfg::decodeOutputs(buf, n, b));
  TEST_ASSERT_EQUAL(3, b.count);
  TEST_ASSERT_EQUAL(11, b.outputs[0].address);
  TEST_ASSERT_TRUE(b.outputs[0].dimmable);
  TEST_ASSERT_EQUAL_STRING("Kök tak", b.outputs[0].name);
  TEST_ASSERT_FALSE(b.outputs[1].dimmable);
  TEST_ASSERT_EQUAL_STRING("Uttag", b.outputs[1].name);
  TEST_ASSERT_EQUAL(200, b.outputs[2].address);
  TEST_ASSERT_EQUAL_STRING("", b.outputs[2].name);
}

void test_outputs_blob_utf8_truncation() {
  // 31 ASCII bytes then "å" (2 bytes) straddling byte 32, then more.
  char name[48];
  memset(name, 'a', 31);
  strcpy(name + 31, "\xC3\xA5xxxxxxxx");  // total 31 + 2 + 8 = 41 bytes
  TEST_ASSERT_TRUE(strlen(name) > 32);
  cfg::SiteInfo a;
  memset(&a, 0, sizeof(a));
  setOut(a, 0, 1, true, name);
  a.count = 1;
  TEST_ASSERT_EQUAL(31, strlen(a.outputs[0].name));
  for (size_t i = 0; i < strlen(a.outputs[0].name); i++) TEST_ASSERT_EQUAL('a', a.outputs[0].name[i]);

  // Exactly fits (30 ASCII + å = 32 bytes): kept whole.
  char fits[48];
  memset(fits, 'b', 30);
  strcpy(fits + 30, "\xC3\xA5zzz");
  setOut(a, 0, 1, true, fits);
  TEST_ASSERT_EQUAL(32, strlen(a.outputs[0].name));

  // 4-byte emoji straddling the limit.
  char emo[48];
  memset(emo, 'c', 30);
  strcpy(emo + 30, "\xF0\x9F\x92\xA1!");
  setOut(a, 0, 1, true, emo);
  TEST_ASSERT_EQUAL(30, strlen(a.outputs[0].name));

  uint8_t buf[128];
  size_t n = cfg::encodeOutputs(a, buf, sizeof(buf));
  cfg::SiteInfo b;
  memset(&b, 0, sizeof(b));
  TEST_ASSERT_TRUE(cfg::decodeOutputs(buf, n, b));
  TEST_ASSERT_EQUAL_STRING(a.outputs[0].name, b.outputs[0].name);
}

void test_outputs_blob_rejects_malformed() {
  cfg::SiteInfo b;
  memset(&b, 0, sizeof(b));
  const uint8_t good[] = {1, 5, 1, 2, 'h', 'i'};
  TEST_ASSERT_TRUE(cfg::decodeOutputs(good, sizeof(good), b));
  for (size_t cut = 0; cut < sizeof(good); cut++) TEST_ASSERT_FALSE(cfg::decodeOutputs(good, cut, b));
  const uint8_t trailing[] = {1, 5, 1, 2, 'h', 'i', 0};
  TEST_ASSERT_FALSE(cfg::decodeOutputs(trailing, sizeof(trailing), b));
  const uint8_t badDim[] = {1, 5, 2, 0};
  TEST_ASSERT_FALSE(cfg::decodeOutputs(badDim, sizeof(badDim), b));
  uint8_t tooMany[1] = {65};
  TEST_ASSERT_FALSE(cfg::decodeOutputs(tooMany, 1, b));
  uint8_t longName[4 + 33] = {1, 5, 1, 33};
  TEST_ASSERT_FALSE(cfg::decodeOutputs(longName, sizeof(longName), b));
}

void test_outputs_blob_max_outputs() {
  cfg::SiteInfo a;
  memset(&a, 0, sizeof(a));
  for (int i = 0; i < 64; i++) setOut(a, i, (uint8_t)i, i & 1, "012345678901234567890123456789ab");
  a.count = 64;
  static uint8_t buf[64 * 35 + 1];
  size_t n = cfg::encodeOutputs(a, buf, sizeof(buf));
  TEST_ASSERT_EQUAL(sizeof(buf), n);
  cfg::SiteInfo b;
  memset(&b, 0, sizeof(b));
  TEST_ASSERT_TRUE(cfg::decodeOutputs(buf, n, b));
  TEST_ASSERT_EQUAL(64, b.count);
  TEST_ASSERT_EQUAL(63, b.outputs[63].address);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_outputs_blob_roundtrip);
  RUN_TEST(test_outputs_blob_utf8_truncation);
  RUN_TEST(test_outputs_blob_rejects_malformed);
  RUN_TEST(test_outputs_blob_max_outputs);
  return UNITY_END();
}
