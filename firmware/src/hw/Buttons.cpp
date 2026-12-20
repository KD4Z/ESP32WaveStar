#include "Buttons.h"
#include "Pins.h"
#include <esp_timer.h>
#include <hal/gpio_ll.h>

namespace hw {

namespace {
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
constexpr uint32_t LOCKOUT_MS = 15;  // after an accepted edge, further edges are contact bounce
constexpr uint32_t SETTLE_MS = 30;   // a level that differs from the accepted one this long after the last edge is real

static inline __attribute__((always_inline)) uint32_t nowMs() { return (uint32_t)(esp_timer_get_time() / 1000); }

// call with the mux held
static inline __attribute__((always_inline)) void push(Buttons::Isr &b, bool low, uint32_t ms)
{
  uint8_t next = (b.head + 1) & 7;
  if (next == b.tail) return;  // full: drop
  b.ev[b.head] = low ? 1 : 0;
  b.head = next;
  b.low = low;
  b.lastMs = ms;
}

void IRAM_ATTR onEdge(void *arg)
{
  Buttons::Isr &b = *static_cast<Buttons::Isr *>(arg);
  bool low = gpio_ll_get_level(&GPIO, (gpio_num_t)b.gpio) == 0;  // the inline register read: gpio_get_level() lives in flash
  uint32_t ms = nowMs();
  portENTER_CRITICAL_ISR(&mux);
  if (low != b.low && ms - b.lastMs >= LOCKOUT_MS) push(b, low, ms);
  portEXIT_CRITICAL_ISR(&mux);
}
}  // namespace

void Buttons::begin()
{
  const int gpio[2] = { pins::BOOT_BUTTON, pins::PWR_BUTTON };
  for (int i = 0; i < 2; i++) {
    pinMode(gpio[i], INPUT_PULLUP);
    isr_[i].gpio = gpio[i];
    isr_[i].low = digitalRead(gpio[i]) == LOW;
    isr_[i].lastMs = nowMs();
    attachInterruptArg(digitalPinToInterrupt(gpio[i]), onEdge, &isr_[i], CHANGE);
  }
}

void Buttons::poll(uint32_t now)
{
  for (int i = 0; i < 2; i++) {
    S &s = s_[i];
    Isr &b = isr_[i];
    s.pressedEdge = s.releasedEdge = false;
    s.holdFired = 0;
    int ev = -1;
    portENTER_CRITICAL(&mux);
    if (b.head == b.tail) {  // nothing queued: catch a final level the lockout swallowed (bounce on the last edge)
      bool low = digitalRead(b.gpio) == LOW;
      uint32_t ms = nowMs();
      if (low != b.low && ms - b.lastMs >= SETTLE_MS) push(b, low, ms);
    }
    if (b.head != b.tail) {  // one edge per poll keeps press and release in order
      ev = b.ev[b.tail];
      b.tail = (b.tail + 1) & 7;
    }
    portEXIT_CRITICAL(&mux);
    if (ev >= 0 && (ev == 1) != s.down) {
      s.down = ev == 1;
      s.since = now;
      s.holdDone = false;
      (s.down ? s.pressedEdge : s.releasedEdge) = true;
    }
    if (s.down && s.holdTarget && !s.holdDone && now - s.since >= s.holdTarget) {
      s.holdDone = true;
      s.holdFired = s.holdTarget;
    }
  }
}

}  // namespace hw
