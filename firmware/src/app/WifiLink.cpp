#include "WifiLink.h"
#include <WiFi.h>

namespace app {

static constexpr uint32_t ATTEMPT_MS = 10000;  // one network
static constexpr uint32_t EARLY_FAIL_MS = 2000;  // a failure status is believed only after this long into an attempt
static constexpr uint32_t LOST_MS = 3000;      // a working link must be down this long before we start over

void WifiLink::start(int first, uint32_t now)
{
  rot_.begin(*store_, first);
  if (rot_.done()) {
    state_ = State::Off;
    return;
  }
  state_ = State::Trying;
  tryCurrent(now);
}

void WifiLink::stop()
{
  state_ = State::Off;
  WiFi.disconnect(false);
}

void WifiLink::tryCurrent(uint32_t now)
{
  const wifi::Slot &s = store_->at(rot_.current());
  WiFi.disconnect(false);
  WiFi.begin(s.ssid, s.pass[0] ? s.pass : nullptr);
  attemptMs_ = now;
  Serial.printf("wifi: trying \"%s\" (slot %d, pass %d)\n", s.ssid, rot_.current() + 1, rot_.round() + 1);
}

void WifiLink::service(uint32_t now)
{
  wl_status_t st = WiFi.status();
  switch (state_) {
    case State::Trying: {
      if (st == WL_CONNECTED) {
        slot_ = rot_.current();
        state_ = State::Connected;
        Serial.printf("wifi: joined \"%s\"\n", store_->at(slot_).ssid);
        return;
      }
      uint32_t el = now - attemptMs_;
      bool failed = el >= ATTEMPT_MS || (el >= EARLY_FAIL_MS && (st == WL_NO_SSID_AVAIL || st == WL_CONNECT_FAILED));
      if (!failed) return;
      rot_.advance();
      if (rot_.done()) {
        state_ = State::GaveUp;
        WiFi.disconnect(false);
        Serial.println("wifi: gave up");
        return;
      }
      tryCurrent(now);
      return;
    }
    case State::Connected:
      if (st == WL_CONNECTED) {
        lostMs_ = 0;
        return;
      }
      if (!lostMs_) lostMs_ = now ? now : 1;
      if (now - lostMs_ >= LOST_MS) {
        lostMs_ = 0;
        Serial.println("wifi: link lost");
        start(slot_, now);
        if (state_ == State::Off) state_ = State::GaveUp;
      }
      return;
    default: return;
  }
}

void WifiLink::progressText(char *out, size_t cap) const
{
  if (rot_.size() > 1) snprintf(out, cap, "Connecting to Wi-Fi %d/%d\u2026", rot_.position() + 1, rot_.size());
  else snprintf(out, cap, "Connecting to Wi-Fi\u2026");
}

}  // namespace app
