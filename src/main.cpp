// TEMPORARY (Task 4 compile check): starts the mesh client and logs states.
// Task 5 replaces this with the HomeSpan bridge. Dummy all-zero key; no secrets.
#include <Arduino.h>

#include "plejd/mesh.h"

static plejd::Mesh mesh;
static const uint8_t kDummyKey[16] = {0};

static void onState(const plejd::OutputState& s) {
  Serial.printf("state addr=%u on=%d level=%d\n", s.address, s.on, s.hasLevel ? s.level : -1);
}

static void onLink(plejd::LinkState st) {
  Serial.printf("link=%d\n", static_cast<int>(st));
}

void setup() {
  Serial.begin(115200);
  mesh.begin(kDummyKey, onState, onLink);
}

void loop() {
  delay(1000);
}
