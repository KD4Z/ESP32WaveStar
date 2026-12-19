#pragma once
// TCA9554 8-bit I/O expander: the battery power latch (EXIO6), the speaker amplifier enable (EXIO7) and, on V2 boards, the
// backlight enable (EXIO1).
#include "I2cBus.h"
#include "Pins.h"

namespace hw {

class Expander {
 public:
  bool begin(I2cBus &bus);
  bool ok() const { return dev_ != nullptr; }
  void setOutput(int bit, bool high);  // read-modify-write, safe from any task
  void makeOutput(int bit);
  void setPowerLatch(bool closed) { setOutput(exio::BATTERY_LATCH, closed); }
  void setAmp(bool on) { setOutput(exio::AMP_EN, on); }

 private:
  I2cBus *bus_ = nullptr;
  i2c_master_dev_handle_t dev_ = nullptr;
  SemaphoreHandle_t mx_ = nullptr;
};

}  // namespace hw
