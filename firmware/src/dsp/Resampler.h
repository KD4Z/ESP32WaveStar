#pragma once
// 48 kHz <-> 8 kHz conversion for the codec side (I2S runs at 48 kHz, IAX2/ulaw at 8 kHz).
// Both are windowed-sinc FIR filters (Kaiser, ~60 dB stopband) with a 3.4 kHz passband, which is also the telephone band.
// Floats: the ESP32-S3 has an FPU, and the load is about 3 MMAC/s for both directions together.
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <vector>

namespace dsp {

// Prototype low-pass of `taps` taps at sample rate fs, unity DC gain.
inline std::vector<float> designLowpass(int taps, float cutoffHz, float fs, float beta = 6.0f)
{
  auto i0 = [](double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 30; k++) {
      term *= (x / (2 * k)) * (x / (2 * k));
      sum += term;
    }
    return sum;
  };
  std::vector<float> h(taps);
  const double fc = cutoffHz / fs, mid = (taps - 1) / 2.0, denom = i0(beta);
  double total = 0;
  for (int n = 0; n < taps; n++) {
    double x = n - mid;
    double sinc = x == 0 ? 2 * fc : sin(2 * M_PI * fc * x) / (M_PI * x);
    double r = x / mid;
    double win = i0(beta * sqrt(fmax(0.0, 1 - r * r))) / denom;
    h[n] = (float)(sinc * win);
    total += h[n];
  }
  for (auto &v : h) v = (float)(v / total);
  return h;
}

static inline int16_t clip16(float v)
{
  if (v > 32767.0f) return 32767;
  if (v < -32768.0f) return -32768;
  return (int16_t)lrintf(v);
}

// Keeps every `factor`-th output of the low-passed input. Streaming: any block size, phase is carried over.
class Decimator {
 public:
  explicit Decimator(int factor = 6, int taps = 192, float cutoffHz = 3400.0f, float fs = 48000.0f)
    : factor_(factor), taps_(taps), h_(designLowpass(taps, cutoffHz, fs)), hist_(taps * 2, 0.0f) {}

  size_t process(const int16_t *in, size_t n, int16_t *out)
  {
    size_t produced = 0;
    for (size_t i = 0; i < n; i++) {
      // newest sample at pos_, older ones above it; the second copy keeps the window contiguous
      pos_ = pos_ == 0 ? taps_ - 1 : pos_ - 1;
      hist_[pos_] = hist_[pos_ + taps_] = (float)in[i];
      if (++phase_ == factor_) {
        phase_ = 0;
        const float *x = &hist_[pos_];
        float acc = 0;
        for (int k = 0; k < taps_; k++) acc += h_[k] * x[k];
        out[produced++] = clip16(acc);
      }
    }
    return produced;
  }

  void reset()
  {
    std::fill(hist_.begin(), hist_.end(), 0.0f);
    pos_ = 0;
    phase_ = 0;
  }

 private:
  int factor_, taps_;
  std::vector<float> h_, hist_;
  int pos_ = 0, phase_ = 0;
};

// Zero-stuffing by `factor` and the same low-pass, in polyphase form (factor outputs per input sample).
class Interpolator {
 public:
  explicit Interpolator(int factor = 6, int taps = 192, float cutoffHz = 3400.0f, float fs = 48000.0f)
    : factor_(factor), per_(taps / factor), h_(designLowpass(taps, cutoffHz, fs)), hist_(per_ * 2, 0.0f)
  {
    for (auto &v : h_) v *= factor;  // zero stuffing divides the level by `factor`
  }

  // n input samples -> n * factor output samples
  size_t process(const int16_t *in, size_t n, int16_t *out)
  {
    size_t produced = 0;
    for (size_t i = 0; i < n; i++) {
      pos_ = pos_ == 0 ? per_ - 1 : pos_ - 1;
      hist_[pos_] = hist_[pos_ + per_] = (float)in[i];
      const float *x = &hist_[pos_];
      for (int p = 0; p < factor_; p++) {
        float acc = 0;
        for (int k = 0; k < per_; k++) acc += h_[p + k * factor_] * x[k];
        out[produced++] = clip16(acc);
      }
    }
    return produced;
  }

  void reset()
  {
    std::fill(hist_.begin(), hist_.end(), 0.0f);
    pos_ = 0;
  }

 private:
  int factor_, per_;
  std::vector<float> h_, hist_;
  int pos_ = 0;
};

}  // namespace dsp
