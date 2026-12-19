#pragma once
// Full-duplex I2S at 48 kHz / 16 bit stereo, ESP32 as master (MCLK 12.288 MHz), shared by the DAC (ES8311, TX) and the mic
// ADC (ES7210, RX). Both directions run off the same clock, so a read and a write of the same size take the same time:
// the audio task is paced by the I2S itself.
#include <Arduino.h>
#include <driver/i2s_std.h>

namespace hw {

class AudioIo {
 public:
  static constexpr int RATE = 48000;
  bool begin();
  // Blocking; frames are stereo interleaved int16. Return the number of frames moved.
  int read(int16_t *stereo, int frames, int timeoutMs = 100);
  int write(const int16_t *stereo, int frames, int timeoutMs = 100);
  bool ok() const { return tx_ && rx_; }

 private:
  i2s_chan_handle_t tx_ = nullptr, rx_ = nullptr;
};

}  // namespace hw
