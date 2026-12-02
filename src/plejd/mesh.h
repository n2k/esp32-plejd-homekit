#pragma once
// NimBLE client for the Plejd BLE mesh. Runs in its own FreeRTOS task:
// scan -> connect -> authenticate -> subscribe -> connected loop, with
// exponential backoff (backoff.h) between attempts.
//
// Threading:
//  - begin() must be called once (from setup()).
//  - set() and link() are thread-safe and never block.
//  - BOTH callbacks (onState, onLink) are invoked on the mesh task only, never
//    on the NimBLE host task (notifications are copied into a FreeRTOS queue
//    and decrypted/parsed on the mesh task). Callbacks must not block: they
//    stall BLE command sending and keep-alive pings while they run.
#include <atomic>
#include <cstddef>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <NimBLEAddress.h>

#include "plejd/backoff.h"
#include "plejd/protocol.h"

class NimBLEClient;
class NimBLERemoteCharacteristic;

namespace plejd {

enum class LinkState { Scanning, Connecting, Authenticating, Connected, AuthFailed };

class Mesh {
 public:
  using StateCb = void (*)(const OutputState&);
  using LinkCb = void (*)(LinkState);

  // Copies the key and starts the mesh task (stack 6144, prio 1).
  void begin(const uint8_t key[16], StateCb onState, LinkCb onLink);

  // Queues a command (latest per address wins). Thread-safe, non-blocking.
  // Returns false (and logs a warning) if the queue is full; the command is dropped.
  bool set(uint8_t address, bool on, int level);

  LinkState link() const { return link_.load(); }

  // Internal: called from NimBLE host task callbacks.
  void onNotify(uint8_t kind, const uint8_t* data, size_t len);
  void onDisconnected();

 private:
  static void taskEntry(void* arg);
  void run();
  bool scan();
  bool connectAndAuth();
  bool subscribeAndPoll();
  void connectedLoop();
  bool ping();
  bool sendCommand(uint8_t address, bool on, int level);
  void drainNotifications(TickType_t wait);
  void teardown();
  void setLink(LinkState s);
  void wake();

  uint8_t key_[16]{};
  StateCb onState_ = nullptr;
  LinkCb onLink_ = nullptr;
  std::atomic<LinkState> link_{LinkState::Scanning};
  std::atomic<bool> disconnected_{false};

  TaskHandle_t task_ = nullptr;
  QueueHandle_t rx_ = nullptr;  // raw notifications + wake-ups, see Rx in mesh.cpp
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  CommandQueue queue_;

  NimBLEClient* client_ = nullptr;
  NimBLERemoteCharacteristic* chData_ = nullptr;
  NimBLERemoteCharacteristic* chLastData_ = nullptr;
  NimBLERemoteCharacteristic* chLightLevel_ = nullptr;
  NimBLERemoteCharacteristic* chAuth_ = nullptr;
  NimBLERemoteCharacteristic* chPing_ = nullptr;

  // Gateway as scanned. Connect with this object directly: rebuilding it from
  // getVal() bytes via NimBLEAddress(uint8_t[6], type) reverses the MAC.
  NimBLEAddress gw_;
  uint8_t gwAddr_[6]{};  // copy of gw_.getVal() (little-endian), for cryptPayload
  uint8_t failures_ = 0;
  bool authFailed_ = false;
};

}  // namespace plejd
