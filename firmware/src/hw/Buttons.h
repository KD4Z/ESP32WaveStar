#pragma once
// The two buttons on the back: BOOT (GPIO0) and PWR (GPIO16), both low while pressed. Each edge is caught by a pin-change
// interrupt and queued with leading-edge debounce, so a press is reported the moment it happens (no debounce wait) and a
// short tap is never lost while the main loop is busy drawing. poll() every loop: it hands out the queued edges in order,
// one per call; the edge and hold queries are valid until the next poll().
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

  struct Isr {  // shared with the interrupt handler
    volatile uint8_t head = 0, tail = 0;
    volatile uint8_t ev[8] = {};   // 1 = pressed, 0 = released
    volatile uint32_t lastMs = 0;  // when the last edge was accepted
    volatile bool low = false;     // the accepted level (true = pressed)
    int gpio = -1;
  };

 private:
  struct S {
    bool down = false, pressedEdge = false, releasedEdge = false;
    uint32_t since = 0, holdTarget = 0, holdFired = 0;
    bool holdDone = false;
  };
  S s_[2];
  Isr isr_[2];
};

}  // namespace hw
