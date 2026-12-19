#pragma once
// Single-producer single-consumer ring of 20 ms ulaw frames (160 bytes): audio task -> network task.
#include <atomic>
#include <stdint.h>
#include <string.h>

namespace dsp {

template <int N>
class FrameRing {
 public:
  static constexpr int FRAME = 160;
  bool push(const uint8_t *f)  // producer
  {
    uint32_t h = head_.load(std::memory_order_relaxed), t = tail_.load(std::memory_order_acquire);
    if (h - t >= (uint32_t)N) return false;
    memcpy(buf_[h % N], f, FRAME);
    head_.store(h + 1, std::memory_order_release);
    return true;
  }
  bool pop(uint8_t *f)  // consumer
  {
    uint32_t t = tail_.load(std::memory_order_relaxed), h = head_.load(std::memory_order_acquire);
    if (t == h) return false;
    memcpy(f, buf_[t % N], FRAME);
    tail_.store(t + 1, std::memory_order_release);
    return true;
  }
  int size() const { return (int)(head_.load() - tail_.load()); }
  void drain()  // consumer side
  {
    tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release);
  }

 private:
  uint8_t buf_[N][FRAME];
  std::atomic<uint32_t> head_{0}, tail_{0};
};

}  // namespace dsp
