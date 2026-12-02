#pragma once
// One HomeKit LightBulb service per Plejd output.
//
// Threading:
//  - update() and loop() run on the HomeSpan poll task (autoPoll).
//  - applyFromMesh() runs on the Plejd mesh task. It only copies the state into a
//    pending slot under a spinlock (never blocks, never touches HomeSpan);
//    loop() picks the slot up and calls setVal() on the HomeSpan task.
#include <HomeSpan.h>

#include <algorithm>

#include "config/site_model.h"
#include "display/status_display.h"
#include "plejd/mesh.h"
#include "plejd/protocol.h"

extern plejd::Mesh gMesh;  // defined in main.cpp

struct PlejdLight : Service::LightBulb {
  uint8_t address;
  const char* name;
  bool dimmable;
  SpanCharacteristic* power;
  SpanCharacteristic* level = nullptr;

  // `out` must outlive the light (its name is referenced, not copied).
  explicit PlejdLight(const cfg::OutputInfo& out)
      : Service::LightBulb(), address(out.address), name(out.name), dimmable(out.dimmable) {
    power = new Characteristic::On(0);
    if (dimmable) level = new Characteristic::Brightness(100);
  }

  // HomeKit -> Plejd.
  boolean update() override {
    bool on = power->getNewVal();
    int lvl = -1;
    if (dimmable && on) {  // off is always a plain on/off (0x97) frame
      int pct = level->getNewVal();
      if (pct < 1) pct = 1;  // "on at 0 %" would be off on Plejd
      lvl = plejd::homekitToPlejd(pct);
    }
    LOG1("PlejdLight %u: HomeKit set on=%d level=%d\n", address, on, lvl);
    // Non-blocking. The queue holds 64 commands, so a full queue is exceptional.
    if (!gMesh.set(address, on, lvl))
      LOG0("PlejdLight %u: WARNING command queue full, HomeKit set dropped\n", address);
    display::showEvent(name, on, dimmable && on ? level->getNewVal() : -1);
    return true;
  }

  // Plejd -> HomeKit, mesh task. Latest state wins.
  void applyFromMesh(const plejd::OutputState& s) {
    portENTER_CRITICAL(&mux_);
    // An on/off-only frame (CMD_STATE) must not erase a level still waiting
    // from an earlier frame in the same batch.
    bool keepLevel = pending_ && !s.hasLevel && pendingState_.hasLevel;
    uint8_t keptLevel = pendingState_.level;
    pendingState_ = s;
    if (keepLevel) {
      pendingState_.hasLevel = true;
      pendingState_.level = keptLevel;
    }
    pending_ = true;
    portEXIT_CRITICAL(&mux_);
  }

  // Plejd -> HomeKit, HomeSpan task.
  void loop() override {
    plejd::OutputState s;
    portENTER_CRITICAL(&mux_);
    bool have = pending_;
    s = pendingState_;
    pending_ = false;
    portEXIT_CRITICAL(&mux_);
    if (!have) return;

    LOG1("PlejdLight %u: mesh state on=%d level=%d\n", address, s.on, s.hasLevel ? s.level : -1);
    if (power->getVal() != static_cast<int>(s.on)) power->setVal(s.on);
    // Brightness only while on: HomeKit keeps the last brightness for an off light.
    if (dimmable && s.on && s.hasLevel) {
      int pct = plejd::plejdToHomekit(s.level);
      if (pct < 1) pct = 1;
      if (level->getVal() != pct) level->setVal(pct);
    }
    int shown = -1;
    if (dimmable && s.on && s.hasLevel) shown = std::max(1, plejd::plejdToHomekit(s.level));
    display::showEvent(name, s.on, shown);
  }

 private:
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
  bool pending_ = false;
  plejd::OutputState pendingState_{};
};
