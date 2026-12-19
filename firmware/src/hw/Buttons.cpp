#include "Buttons.h"
#include "Pins.h"

namespace hw {

void Buttons::begin()
{
  pinMode(pins::BOOT_BUTTON, INPUT_PULLUP);
  pinMode(pins::PWR_BUTTON, INPUT_PULLUP);
}

void Buttons::poll(uint32_t now)
{
  const int gpio[2] = { pins::BOOT_BUTTON, pins::PWR_BUTTON };
  for (int i = 0; i < 2; i++) {
    S &s = s_[i];
    s.pressedEdge = s.releasedEdge = false;
    s.holdFired = 0;
    bool raw = digitalRead(gpio[i]) == LOW;
    if (raw != s.raw) {  // 25 ms debounce
      s.raw = raw;
      s.rawSince = now;
    }
    if (raw != s.down && now - s.rawSince >= 25) {
      s.down = raw;
      s.since = now;
      s.holdDone = false;
      (raw ? s.pressedEdge : s.releasedEdge) = true;
    }
    if (s.down && s.holdTarget && !s.holdDone && now - s.since >= s.holdTarget) {
      s.holdDone = true;
      s.holdFired = s.holdTarget;
    }
  }
}

}  // namespace hw
