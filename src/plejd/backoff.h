#pragma once
// Pure, header-only helpers for the mesh client: reconnect backoff and a
// small coalescing command queue. No locking here; callers synchronise.
#include <cstddef>
#include <cstdint>

namespace plejd {

// Reconnect delay after `failures` consecutive failures:
// 1000, 2000, 4000, 8000, 16000, then capped at 30000 ms.
// After an authentication failure (wrong key) always wait 60000 ms.
inline uint32_t nextDelayMs(uint8_t failures, bool authFailed) {
  if (authFailed) return 60000;
  if (failures >= 5) return 30000;
  return 1000u << failures;
}

// Fixed-capacity FIFO holding at most one pending command per address.
// Pushing an address that is already queued overwrites that entry in place
// (latest command wins, original slot order kept).
class CommandQueue {
 public:
  static constexpr size_t kCapacity = 64;

  bool push(uint8_t address, bool on, int level) {
    for (size_t i = 0; i < count_; i++) {
      if (items_[i].address == address) {
        items_[i].on = on;
        items_[i].level = level;
        return true;
      }
    }
    if (count_ >= kCapacity) return false;
    items_[count_++] = Item{address, on, level};
    return true;
  }

  // Puts a command that failed to send back at the front of the queue.
  // If the address is already queued, the queued (newer) command wins and
  // this is a no-op returning true. Returns false if the queue is full.
  bool requeueFront(uint8_t address, bool on, int level) {
    for (size_t i = 0; i < count_; i++) {
      if (items_[i].address == address) return true;
    }
    if (count_ >= kCapacity) return false;
    for (size_t i = count_; i > 0; i--) items_[i] = items_[i - 1];
    items_[0] = Item{address, on, level};
    count_++;
    return true;
  }

  bool pop(uint8_t& address, bool& on, int& level) {
    if (count_ == 0) return false;
    address = items_[0].address;
    on = items_[0].on;
    level = items_[0].level;
    for (size_t i = 1; i < count_; i++) items_[i - 1] = items_[i];
    count_--;
    return true;
  }

  size_t size() const { return count_; }

 private:
  struct Item {
    uint8_t address;
    bool on;
    int level;
  };
  Item items_[kCapacity]{};
  size_t count_ = 0;
};

}  // namespace plejd
