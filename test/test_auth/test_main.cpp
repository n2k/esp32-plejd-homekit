#include <unity.h>

#include <cstdio>
#include <cstring>

#include "settings/auth.h"

void setUp() {}
void tearDown() {}

static uint32_t gSeed = 1;
static uint32_t testRng() {
  gSeed = gSeed * 1664525u + 1013904223u;
  return gSeed;
}

static const char* kCode = "04866059";

void test_auth_login_ok() {
  settings::Auth a(kCode);
  char tok[33] = {};
  TEST_ASSERT_TRUE(a.login(kCode, 1000, tok, testRng));
  TEST_ASSERT_EQUAL(32, strlen(tok));
  for (int i = 0; i < 32; i++) {
    char c = tok[i];
    TEST_ASSERT_TRUE((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
  }
  TEST_ASSERT_TRUE(a.check(tok, 2000));
}

void test_auth_wrong_code() {
  settings::Auth a(kCode);
  char tok[33] = "unchanged";
  TEST_ASSERT_FALSE(a.login("04866058", 1000, tok, testRng));
  TEST_ASSERT_FALSE(a.login("0486605", 1000, tok, testRng));     // too short
  TEST_ASSERT_FALSE(a.login("048660591", 1000, tok, testRng));   // too long
  TEST_ASSERT_FALSE(a.login("", 1000, tok, testRng));
  TEST_ASSERT_FALSE(a.login(nullptr, 1000, tok, testRng));
  TEST_ASSERT_EQUAL_STRING("", tok);  // no token handed out on failure
}

void test_auth_lockout() {
  settings::Auth a(kCode);
  char tok[33];
  uint32_t t = 5000;
  for (int i = 0; i < 4; i++) TEST_ASSERT_FALSE(a.login("11112222", t, tok, testRng));
  TEST_ASSERT_FALSE(a.locked(t));
  TEST_ASSERT_FALSE(a.login("11112222", t, tok, testRng));  // 5th failure
  TEST_ASSERT_TRUE(a.locked(t));
  TEST_ASSERT_FALSE(a.login(kCode, t + 1000, tok, testRng));   // correct code rejected while locked
  TEST_ASSERT_TRUE(a.locked(t + 59999));
  TEST_ASSERT_FALSE(a.locked(t + 60000));
  TEST_ASSERT_TRUE(a.login(kCode, t + 60000, tok, testRng));
  // Counter restarts after a success: 4 more failures do not lock.
  for (int i = 0; i < 4; i++) a.login("11112222", t + 61000, tok, testRng);
  TEST_ASSERT_FALSE(a.locked(t + 61000));
}

void test_auth_lockout_wraps_millis() {
  settings::Auth a(kCode);
  char tok[33];
  uint32_t t = 0xFFFFF000u;  // 60 s lock straddles the 32-bit millis() wrap
  for (int i = 0; i < 5; i++) a.login("11112222", t, tok, testRng);
  TEST_ASSERT_TRUE(a.locked(t + 30000));
  TEST_ASSERT_FALSE(a.locked(t + 60000));
}

void test_session_expiry() {
  settings::Auth a(kCode);
  char tok[33];
  TEST_ASSERT_TRUE(a.login(kCode, 0, tok, testRng));
  const uint32_t min = 60u * 1000u;
  TEST_ASSERT_TRUE(a.check(tok, 29 * min));            // used at +29 min -> slides
  TEST_ASSERT_TRUE(a.check(tok, 29 * min + 29 * min));  // +29 min after last use
  TEST_ASSERT_FALSE(a.check(tok, 58 * min + 31 * min)); // +31 min idle
  TEST_ASSERT_FALSE(a.check(tok, 58 * min + 32 * min)); // stays invalid
}

void test_token_unknown() {
  settings::Auth a(kCode);
  char tok[33];
  TEST_ASSERT_FALSE(a.check("00000000000000000000000000000000", 0));
  TEST_ASSERT_TRUE(a.login(kCode, 0, tok, testRng));
  char other[33];
  strcpy(other, tok);
  other[0] = other[0] == 'a' ? 'b' : 'a';
  TEST_ASSERT_FALSE(a.check(other, 10));
  TEST_ASSERT_FALSE(a.check("", 10));
  TEST_ASSERT_FALSE(a.check(nullptr, 10));
  char longer[40];
  snprintf(longer, sizeof(longer), "%sff", tok);
  TEST_ASSERT_FALSE(a.check(longer, 10));
  TEST_ASSERT_TRUE(a.check(tok, 10));
}

void test_logout() {
  settings::Auth a(kCode);
  char tok[33];
  TEST_ASSERT_TRUE(a.login(kCode, 0, tok, testRng));
  a.logout(tok);
  TEST_ASSERT_FALSE(a.check(tok, 1));
}

void test_auth_lockout_not_revived_after_2pow31() {
  settings::Auth a(kCode);
  char tok[33];
  const uint32_t t = 1000;
  for (int i = 0; i < 5; i++) a.login("11112222", t, tok, testRng);
  TEST_ASSERT_TRUE(a.locked(t));
  TEST_ASSERT_FALSE(a.locked(t + 60000u + 0x80000000u + 1000u));
  TEST_ASSERT_FALSE(a.locked(t + 0x80000000u));
  TEST_ASSERT_TRUE(a.login(kCode, t + 0x80000000u, tok, testRng));
}

void test_auth_lockout_not_revived_after_wrap() {
  settings::Auth a(kCode);
  char tok[33];
  const uint32_t t = 1000;
  for (int i = 0; i < 5; i++) a.login("11112222", t, tok, testRng);
  TEST_ASSERT_FALSE(a.login(kCode, t + 30000u, tok, testRng));  // still locked at +30 s
  a.expire(t + 70000u);  // periodic sweep clears the expired lock
  // One full uint32 period later "now" is t + 30 s again: must not be locked.
  TEST_ASSERT_FALSE(a.locked(t + 30000u));
  TEST_ASSERT_TRUE(a.login(kCode, t + 30000u, tok, testRng));
}

void test_session_not_revived_after_wrap() {
  settings::Auth a(kCode);
  char tok[33];
  TEST_ASSERT_TRUE(a.login(kCode, 0, tok, testRng));
  a.expire(31u * 60u * 1000u);  // periodic sweep from settings::loop()
  // A full millis() period later the idle delta is small again; the token must stay dead.
  TEST_ASSERT_FALSE(a.check(tok, 10u * 60u * 1000u));
  TEST_ASSERT_FALSE(a.check(tok, 0x80000000u));
}

void test_session_expired_dropped_by_login() {
  settings::Auth a(kCode);
  char tok[33], tok2[33];
  TEST_ASSERT_TRUE(a.login(kCode, 0, tok, testRng));
  // Any login sweeps expired sessions, even when free slots exist.
  TEST_ASSERT_TRUE(a.login(kCode, 40u * 60u * 1000u, tok2, testRng));
  TEST_ASSERT_TRUE(a.check(tok2, 41u * 60u * 1000u));
  TEST_ASSERT_FALSE(a.check(tok, 4000u));  // as if millis() wrapped to ~4 s after tok's last use
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_auth_login_ok);
  RUN_TEST(test_auth_wrong_code);
  RUN_TEST(test_auth_lockout);
  RUN_TEST(test_auth_lockout_wraps_millis);
  RUN_TEST(test_session_expiry);
  RUN_TEST(test_token_unknown);
  RUN_TEST(test_logout);
  RUN_TEST(test_auth_lockout_not_revived_after_2pow31);
  RUN_TEST(test_auth_lockout_not_revived_after_wrap);
  RUN_TEST(test_session_not_revived_after_wrap);
  RUN_TEST(test_session_expired_dropped_by_login);
  return UNITY_END();
}
