#pragma once
// Five-band peaking equaliser for the 8 kHz transmit audio. Portable: the host tests run it.
//
// Each band is an RBJ peaking biquad. Bands sit a little under an octave apart across the telephone passband; a slider value
// of 50 is flat, 0 and 100 are -/+ GAIN_DB. The audio task owns the filter state; the UI thread only posts the slider values,
// so setLevels() may be called from anywhere and the task picks them up with refresh().
#include <stdint.h>
#include <math.h>

namespace dsp {

class Eq5 {
 public:
  static constexpr int BANDS = 5;
  static constexpr float GAIN_DB = 12.0f;
  static constexpr float FS = 8000.0f, Q = 1.1f;
  static constexpr float freq(int band)
  {
    return band == 0 ? 200.0f : band == 1 ? 500.0f : band == 2 ? 1000.0f : band == 3 ? 2000.0f : 3200.0f;
  }
  // slider 0..100 -> dB
  static float levelToDb(int level)
  {
    if (level < 0) level = 0;
    if (level > 100) level = 100;
    return (level - 50) * GAIN_DB / 50.0f;
  }

  void setLevels(const uint8_t lv[BANDS])
  {
    for (int i = 0; i < BANDS; i++) want_[i] = lv[i];
    ver_ = ver_ + 1;
  }
  // Audio task: call once per frame. Recomputes the coefficients when the levels changed; the state is kept, so a slider drag
  // is click free.
  void refresh()
  {
    if (seen_ == ver_) return;
    seen_ = ver_;
    active_ = false;
    for (int i = 0; i < BANDS; i++) {
      float db = levelToDb(want_[i]);
      band_[i].on = fabsf(db) >= 0.25f;
      if (!band_[i].on) continue;
      active_ = true;
      float A = powf(10.0f, db / 40.0f), w0 = 2.0f * (float)M_PI * freq(i) / FS;
      float alpha = sinf(w0) / (2.0f * Q), c = cosf(w0);
      float a0 = 1.0f + alpha / A;
      band_[i].b0 = (1.0f + alpha * A) / a0;
      band_[i].b1 = -2.0f * c / a0;
      band_[i].b2 = (1.0f - alpha * A) / a0;
      band_[i].a1 = -2.0f * c / a0;
      band_[i].a2 = (1.0f - alpha / A) / a0;
    }
  }
  void reset()
  {
    for (auto &b : band_) b.z1 = b.z2 = 0;
  }
  bool flat() const { return !active_; }

  void process(int16_t *x, int n)
  {
    if (!active_) return;
    for (int k = 0; k < n; k++) {
      float v = x[k];
      for (auto &b : band_) {
        if (!b.on) continue;
        float y = b.b0 * v + b.z1;  // transposed direct form II
        b.z1 = b.b1 * v - b.a1 * y + b.z2;
        b.z2 = b.b2 * v - b.a2 * y;
        v = y;
      }
      x[k] = v > 32767.0f ? 32767 : (v < -32768.0f ? -32768 : (int16_t)lrintf(v));
    }
  }

 private:
  struct Band {
    bool on = false;
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  };
  Band band_[BANDS];
  volatile uint8_t want_[BANDS] = { 50, 50, 50, 50, 50 };
  volatile uint32_t ver_ = 1;
  uint32_t seen_ = 0;
  bool active_ = false;
};

}  // namespace dsp
