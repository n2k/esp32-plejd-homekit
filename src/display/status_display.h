#pragma once
// Optional 72x40 SSD1306 status display (compiled in only when HAS_OLED == 1).
// All functions are no-ops when HAS_OLED == 0.
namespace display {

// Initialise I2C + panel. Call once from setup().
void begin();

// Record the latest light event ("Kitchen 80%" / "Kitchen off") for a few
// seconds. Thread-safe: may be called from the HomeSpan task; it only copies
// into a small buffer under a spinlock and never touches the display.
void showEvent(const char* name, bool on, int pct);

// Redraw the screen (rate-limited to every 500 ms). Call from Arduino loop().
void tick();

}  // namespace display
