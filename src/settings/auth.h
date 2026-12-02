#pragma once
// Settings-page login with the HomeKit setup code (header-only, host-testable; time injected in ms).
//  - login(): constant-time code compare; a success hands out a random 32-hex session token.
//  - Sessions live in RAM only, valid 30 min since last use (sliding); a few slots, oldest evicted.
//  - 5 consecutive failed logins lock login for 60 s (even with the right code).
// Wrap safety: all elapsed times are unsigned differences, and expired state (lock, sessions)
// is cleared as soon as it is seen as expired, so it can never come back after the 2^32 ms
// millis() wrap. Call expire(now) periodically (settings::loop() does every few seconds) so
// that this also holds when nobody logs in for weeks.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace settings {

class Auth {
 public:
  static constexpr uint32_t kSessionMs = 30u * 60u * 1000u;
  static constexpr uint32_t kLockMs = 60u * 1000u;
  static constexpr uint8_t kMaxFails = 5;
  static constexpr size_t kSlots = 4;
  static constexpr size_t kTokenLen = 32;

  explicit Auth(const char* setupCode) {
    memset(code_, 0, sizeof(code_));
    if (setupCode) {
      size_t n = strnlen(setupCode, sizeof(code_) - 1);
      memcpy(code_, setupCode, n);
      codeLen_ = n;
    }
    memset(slots_, 0, sizeof(slots_));
  }

  // False if the code is wrong or login is locked. tokenOut is "" on failure.
  bool login(const char* code, uint32_t now, char tokenOut[33], uint32_t (*rng)()) {
    tokenOut[0] = 0;
    expire(now);
    if (locked(now)) return false;
    if (!codeMatches(code)) {
      if (++fails_ >= kMaxFails) {
        fails_ = 0;
        lockActive_ = true;
        lockStart_ = now;
      }
      return false;
    }
    fails_ = 0;
    Slot* s = freeOrOldest(now);
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < kTokenLen; i += 8) {
      uint32_t r = rng();
      for (size_t j = 0; j < 8; j++) {
        s->token[i + j] = kHex[r & 0xF];
        r >>= 4;
      }
    }
    s->token[kTokenLen] = 0;
    s->used = true;
    s->lastUse = now;
    memcpy(tokenOut, s->token, kTokenLen + 1);
    return true;
  }

  // Valid session? Refreshes its last-use time. Expired sessions are dropped.
  bool check(const char* token, uint32_t now) {
    expire(now);
    if (!token || strnlen(token, kTokenLen + 1) != kTokenLen) return false;
    bool ok = false;
    for (Slot& s : slots_) {
      if (!s.used) continue;
      if (equalCt(s.token, token, kTokenLen)) {
        s.lastUse = now;
        ok = true;
      }
    }
    return ok;
  }

  void logout(const char* token) {
    if (!token || strnlen(token, kTokenLen + 1) != kTokenLen) return;
    for (Slot& s : slots_)
      if (s.used && equalCt(s.token, token, kTokenLen)) wipe(s);
  }

  // Drop expired sessions and an expired lock. Cheap; call at least every few minutes.
  void expire(uint32_t now) {
    if (lockActive_ && now - lockStart_ >= kLockMs) lockActive_ = false;
    for (Slot& s : slots_)
      if (s.used && now - s.lastUse > kSessionMs) wipe(s);
  }

  bool locked(uint32_t now) const { return lockActive_ && now - lockStart_ < kLockMs; }

 private:
  struct Slot {
    bool used;
    uint32_t lastUse;
    char token[kTokenLen + 1];
  };

  static bool equalCt(const char* a, const char* b, size_t n) {
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    return diff == 0;
  }

  // Constant time over the stored code length; a length mismatch still runs the full loop.
  bool codeMatches(const char* code) const {
    if (!code || codeLen_ == 0) return false;
    size_t n = strnlen(code, sizeof(code_));
    uint8_t diff = static_cast<uint8_t>(n != codeLen_);
    for (size_t i = 0; i < codeLen_; i++) {
      char c = i < n ? code[i] : 0;
      diff |= static_cast<uint8_t>(c ^ code_[i]);
    }
    return diff == 0;
  }

  static void wipe(Slot& s) { memset(&s, 0, sizeof(s)); }

  Slot* freeOrOldest(uint32_t now) {  // after expire(now)
    Slot* oldest = &slots_[0];
    for (Slot& s : slots_) {
      if (!s.used) return &s;
      if (now - s.lastUse > now - oldest->lastUse) oldest = &s;
    }
    return oldest;
  }

  char code_[16];
  size_t codeLen_ = 0;
  Slot slots_[kSlots];
  uint8_t fails_ = 0;
  bool lockActive_ = false;
  uint32_t lockStart_ = 0;
};

}  // namespace settings
