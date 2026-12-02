#include <unity.h>
#include <string.h>
#include "plejd/protocol.h"

void setUp() {}
void tearDown() {}

void test_encode_on_with_level() {
  const uint8_t exp[] = {0x0b,0x01,0x10,0x00,0x98,0x01,0xc8,0xc8};
  uint8_t out[10];
  size_t n = plejd::encodeSet(11, true, 200, out);
  TEST_ASSERT_EQUAL(8, n);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, out, 8);
}

void test_encode_on_no_level() {
  const uint8_t exp[] = {0x0b,0x01,0x10,0x00,0x97,0x01};
  uint8_t out[10];
  size_t n = plejd::encodeSet(11, true, -1, out);
  TEST_ASSERT_EQUAL(6, n);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, out, 6);
}

void test_encode_off() {
  const uint8_t exp[] = {0x0b,0x01,0x10,0x00,0x97,0x00};
  uint8_t out[10];
  size_t n = plejd::encodeSet(11, false, -1, out);
  TEST_ASSERT_EQUAL(6, n);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(exp, out, 6);
}

void test_parse_lastdata_state_level() {
  const uint8_t a[] = {0x0b,0x01,0x10,0x00,0x98,0x01,0x80,0x80};
  plejd::OutputState s{};
  TEST_ASSERT_TRUE(plejd::parseLastData(a, sizeof a, s));
  TEST_ASSERT_EQUAL(11, s.address);
  TEST_ASSERT_TRUE(s.on);
  TEST_ASSERT_TRUE(s.hasLevel);
  TEST_ASSERT_EQUAL_HEX8(0x80, s.level);

  const uint8_t b[] = {0x0b,0x01,0x10,0x00,0xc8,0x01,0x80,0x80};
  plejd::OutputState t{};
  TEST_ASSERT_TRUE(plejd::parseLastData(b, sizeof b, t));
  TEST_ASSERT_TRUE(t.hasLevel);
  TEST_ASSERT_EQUAL_HEX8(0x80, t.level);
}

void test_parse_lastdata_state_only() {
  const uint8_t a[] = {0x0c,0x01,0x10,0x00,0x97,0x00};
  plejd::OutputState s{};
  TEST_ASSERT_TRUE(plejd::parseLastData(a, sizeof a, s));
  TEST_ASSERT_EQUAL(12, s.address);
  TEST_ASSERT_FALSE(s.on);
  TEST_ASSERT_FALSE(s.hasLevel);
}

void test_parse_lastdata_unknown() {
  const uint8_t a[] = {0x0b,0x01,0x10,0x00,0x21,0x01};
  plejd::OutputState s{};
  TEST_ASSERT_FALSE(plejd::parseLastData(a, sizeof a, s));
  const uint8_t b[] = {0x0b,0x01,0x10,0x00,0x97};
  TEST_ASSERT_FALSE(plejd::parseLastData(b, sizeof b, s));
}

void test_parse_lightlevels() {
  const uint8_t raw[20] = {0x0b,0x01,0x00,0x00,0x00,0x00,0x9a,0x00,0x00,0x00,
                           0x0c,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
  plejd::OutputState out[2]{};
  TEST_ASSERT_EQUAL(2, plejd::parseLightLevels(raw, sizeof raw, out));
  TEST_ASSERT_EQUAL(11, out[0].address);
  TEST_ASSERT_TRUE(out[0].on);
  TEST_ASSERT_TRUE(out[0].hasLevel);
  TEST_ASSERT_EQUAL_HEX8(0x9a, out[0].level);
  TEST_ASSERT_EQUAL(12, out[1].address);
  TEST_ASSERT_FALSE(out[1].on);
  // trailing partial record ignored
  TEST_ASSERT_EQUAL(1, plejd::parseLightLevels(raw, 19, out));
  TEST_ASSERT_EQUAL(0, plejd::parseLightLevels(raw, 9, out));
}

void test_brightness_mapping() {
  TEST_ASSERT_EQUAL(0, plejd::homekitToPlejd(0));
  TEST_ASSERT_EQUAL(3, plejd::homekitToPlejd(1));
  TEST_ASSERT_EQUAL(128, plejd::homekitToPlejd(50));
  TEST_ASSERT_EQUAL(255, plejd::homekitToPlejd(100));
  TEST_ASSERT_EQUAL(0, plejd::plejdToHomekit(0));
  TEST_ASSERT_EQUAL(1, plejd::plejdToHomekit(1));
  TEST_ASSERT_EQUAL(50, plejd::plejdToHomekit(128));
  TEST_ASSERT_EQUAL(100, plejd::plejdToHomekit(255));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_encode_on_with_level);
  RUN_TEST(test_encode_on_no_level);
  RUN_TEST(test_encode_off);
  RUN_TEST(test_parse_lastdata_state_level);
  RUN_TEST(test_parse_lastdata_state_only);
  RUN_TEST(test_parse_lastdata_unknown);
  RUN_TEST(test_parse_lightlevels);
  RUN_TEST(test_brightness_mapping);
  return UNITY_END();
}
