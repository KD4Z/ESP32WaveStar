#pragma once
// QMI8658 6-axis IMU on the main I2C bus. Only the accelerometer is used: it tells which way is down.
#include "I2cBus.h"

namespace hw {

class Imu {
 public:
  bool begin(I2cBus &bus);
  // Acceleration in g along the sensor's x, y, z axes. False if the sensor is absent or the read fails.
  bool read(float &ax, float &ay, float &az);
  bool present() const { return dev_ != nullptr; }

 private:
  I2cBus *bus_ = nullptr;
  i2c_master_dev_handle_t dev_ = nullptr;
};

}  // namespace hw
