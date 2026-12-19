#pragma once
// The two buttons on the back: BOOT (GPIO0) and PWR (GPIO16), both low while pressed. poll() every loop; the edge and hold
// queries are valid until the next poll().
#include <Arduino.h>

namespace hw {

class Buttons {
 public:
  enum Id { Boot = 0, Pwr = 1 };
  void begin();
  void poll(uint32_t nowMs);
  bool down(Id b) const { return s_[b].down; }
  bool pressed(Id b) const { return s_[b].pressedEdge; }
  bool released(Id b) const { return s_[b].releasedEdge; }
  // Held for at least ms: true once, at the moment the hold is reached.
  bool heldFor(Id b, uint32_t ms) const { return s_[b].holdFired == ms; }
  void armHold(Id b, uint32_t ms) { s_[b].holdTarget = ms; }
  uint32_t downMs(Id b, uint32_t nowMs) const { return s_[b].down ? nowMs - s_[b].since : 0; }

 private:
  struct S {
    bool down = false, raw = false, pressedEdge = false, releasedEdge = false;
    uint32_t since = 0, rawSince = 0, holdTarget = 0, holdFired = 0;
    bool holdDone = false;
  };
  S s_[2];
};

}  // namespace hw
