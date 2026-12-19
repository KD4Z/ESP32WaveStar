#pragma once
// Piecewise-linear correction of one touch axis. The AXS15231B reports positions that are squashed toward the edges of the
// strip (measured on the board with the touch test, see docs/TOUCH.md), so every raw count goes through a table of
// (raw, true) knots, ascending in raw. Portable: the host tests run it.
#include <stdint.h>

namespace hw {

struct TouchKnot {
  int16_t raw, truth;
};

// Beyond the first or last knot the correction continues with slope 1.
inline int touchMapAxis(int raw, const TouchKnot *k, int n)
{
  if (n <= 0) return raw;
  if (raw <= k[0].raw) return k[0].truth + (raw - k[0].raw);
  if (raw >= k[n - 1].raw) return k[n - 1].truth + (raw - k[n - 1].raw);
  for (int i = 1; i < n; i++) {
    if (raw <= k[i].raw) {
      int dr = k[i].raw - k[i - 1].raw;
      if (dr <= 0) return k[i].truth;
      return k[i - 1].truth + (raw - k[i - 1].raw) * (k[i].truth - k[i - 1].truth) / dr;
    }
  }
  return raw;
}

// Measured with the touch test, two runs of 31 taps (docs/TOUCH.md). Both axes read "counts from the far edge":
// along = 639 - x, across = 171 - y. Away from the edges the controller is as accurate as a fingertip (about +-12 px), so the
// map is the identity there. The last ~25 px on the right and ~30 px at the bottom all report a count of 0, so raw 0 is mapped
// to a point just inside the edge (where the controls end) instead of onto the edge, where no control would take the tap.
constexpr TouchKnot TOUCH_ALONG[] = { { 0, 22 }, { 30, 32 }, { 639, 641 } };
constexpr TouchKnot TOUCH_ACROSS[] = { { 0, 13 }, { 30, 30 }, { 171, 171 } };

// Raw controller counts to a landscape pixel (0..639 x 0..171).
inline void touchToPixel(int along, int across, int &x, int &y)
{
  x = 639 - touchMapAxis(along, TOUCH_ALONG, sizeof(TOUCH_ALONG) / sizeof(TOUCH_ALONG[0]));
  y = 171 - touchMapAxis(across, TOUCH_ACROSS, sizeof(TOUCH_ACROSS) / sizeof(TOUCH_ACROSS[0]));
  x = x < 0 ? 0 : (x > 639 ? 639 : x);
  y = y < 0 ? 0 : (y > 171 ? 171 : y);
}

}  // namespace hw
