#include <unity.h>
#include "plejd/backoff.h"

void setUp() {}
void tearDown() {}

void test_backoff_sequence() {
  const uint32_t exp[] = {1000, 2000, 4000, 8000, 16000, 30000, 30000};
  for (uint8_t f = 0; f < 7; f++) {
    TEST_ASSERT_EQUAL_UINT32(exp[f], plejd::nextDelayMs(f, false));
  }
  TEST_ASSERT_EQUAL_UINT32(30000, plejd::nextDelayMs(255, false));
}

void test_backoff_auth_failed() {
  TEST_ASSERT_EQUAL_UINT32(60000, plejd::nextDelayMs(0, true));
  TEST_ASSERT_EQUAL_UINT32(60000, plejd::nextDelayMs(5, true));
}

void test_queue_coalesces_per_address() {
  plejd::CommandQueue q;
  TEST_ASSERT_TRUE(q.push(11, true, 10));
  TEST_ASSERT_TRUE(q.push(12, true, -1));
  TEST_ASSERT_TRUE(q.push(11, false, -1));
  TEST_ASSERT_EQUAL(2, q.size());

  uint8_t a = 0;
  bool on = true;
  int level = 0;
  TEST_ASSERT_TRUE(q.pop(a, on, level));
  TEST_ASSERT_EQUAL(11, a);
  TEST_ASSERT_FALSE(on);
  TEST_ASSERT_EQUAL(-1, level);

  TEST_ASSERT_TRUE(q.pop(a, on, level));
  TEST_ASSERT_EQUAL(12, a);
  TEST_ASSERT_TRUE(on);
  TEST_ASSERT_EQUAL(-1, level);

  TEST_ASSERT_FALSE(q.pop(a, on, level));
  TEST_ASSERT_EQUAL(0, q.size());
}

void test_queue_full() {
  plejd::CommandQueue q;
  for (uint8_t i = 0; i < 64; i++) {
    TEST_ASSERT_TRUE(q.push(i + 1, true, i));
  }
  TEST_ASSERT_EQUAL(64, q.size());
  TEST_ASSERT_FALSE(q.push(100, true, -1));
  // Existing address still coalesces when full.
  TEST_ASSERT_TRUE(q.push(1, false, -1));
  TEST_ASSERT_EQUAL(64, q.size());
}

void test_requeue_front_respects_newer() {
  plejd::CommandQueue q;
  TEST_ASSERT_TRUE(q.push(11, true, 50));
  TEST_ASSERT_TRUE(q.push(12, true, -1));
  // Address 11 already has a newer command queued: requeue is ignored.
  TEST_ASSERT_TRUE(q.requeueFront(11, false, -1));
  TEST_ASSERT_EQUAL(2, q.size());
  // Absent address goes to the front.
  TEST_ASSERT_TRUE(q.requeueFront(13, true, 7));
  TEST_ASSERT_EQUAL(3, q.size());

  uint8_t a = 0;
  bool on = false;
  int level = 0;
  TEST_ASSERT_TRUE(q.pop(a, on, level));
  TEST_ASSERT_EQUAL(13, a);
  TEST_ASSERT_TRUE(on);
  TEST_ASSERT_EQUAL(7, level);
  TEST_ASSERT_TRUE(q.pop(a, on, level));
  TEST_ASSERT_EQUAL(11, a);
  TEST_ASSERT_TRUE(on);
  TEST_ASSERT_EQUAL(50, level);
  TEST_ASSERT_TRUE(q.pop(a, on, level));
  TEST_ASSERT_EQUAL(12, a);

  plejd::CommandQueue full;
  for (uint8_t i = 0; i < 64; i++) TEST_ASSERT_TRUE(full.push(i + 1, true, -1));
  TEST_ASSERT_FALSE(full.requeueFront(100, true, -1));
  TEST_ASSERT_EQUAL(64, full.size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_backoff_sequence);
  RUN_TEST(test_backoff_auth_failed);
  RUN_TEST(test_queue_coalesces_per_address);
  RUN_TEST(test_queue_full);
  RUN_TEST(test_requeue_front_respects_newer);
  return UNITY_END();
}
