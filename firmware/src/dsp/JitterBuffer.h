#pragma once
// Receive-side jitter buffer for 20 ms ulaw frames (160 bytes). The network task put()s frames as they arrive with the
// sender's IAX2 timestamp; the audio task pop()s exactly one frame every 20 ms.
//
//  - Frames are slotted by timestamp / 20 ms, so reordering is repaired and duplicates are dropped.
//  - Playout starts once `target` frames are queued (40..100 ms, adapting to the measured arrival jitter) and a missing
//    frame is reported as Concealed so the caller can fade instead of clicking.
//  - Between talk spurts nothing arrives: the buffer goes Idle and re-bases on the next frame, whatever its timestamp.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <mutex>

namespace dsp {

class JitterBuffer {
 public:
  static constexpr int FRAME_MS = 20;
  static constexpr int FRAME_BYTES = 160;
  static constexpr int SLOTS = 32;  // 640 ms of reordering window

  enum class Pop { Idle, Frame, Concealed };

  struct Stats {
    uint32_t received = 0;   // frames accepted
    uint32_t late = 0;       // arrived after their slot played
    uint32_t duplicate = 0;
    uint32_t concealed = 0;  // slots played as missing
    uint32_t underruns = 0;  // ran dry mid-spurt and rebuffered
    uint32_t resyncs = 0;    // timestamp jumped beyond the window
    float jitterMs = 0;      // smoothed interarrival jitter (RFC 3550 style)
    int targetFrames = 2;
  };

  void configure(int minFrames, int maxFrames)
  {
    std::lock_guard<std::mutex> g(mx_);
    min_ = minFrames < 1 ? 1 : minFrames;
    max_ = maxFrames < min_ ? min_ : (maxFrames > SLOTS / 2 ? SLOTS / 2 : maxFrames);
    target_ = min_;
  }

  void reset()
  {
    std::lock_guard<std::mutex> g(mx_);
    clearLocked();
    stats_ = Stats();
    stats_.targetFrames = target_ = min_;
  }

  // The remote side unkeyed: play what is queued, then go Idle instead of concealing.
  void endOfSpurt()
  {
    std::lock_guard<std::mutex> g(mx_);
    ending_ = true;
    if (!playing_ && depth_ > 0) playing_ = true;  // short spurt that never reached the target
  }

  void put(uint32_t tsMs, const uint8_t *data, size_t len, uint32_t nowMs)
  {
    std::lock_guard<std::mutex> g(mx_);
    for (size_t off = 0; off + FRAME_BYTES <= len; off += FRAME_BYTES) {
      putOne(tsMs + (uint32_t)(off / FRAME_BYTES) * FRAME_MS, data + off, nowMs);
    }
  }

  // Exactly one call per 20 ms. On Frame, out (FRAME_BYTES) holds the audio; otherwise it is left alone.
  Pop pop(uint8_t *out)
  {
    std::lock_guard<std::mutex> g(mx_);
    if (!playing_) {
      if (depth_ >= target_) startLocked();
      else return Pop::Idle;
    }
    Slot &s = slots_[next_ % SLOTS];
    if (s.full && s.idx == next_) {
      memcpy(out, s.data, FRAME_BYTES);
      s.full = false;
      depth_--;
      next_++;
      missRun_ = 0;
      return Pop::Frame;
    }
    // nothing for this slot
    if (depth_ == 0) {
      if (ending_) {  // clean end of the spurt
        playing_ = false;
        ending_ = false;
        return Pop::Idle;
      }
      if (++missRun_ > MAX_STARVE_FRAMES) {  // network stall: rebuffer
        playing_ = false;
        stats_.underruns++;
        return Pop::Idle;
      }
    }
    next_++;
    stats_.concealed++;
    return Pop::Concealed;
  }

  int depth() const
  {
    std::lock_guard<std::mutex> g(mx_);
    return depth_;
  }
  bool playing() const
  {
    std::lock_guard<std::mutex> g(mx_);
    return playing_;
  }
  Stats stats() const
  {
    std::lock_guard<std::mutex> g(mx_);
    Stats s = stats_;
    s.targetFrames = target_;
    return s;
  }

 private:
  static constexpr int MAX_STARVE_FRAMES = 6;  // 120 ms of nothing, then rebuffer

  struct Slot {
    bool full = false;
    uint32_t idx = 0;
    uint8_t data[FRAME_BYTES];
  };

  mutable std::mutex mx_;
  Slot slots_[SLOTS];
  int min_ = 2, max_ = 5, target_ = 2, depth_ = 0, missRun_ = 0;
  bool playing_ = false, ending_ = false, haveTransit_ = false;
  uint32_t next_ = 0, lastIdx_ = 0;
  int32_t lastTransit_ = 0;
  Stats stats_;

  void clearLocked()
  {
    for (auto &s : slots_) s.full = false;
    depth_ = 0;
    playing_ = ending_ = haveTransit_ = false;
    missRun_ = 0;
  }

  void startLocked()
  {
    playing_ = true;
    missRun_ = 0;
  }

  void updateJitter(uint32_t idx, uint32_t tsMs, uint32_t nowMs)
  {
    int32_t transit = (int32_t)(nowMs - tsMs);
    if (haveTransit_ && idx == lastIdx_ + 1) {
      float d = fabsf((float)(transit - lastTransit_));
      stats_.jitterMs += (d - stats_.jitterMs) / 16.0f;
    }
    lastTransit_ = transit;
    haveTransit_ = true;
    lastIdx_ = idx;
  }

  void putOne(uint32_t tsMs, const uint8_t *data, uint32_t nowMs)
  {
    uint32_t idx = (tsMs + FRAME_MS / 2) / FRAME_MS;
    updateJitter(idx, tsMs, nowMs);
    ending_ = false;
    if (!playing_) {
      if (depth_ == 0) {
        // new spurt: choose the depth for it from the jitter seen so far, then re-base
        int want = (int)ceilf(stats_.jitterMs * 2.5f / FRAME_MS) + 1;
        target_ = want < min_ ? min_ : (want > max_ ? max_ : want);
        next_ = idx;
      } else if (idx < next_ && next_ - idx < (uint32_t)SLOTS) {
        next_ = idx;  // reordered while still filling
      }
    } else if (idx < next_ && next_ - idx < 0x80000000u) {
      stats_.late++;
      if (target_ < max_) target_++;  // we were too shallow
      return;
    } else if (idx - next_ >= (uint32_t)SLOTS) {
      stats_.resyncs++;
      clearLocked();
      next_ = idx;
    }
    Slot &s = slots_[idx % SLOTS];
    if (s.full) {
      stats_.duplicate++;
      return;
    }
    s.full = true;
    s.idx = idx;
    memcpy(s.data, data, FRAME_BYTES);
    depth_++;
    stats_.received++;
  }
};

}  // namespace dsp
