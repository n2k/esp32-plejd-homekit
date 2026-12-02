#pragma once
// Optional 72x40 SSD1306 status display on I2C SDA=GPIO5 / SCL=GPIO6, address 0x3C.
// Detected at runtime by begin(); every function is a no-op when no panel answered.
namespace display {

// Probe I2C 0x3C (bounded timeout, never hangs) and initialise the panel if it ACKs.
// Call once, early in setup(). Returns true if an OLED was found.
bool begin();

// SETUP / Wi-Fi portal: "Setup" / "Join WiFi:" / AP SSID. Drawn immediately.
void showSetup(const char* apSsid);

// FETCH mode: "Updating" / "Plejd...". Drawn immediately.
void showFetch();

// RUN mode: setup code (8 digits) and light count for the status screens drawn by tick().
// The code is copied.
void setRun(const char* setupCode, unsigned lightCount);

// Record the latest light event ("Kitchen 80%" / "Kitchen off") for a few
// seconds. Thread-safe: may be called from the HomeSpan task; it only copies
// into a small buffer under a spinlock and never touches the display.
void showEvent(const char* name, bool on, int pct);

// Redraw the RUN screen (rate-limited to every 500 ms). Call from Arduino loop() in RUN only.
void tick();

}  // namespace display
