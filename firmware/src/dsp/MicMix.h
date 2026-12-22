#pragma once
// Combines the two on-board microphones (I2S left = MIC1 on the case top, right = MIC2 on the case bottom) into one.
//   Difference inverts the bottom mic by 180 degrees before summing, so sound that reaches both mics alike (distant noise)
//   cancels and a voice close to one mic survives. Trim is a gain on the bottom mic, applied before the mix.
#include <math.h>
#include <stdint.h>

namespace dsp {

enum MicMode : uint8_t { MIC_TOP = 0, MIC_BOTTOM = 1, MIC_SUM = 2, MIC_DIFF = 3 };
constexpr int MIC_TRIM_FLAT = 50;      // setting value for 0 dB
constexpr float MIC_TRIM_RANGE_DB = 6; // setting 0..100 spans -6..+6 dB

inline float micTrimDb(int setting) { return (setting - MIC_TRIM_FLAT) * MIC_TRIM_RANGE_DB / MIC_TRIM_FLAT; }
inline float micTrimGain(int setting) { return powf(10.0f, micTrimDb(setting) / 20.0f); }

// top/bottom: one sample from each mic; bottomGain from micTrimGain(). Sum and Difference halve, so they cannot overload.
inline float micMix(int mode, float top, float bottom, float bottomGain)
{
  const float b = bottom * bottomGain;
  switch (mode) {
    case MIC_TOP: return top;
    case MIC_BOTTOM: return b;
    case MIC_DIFF: return (top - b) * 0.5f;
    default: return (top + b) * 0.5f;
  }
}

}  // namespace dsp
