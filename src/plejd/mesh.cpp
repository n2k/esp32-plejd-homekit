#include "plejd/mesh.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_random.h>
#include <string.h>

#include "plejd/crypto.h"

namespace plejd {
namespace {

const char* const UUID_SERVICE = "31ba0001-6085-4726-be45-040c957391b5";
const char* const UUID_LIGHTLEVEL = "31ba0003-6085-4726-be45-040c957391b5";
const char* const UUID_DATA = "31ba0004-6085-4726-be45-040c957391b5";
const char* const UUID_LASTDATA = "31ba0005-6085-4726-be45-040c957391b5";
const char* const UUID_AUTH = "31ba0009-6085-4726-be45-040c957391b5";
const char* const UUID_PING = "31ba000a-6085-4726-be45-040c957391b5";

constexpr uint32_t SCAN_MS = 5000;
constexpr uint32_t CONNECT_TIMEOUT_MS = 10000;
constexpr uint32_t PING_EVERY_MS = 3000;
constexpr uint32_t POLL_EVERY_MS = 60000;
constexpr TickType_t LOOP_WAIT = pdMS_TO_TICKS(30);

// Conn params (pyplejd "slow" settings): 30-50 ms interval, no latency, 8 s timeout.
constexpr uint16_t CONN_MIN = 24, CONN_MAX = 40, CONN_LATENCY = 0, CONN_TIMEOUT = 800;

// Items in the rx queue. We deliberately avoid FreeRTOS task notifications for
// waking the mesh task: NimBLE-Arduino's blocking GATT calls use the calling
// task's notification value, and a stray notify would cut their waits short.
enum RxKind : uint8_t { RX_WAKE = 0, RX_LASTDATA = 1, RX_LIGHTLEVEL = 2 };
constexpr size_t RX_MAX = 32;
constexpr UBaseType_t RX_DEPTH = 12;
struct Rx {
  uint8_t kind;
  uint8_t len;
  uint8_t data[RX_MAX];
};

const char* linkName(LinkState s) {
  switch (s) {
    case LinkState::Scanning: return "scanning";
    case LinkState::Connecting: return "connecting";
    case LinkState::Authenticating: return "authenticating";
    case LinkState::Connected: return "connected";
    case LinkState::AuthFailed: return "auth failed";
  }
  return "?";
}

// Tracks the strongest Plejd node seen during a scan. Runs on the NimBLE host
// task; read by the mesh task only after the blocking scan has returned.
class ScanCb : public NimBLEScanCallbacks {
 public:
  void reset() {
    found = false;
    rssi = -128;
  }
  void onResult(const NimBLEAdvertisedDevice* dev) override {
    if (!dev->isConnectable() || !dev->isAdvertisingService(service_)) return;
    int r = dev->getRSSI();
    if (!found || r > rssi) {
      found = true;
      rssi = r;
      addr = dev->getAddress();
    }
  }
  bool found = false;
  int rssi = -128;
  NimBLEAddress addr;

 private:
  const NimBLEUUID service_{UUID_SERVICE};
};

class ClientCb : public NimBLEClientCallbacks {
 public:
  explicit ClientCb(Mesh* m) : mesh_(m) {}
  void onDisconnect(NimBLEClient*, int reason) override {
    Serial.printf("[mesh] disconnected (reason %d)\n", reason);
    mesh_->onDisconnected();
  }

