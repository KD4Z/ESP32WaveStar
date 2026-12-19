#pragma once
// G.711 mu-law, the baseline codec of AllStarLink (IAX2 format bit 0x04), 8 kHz mono, 1 byte per sample.
#include <stdint.h>
#include <stddef.h>

namespace dsp {

inline uint8_t ulawEncode(int16_t pcm)
{
  const int BIAS = 0x84, CLIP = 32635;
  int v = pcm;
  int sign = 0;
  if (v < 0) {
    v = -v;
    sign = 0x80;
  }
  if (v > CLIP) v = CLIP;
  v += BIAS;
  int exp = 7;
  for (int mask = 0x4000; (v & mask) == 0 && exp > 0; mask >>= 1) exp--;
  int mant = (v >> (exp + 3)) & 0x0F;
  return (uint8_t) ~(sign | (exp << 4) | mant);
}

inline int16_t ulawDecode(uint8_t u)
{
  u = (uint8_t)~u;
  int t = (((u & 0x0F) << 3) + 0x84) << ((u & 0x70) >> 4);
  t -= 0x84;
  return (int16_t)((u & 0x80) ? -t : t);
}

inline void ulawEncodeBlock(const int16_t *in, uint8_t *out, size_t n)
{
  for (size_t i = 0; i < n; i++) out[i] = ulawEncode(in[i]);
}

inline void ulawDecodeBlock(const uint8_t *in, int16_t *out, size_t n)
{
  for (size_t i = 0; i < n; i++) out[i] = ulawDecode(in[i]);
}

constexpr uint8_t ULAW_SILENCE = 0xFF;  // encodes 0

}  // namespace dsp
