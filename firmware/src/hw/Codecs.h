#pragma once
// The two audio codecs, both I2S slaves clocked by the ESP32 (12.288 MHz MCLK = 256 x 48 kHz, 16 bit):
//   ES8311  DAC + speaker driver   (I2C 0x18)   register sequence of the vendor/Espressif driver (esp_codec_dev, Apache-2.0)
//   ES7210  4-channel mic ADC      (I2C 0x40)   MIC1 and MIC2 are the two on-board mics; MIC3 listens to the speaker
//                                               amplifier and could serve as an echo reference later
// The I2S clocks must be running before begin().
#include "I2cBus.h"

namespace hw {

class Es8311 {
 public:
  bool begin(I2cBus &bus);
  bool ok() const { return ok_; }
  void mute(bool on);  // DAC mute: silent even with data on the bus

 private:
  I2cBus *bus_ = nullptr;
  i2c_master_dev_handle_t dev_ = nullptr;
  bool ok_ = false;
};

class Es7210 {
 public:
  bool begin(I2cBus &bus);
  bool ok() const { return ok_; }
  void start();                   // power the ADC and its clocks
  void stop();
  void setGainStep(int step);     // PGA 0..14 = 0, 3, ... 30, 33, 34.5, 36, 37.5 dB
  int gainStep() const { return gain_; }

 private:
  bool select();
  bool upd(uint8_t reg, uint8_t mask, uint8_t val) { return bus_->update8(dev_, reg, mask, val); }
  I2cBus *bus_ = nullptr;
  i2c_master_dev_handle_t dev_ = nullptr;
  bool ok_ = false;
  int gain_ = 8;  // 24 dB
  uint8_t clockOff_ = 0x3f;
};

}  // namespace hw
