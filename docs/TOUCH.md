# Touch panel notes

The AXS15231B reports two counts: `along` (the long edge, 0..639) and `across` (the short edge, 0..171), both counted from the far
edge (`x = 639 - along`, `y = 171 - across` on a perfect panel). `hw/TouchMap.h` turns the counts into landscape pixels.

## What was measured

A touch test on the board (web API: `POST /api/cmd name=touchtest arg=1`, tap 31 crosses, read `arg=result`; the CSV lists target,
raw counts, the counts a perfect panel would give, and the corrected pixel). Two runs, 56 usable taps after dropping taps that
missed the cross by more than 45 px.

* Away from the edges the controller is as accurate as a fingertip: errors of +-12 px (rms 15 px in x, 12 px in y), mostly the
  operator's aim. A scale-and-offset calibration would not improve on that.
* **The last ~25 px on the right and ~30 px at the bottom report a count of 0** wherever the finger is. A tap on the bottom of the
  second key row, the lower part of Connect, or the right end of the Hold/Latch switch therefore landed on the edge, outside every
  control. That is why those controls looked dead (this is what made the Hold/Latch and Key beeps switches "not change").
* Near the right edge the response folds back (a tap at x=632 reads as x~607 in both runs): fingertip centroid, not fixable.

## What the map does

Identity everywhere, except that a count of 0 is mapped to a point just inside the edge (about x = 617, y = 158) where the controls
end, with a short ramp up to 30. Compared on the pooled taps: rms error at the edges (x >= 600 or y >= 140) falls from 18.8 px to 14.8 px
in x and from 13.7 px to 10.8 px in y; overall 15.3/11.7 px to 13.2/10.8 px. A fitted map with more knots (from the first run alone)
did no better and was worse in the middle, because the operator's bias differs from run to run, so it was dropped.

Controls on the right and bottom edges still need to be big enough to hit with the +-12 px that remains: keep them at least 40 px
in the short direction.
