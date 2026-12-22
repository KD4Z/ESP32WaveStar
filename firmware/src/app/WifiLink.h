#pragma once
// Joins the stored Wi-Fi networks in order (see net/WifiCreds.h): 10 s per network, six passes through the list, then it
// gives up and stays quiet (no access point). Non-blocking: service() is called from the main loop. Also notices when a
// working link is lost and starts the rotation again at the network that was in use.
#include <Arduino.h>
#include "../net/WifiCreds.h"

namespace app {

class WifiLink {
 public:
  enum class State : uint8_t { Off, Trying, Connected, GaveUp };

  void begin(const wifi::Store *store) { store_ = store; }
  // Starts trying, from slot `first`. With no enabled network it does nothing (state stays Off).
  void start(int first, uint32_t now);
  void stop();  // abandons any attempt (the set-up portal is taking the radio)
  void service(uint32_t now);

  State state() const { return state_; }
  bool connected() const { return state_ == State::Connected; }
  int slot() const { return slot_; }  // the network in use, or the one last in use
  // "Wi-Fi 2/3" style progress for the splash while trying
  void progressText(char *out, size_t cap) const;

 private:
  void tryCurrent(uint32_t now);
  const wifi::Store *store_ = nullptr;
  wifi::Rotation rot_;
  State state_ = State::Off;
  int slot_ = 0;
  uint32_t attemptMs_ = 0, lostMs_ = 0;
};

}  // namespace app
