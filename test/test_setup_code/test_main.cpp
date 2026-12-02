#include <unity.h>

#include <cstring>

#include "config/setup_code.h"

void setUp() {}
void tearDown() {}

void test_setup_code_rules() {
  TEST_ASSERT_FALSE(cfg::validSetupCode("12345678"));
  TEST_ASSERT_FALSE(cfg::validSetupCode("87654321"));
  TEST_ASSERT_FALSE(cfg::validSetupCode("11111111"));
  TEST_ASSERT_FALSE(cfg::validSetupCode("00000000"));
  TEST_ASSERT_FALSE(cfg::validSetupCode("1234567"));
  TEST_ASSERT_FALSE(cfg::validSetupCode("123456789"));
  TEST_ASSERT_FALSE(cfg::validSetupCode(""));
  TEST_ASSERT_FALSE(cfg::validSetupCode("0486a059"));
  TEST_ASSERT_TRUE(cfg::validSetupCode("04866059"));
}

static const uint32_t kSeq[] = {11111111, 12345678, 87654321, 0, 46637726};
static size_t seqPos = 0;
static uint32_t seqRng() { return kSeq[seqPos++]; }

void test_generate_retries_until_valid() {
  seqPos = 0;
  char out[9];
  cfg::generateSetupCode(seqRng, out);
  TEST_ASSERT_EQUAL_STRING("46637726", out);
  TEST_ASSERT_EQUAL(5, seqPos);
}

static uint32_t big() { return 4000000000u + 123u; }  // modulo keeps 8 digits
void test_generate_pads_and_bounds() {
  char out[9];
  cfg::generateSetupCode(big, out);
  TEST_ASSERT_EQUAL(8, strlen(out));
  TEST_ASSERT_TRUE(cfg::validSetupCode(out));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_setup_code_rules);
  RUN_TEST(test_generate_retries_until_valid);
  RUN_TEST(test_generate_pads_and_bounds);
  return UNITY_END();
}
