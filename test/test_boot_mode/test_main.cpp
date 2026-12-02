#include <unity.h>

#include "config/boot_mode.h"

void setUp() {}
void tearDown() {}

static cfg::StoredState complete() {
  cfg::StoredState s{};
  s.hasWifi = s.hasKey = s.hasOutputs = s.hasSetupCode = true;
  s.version = 1;
  return s;
}

void test_choose_mode_complete() {
  TEST_ASSERT_EQUAL(cfg::BootMode::Run, cfg::chooseMode(complete()));
}

void test_choose_mode_incomplete_config() {
  cfg::StoredState s = complete();
  s.hasWifi = false;
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
  s = complete(); s.hasKey = false;
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
  s = complete(); s.hasOutputs = false;
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
  s = complete(); s.hasSetupCode = false;
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
  s = complete(); s.version = 0;
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
  s = complete(); s.version = 2;
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
}

void test_choose_mode_priority() {
  cfg::StoredState s = complete();
  s.modeWifi = true;
  TEST_ASSERT_EQUAL(cfg::BootMode::WifiSetup, cfg::chooseMode(s));
  s.modeWifi = false; s.hasTmpCreds = true;
  TEST_ASSERT_EQUAL(cfg::BootMode::Fetch, cfg::chooseMode(s));
  s.modeWifi = true;  // both: wifi wins
  TEST_ASSERT_EQUAL(cfg::BootMode::WifiSetup, cfg::chooseMode(s));
  s.hasKey = false;  // incomplete beats both
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
}

void test_choose_mode_wifi_fallback() {
  cfg::StoredState s = complete();
  s.modeWifiFallback = true;
  TEST_ASSERT_EQUAL(cfg::BootMode::WifiSetup, cfg::chooseMode(s));
  s.hasTmpCreds = true;  // fallback wins over a pending fetch
  TEST_ASSERT_EQUAL(cfg::BootMode::WifiSetup, cfg::chooseMode(s));
  s.hasOutputs = false;  // incomplete config still means full setup
  TEST_ASSERT_EQUAL(cfg::BootMode::Setup, cfg::chooseMode(s));
}

void test_apply_fetch_result_keeps_config_on_failure() {
  TEST_ASSERT_FALSE(cfg::shouldApplyFetch(false, 5));
  TEST_ASSERT_FALSE(cfg::shouldApplyFetch(true, 0));
  TEST_ASSERT_TRUE(cfg::shouldApplyFetch(true, 3));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_choose_mode_complete);
  RUN_TEST(test_choose_mode_incomplete_config);
  RUN_TEST(test_choose_mode_priority);
  RUN_TEST(test_choose_mode_wifi_fallback);
  RUN_TEST(test_apply_fetch_result_keeps_config_on_failure);
  return UNITY_END();
}
