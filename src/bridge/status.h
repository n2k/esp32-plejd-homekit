#pragma once
// Bridge status accessors for the status display and settings page (RUN mode).
// Implemented in main.cpp.
// All are cheap, non-blocking and safe to call from any task.
#include "plejd/mesh.h"

// True once at least one HomeKit controller is paired. Cached on the HomeSpan
// thread each poll (the controller list itself is not thread-safe).
bool homekitPaired();

// True while Wi-Fi is associated and has an IP.
bool wifiUp();

// Current Plejd mesh link state.
plejd::LinkState meshLink();
