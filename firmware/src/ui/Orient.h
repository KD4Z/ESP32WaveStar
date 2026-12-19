#pragma once
// Screen orientation and the logic that picks it from the accelerometer. Portable (the host tests run it).
#include <stdint.h>
#include <math.h>

namespace ui {

// Landscape is the strip as shipped. Portrait turns it 90 degrees clockwise (the left edge of the strip becomes the top).
enum class Orient : uint8_t { Landscape = 0, Portrait = 1, PortraitFlip = 2, LandscapeFlip = 3 };
inline bool isPortrait(Orient o) { return o == Orient::Portrait || o == Orient::PortraitFlip; }

// Maps a touch in landscape coordinates (0..639 x 0..171, what the controller reports) into the frame of an orientation.
inline void touchToFrame(Orient o, int x, int y, int &fx, int &fy)
{
  switch (o) {
    case Orient::Portrait: fx = 171 - y; fy = x; break;
    case Orient::PortraitFlip: fx = y; fy = 639 - x; break;
    case Orient::LandscapeFlip: fx = 639 - x; fy = 171 - y; break;
    default: fx = x; fy = y; break;
  }
}

// Picks an orientation from gravity. gx, gy: acceleration in g along the landscape frame's right and down directions (a
// resting sensor reads +1 g toward the sky). The orientation changes only when one axis clearly dominates and the same
// candidate has been seen for HOLD_MS; lying flat or being shaken changes nothing.
class OrientTracker {
 public:
  static constexpr uint32_t HOLD_MS = 700;
  static constexpr float MIN_G = 0.65f, MARGIN_G = 0.3f;

  explicit OrientTracker(Orient start = Orient::Landscape) : cur_(start), cand_(start) {}
  Orient current() const { return cur_; }
  void force(Orient o) { cur_ = cand_ = o; since_ = 0; }

  Orient update(float gx, float gy, uint32_t nowMs)
  {
    float ax = fabsf(gx), ay = fabsf(gy);
    Orient want = cur_;
    if (ay >= MIN_G && ay - ax >= MARGIN_G) want = gy < 0 ? Orient::Landscape : Orient::LandscapeFlip;
    else if (ax >= MIN_G && ax - ay >= MARGIN_G) want = gx < 0 ? Orient::Portrait : Orient::PortraitFlip;
    if (want == cur_) {
      cand_ = cur_;
      return cur_;
    }
    if (want != cand_) {
      cand_ = want;
      since_ = nowMs;
    } else if (nowMs - since_ >= HOLD_MS) {
      cur_ = want;
    }
    return cur_;
  }

 private:
  Orient cur_, cand_;
  uint32_t since_ = 0;
};

}  // namespace ui