 private:
  Mesh* mesh_;
};

ScanCb scanCb;

}  // namespace

void Mesh::begin(const uint8_t key[16], StateCb onState, LinkCb onLink) {
  if (task_) return;
  memcpy(key_, key, 16);
  onState_ = onState;
  onLink_ = onLink;
  rx_ = xQueueCreate(RX_DEPTH, sizeof(Rx));
  xTaskCreate(taskEntry, "plejd-mesh", 6144, this, 1, &task_);
}

bool Mesh::set(uint8_t address, bool on, int level) {
  portENTER_CRITICAL(&mux_);
  bool ok = queue_.push(address, on, level);
  portEXIT_CRITICAL(&mux_);
  if (!ok) {
    Serial.printf("[mesh] WARN command queue full, dropping cmd for %u\n", address);
    return false;
  }
  wake();
  return true;
}

void Mesh::wake() {
  if (!rx_) return;
  Rx w{};
  w.kind = RX_WAKE;
  xQueueSend(rx_, &w, 0);  // if full, the task is awake anyway
}

void Mesh::onNotify(uint8_t kind, const uint8_t* data, size_t len) {
  Rx r{};
  r.kind = kind;
  r.len = static_cast<uint8_t>(len > RX_MAX ? RX_MAX : len);
  memcpy(r.data, data, r.len);
  if (xQueueSend(rx_, &r, 0) != pdTRUE) {
    Serial.println("[mesh] WARN rx queue full, notification dropped");
  }
}

void Mesh::onDisconnected() {
  disconnected_.store(true);
  wake();
}

void Mesh::setLink(LinkState s) {
  if (link_.exchange(s) == s) return;
  Serial.printf("[mesh] link: %s\n", linkName(s));
  if (onLink_) onLink_(s);
}

void Mesh::taskEntry(void* arg) {
  static_cast<Mesh*>(arg)->run();
}

void Mesh::run() {
  NimBLEDevice::init("");
  NimBLEScan* scanner = NimBLEDevice::getScan();
  scanner->setScanCallbacks(&scanCb, false);
  scanner->setActiveScan(true);
  scanner->setMaxResults(0);  // don't store results; ScanCb keeps the best one
  scanner->setInterval(100);
  scanner->setWindow(50);

  client_ = NimBLEDevice::createClient();
  client_->setClientCallbacks(new ClientCb(this), true);
  client_->setConnectTimeout(CONNECT_TIMEOUT_MS);

  for (;;) {
    authFailed_ = false;
    if (scan() && connectAndAuth() && subscribeAndPoll()) {
      connectedLoop();  // returns only on failure / disconnect
    }
    teardown();
    if (authFailed_) setLink(LinkState::AuthFailed);
    uint32_t delayMs = nextDelayMs(failures_, authFailed_);
    if (failures_ < 255) failures_++;
    Serial.printf("[mesh] retry in %lu ms (failures=%u)\n", (unsigned long)delayMs, failures_);
    vTaskDelay(pdMS_TO_TICKS(delayMs));
  }
}

bool Mesh::scan() {
  setLink(LinkState::Scanning);
  scanCb.reset();
  NimBLEDevice::getScan()->getResults(SCAN_MS, false);
  if (!scanCb.found) {
    Serial.println("[mesh] no Plejd node found");
    return false;
  }
  gw_ = scanCb.addr;
  memcpy(gwAddr_, gw_.getVal(), 6);
  Serial.printf("[mesh] best node %s rssi %d\n", scanCb.addr.toString().c_str(), scanCb.rssi);
  return true;
}

bool Mesh::connectAndAuth() {
  setLink(LinkState::Connecting);
  disconnected_.store(false);
  xQueueReset(rx_);
  if (!client_->connect(gw_, true, false, true)) {
    Serial.printf("[mesh] connect failed err=%d addr=%s type=%u\n", client_->getLastError(),
                  gw_.toString().c_str(), gw_.getType());
    return false;
  }
  if (!client_->updateConnParams(CONN_MIN, CONN_MAX, CONN_LATENCY, CONN_TIMEOUT)) {
    Serial.println("[mesh] WARN updateConnParams failed");  // not fatal
  }

  NimBLERemoteService* svc = client_->getService(UUID_SERVICE);
  if (!svc) {
    Serial.println("[mesh] Plejd service missing");
    return false;
  }
  chLightLevel_ = svc->getCharacteristic(UUID_LIGHTLEVEL);
  chData_ = svc->getCharacteristic(UUID_DATA);
  chLastData_ = svc->getCharacteristic(UUID_LASTDATA);
  chAuth_ = svc->getCharacteristic(UUID_AUTH);
  chPing_ = svc->getCharacteristic(UUID_PING);
  if (!chLightLevel_ || !chData_ || !chLastData_ || !chAuth_ || !chPing_) {
    Serial.println("[mesh] Plejd characteristic missing");
    return false;
  }

  setLink(LinkState::Authenticating);
  const uint8_t zero = 0x00;
  if (!chAuth_->writeValue(&zero, 1, true)) {
    Serial.println("[mesh] auth: challenge request failed");
    return false;
  }
  NimBLEAttValue challenge = chAuth_->readValue();
  if (challenge.length() < 16) {
    Serial.printf("[mesh] auth: bad challenge length %u\n", challenge.length());
    return false;
  }
  uint8_t resp[16];
  authResponse(key_, challenge.data(), resp);
  if (!chAuth_->writeValue(resp, sizeof resp, true)) {
    Serial.println("[mesh] auth: response write failed");
    return false;
  }
  if (!ping()) {
    Serial.println("[mesh] auth: ping after auth failed (wrong key?)");
    authFailed_ = true;
    return false;
  }
  failures_ = 0;
  return true;
}

bool Mesh::subscribeAndPoll() {
  auto onLast = [this](NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {
    onNotify(RX_LASTDATA, d, n);
  };
  auto onLevel = [this](NimBLERemoteCharacteristic*, uint8_t* d, size_t n, bool) {
    onNotify(RX_LIGHTLEVEL, d, n);
  };
  if (!chLastData_->subscribe(true, onLast) || !chLightLevel_->subscribe(true, onLevel)) {
    Serial.println("[mesh] subscribe failed");
    return false;
  }
  const uint8_t one = 0x01;
  if (!chLightLevel_->writeValue(&one, 1, true)) {
    Serial.println("[mesh] initial poll failed");
    return false;
  }
  setLink(LinkState::Connected);
  return true;
}

bool Mesh::ping() {
  uint8_t b = static_cast<uint8_t>(esp_random());
  if (!chPing_->writeValue(&b, 1, true)) return false;
  NimBLEAttValue v = chPing_->readValue();
  if (v.length() < 1) return false;
  return v.data()[0] == static_cast<uint8_t>(b + 1);
}

bool Mesh::sendCommand(uint8_t address, bool on, int level) {
  uint8_t frame[10];
  size_t n = encodeSet(address, on, level, frame);
  cryptPayload(key_, gwAddr_, frame, n);
  return chData_->writeValue(frame, n, true);
}

void Mesh::drainNotifications(TickType_t wait) {
  Rx r;
  while (xQueueReceive(rx_, &r, wait) == pdTRUE) {
    wait = 0;
    if (r.kind == RX_LASTDATA) {
      cryptPayload(key_, gwAddr_, r.data, r.len);
      OutputState s{};
      if (parseLastData(r.data, r.len, s) && onState_) onState_(s);
    } else if (r.kind == RX_LIGHTLEVEL) {
      OutputState s[2]{};
      size_t n = parseLightLevels(r.data, r.len, s);
      for (size_t i = 0; i < n; i++) {
        if (onState_) onState_(s[i]);
      }
    }
  }
}

void Mesh::connectedLoop() {
  TickType_t lastPing = xTaskGetTickCount();
  TickType_t lastPoll = lastPing;
  for (;;) {
    drainNotifications(LOOP_WAIT);
    if (disconnected_.load() || !client_->isConnected()) return;

    for (;;) {
      uint8_t a;
      bool on;
      int level;
      portENTER_CRITICAL(&mux_);
      bool have = queue_.pop(a, on, level);
      portEXIT_CRITICAL(&mux_);
      if (!have) break;
      if (!sendCommand(a, on, level)) {
        // Keep the command for after reconnect unless a newer one for the
        // same address has been queued meanwhile.
        portENTER_CRITICAL(&mux_);
        bool kept = queue_.requeueFront(a, on, level);
        portEXIT_CRITICAL(&mux_);
        Serial.printf("[mesh] write failed for %u (%s)\n", a, kept ? "requeued" : "queue full, dropped");
        return;
      }
    }

    TickType_t now = xTaskGetTickCount();
    if (now - lastPing >= pdMS_TO_TICKS(PING_EVERY_MS)) {
      lastPing = now;
      if (!ping()) {
        Serial.println("[mesh] ping failed");
        return;
      }
    }
    if (now - lastPoll >= pdMS_TO_TICKS(POLL_EVERY_MS)) {
      lastPoll = now;
      const uint8_t one = 0x01;
      if (!chLightLevel_->writeValue(&one, 1, true)) {
        Serial.println("[mesh] poll failed");
        return;
      }
    }
  }
}

void Mesh::teardown() {
  if (client_ && client_->isConnected()) {
    client_->disconnect();
    for (int i = 0; i < 40 && client_->isConnected(); i++) vTaskDelay(pdMS_TO_TICKS(50));
  }
  chData_ = chLastData_ = chLightLevel_ = chAuth_ = chPing_ = nullptr;
  disconnected_.store(false);
}

}  // namespace plejd
