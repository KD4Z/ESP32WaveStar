#pragma once
// DTMF at 8 kHz: a tone generator (key beeps, in-band digits) and a Goertzel detector (digits heard on the link).
#include <stdint.h>
#include <stddef.h>
#include <math.h>

namespace dsp {

struct DtmfFreq {
  float row, col;
  bool valid;
};

inline DtmfFreq dtmfFreq(char c)
{
  static const float ROW[4] = { 697, 770, 852, 941 };
  static const float COL[4] = { 1209, 1336, 1477, 1633 };
  static const char KEYS[4][5] = { "123A", "456B", "789C", "*0#D" };
  for (int r = 0; r < 4; r++)
    for (int c2 = 0; c2 < 4; c2++)
      if (KEYS[r][c2] == c) return { ROW[r], COL[c2], true };
  return { 0, 0, false };
}

// Phase-continuous two-tone generator. amplitude is the peak of each tone (int16 units).
class DtmfGen {
 public:
  void start(char c, float amplitude = 6000.0f, float fs = 8000.0f)
  {
    DtmfFreq f = dtmfFreq(c);
    active_ = f.valid;
    w1_ = 2 * (float)M_PI * f.row / fs;
    w2_ = 2 * (float)M_PI * f.col / fs;
    p1_ = p2_ = 0;
    amp_ = amplitude;
    age_ = 0;
  }
  void stop() { active_ = false; }
  bool active() const { return active_; }
  // Adds nothing: writes `n` samples (zeros when inactive). 3 ms attack and release avoid clicks.
  void render(int16_t *out, size_t n)
  {
    for (size_t i = 0; i < n; i++) {
      if (!active_) {
        out[i] = 0;
        continue;
      }
      float env = age_ < 24 ? age_ / 24.0f : 1.0f;
      out[i] = (int16_t)(amp_ * env * (sinf(p1_) + sinf(p2_)));
      p1_ += w1_;
      p2_ += w2_;
      if (p1_ > 2 * (float)M_PI) p1_ -= 2 * (float)M_PI;
      if (p2_ > 2 * (float)M_PI) p2_ -= 2 * (float)M_PI;
      age_++;
    }
  }

 private:
  bool active_ = false;
  float w1_ = 0, w2_ = 0, p1_ = 0, p2_ = 0, amp_ = 0;
  uint32_t age_ = 0;
};

// Goertzel detector over 205-sample blocks (25.6 ms at 8 kHz, the classic size). A digit is reported once it was seen in two
// consecutive blocks and again only after a silent block.
class DtmfDetector {
 public:
  DtmfDetector()
  {
    for (int k = 0; k < 8; k++) COEF[k] = 2 * cosf(2 * (float)M_PI * FREQ[k] / 8000.0f);
  }
  // Feeds samples; returns a digit when a new one was just confirmed, else 0.
  char feed(const int16_t *in, size_t n)
  {
    char found = 0;
    for (size_t i = 0; i < n; i++) {
      float x = in[i];
      for (int k = 0; k < 8; k++) {
        float s = x + COEF[k] * s1_[k] - s2_[k];
        s2_[k] = s1_[k];
        s1_[k] = s;
      }
      energy_ += x * x;
      if (++count_ == BLOCK) {
        char d = decide();
        if (d) found = d;
        count_ = 0;
        energy_ = 0;
        for (int k = 0; k < 8; k++) s1_[k] = s2_[k] = 0;
      }
    }
    return found;
  }

 private:
  static constexpr int BLOCK = 205;
  static constexpr float FREQ[8] = { 697, 770, 852, 941, 1209, 1336, 1477, 1633 };
  float COEF[8];  // 2 cos(2 pi f / 8000)
  float s1_[8] = {}, s2_[8] = {}, energy_ = 0;
  int count_ = 0;
  char last_ = 0, reported_ = 0;

  float power(int k) const { return s1_[k] * s1_[k] + s2_[k] * s2_[k] - COEF[k] * s1_[k] * s2_[k]; }

  char decide()
  {
    static const char KEYS[4][5] = { "123A", "456B", "789C", "*0#D" };
    float p[8];
    for (int k = 0; k < 8; k++) p[k] = power(k);
    int r = 0, c = 4;
    for (int k = 1; k < 4; k++) if (p[k] > p[r]) r = k;
    for (int k = 5; k < 8; k++) if (p[k] > p[c]) c = k;
    float pr = p[r], pc = p[c];
    // each tone must hold a good share of the block energy (a pure tone gives (N/2)^2 * A^2 / N = N/4 * A^2 ...)
    float total = energy_ * BLOCK / 2.0f;  // Goertzel power of a sinusoid with the block's energy
    bool strong = total > 1e5f && pr > 0.25f * total && pc > 0.25f * total;
    // twist (row against column) within 8 dB, and every other tone clearly lower
    bool twist = pr < 6.3f * pc && pc < 6.3f * pr;
    bool clean = true;
    for (int k = 0; k < 8; k++) {
      if (k == r || k == c) continue;
      if (p[k] > 0.1f * (k < 4 ? pr : pc)) clean = false;
    }
    char d = (strong && twist && clean) ? KEYS[r][c - 4] : 0;
    char out = 0;
    if (d && d == last_ && d != reported_) {
      out = d;
      reported_ = d;
    }
    if (!d) reported_ = 0;
    last_ = d;
    return out;
  }
};

}  // namespace dsp
