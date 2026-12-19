#include "Imu.h"
#include "Pins.h"

namespace hw {

namespace {
constexpr uint8_t REG_WHO_AM_I = 0x00, REG_CTRL1 = 0x02, REG_CTRL2 = 0x03, REG_CTRL7 = 0x08, REG_AX_L = 0x35;
constexpr uint8_t WHO_AM_I_VALUE = 0x05;
}  // namespace

bool Imu::begin(I2cBus &bus)
{
  bus_ = &bus;
  const uint8_t addrs[2] = { addr::QMI8658, addr::QMI8658_ALT };
  for (uint8_t a : addrs) {
    if (!bus.probe(a)) continue;
    i2c_master_dev_handle_t d = bus.add(a);
    if (d && bus.read8(d, REG_WHO_AM_I) == WHO_AM_I_VALUE) {
      dev_ = d;
      break;
    }
  }
  if (!dev_) {
    Serial.println("imu: QMI8658 not found");
    return false;
  }
  bus.write8(dev_, REG_CTRL1, 0x40);  // register address auto-increment, sensor on
  bus.write8(dev_, REG_CTRL2, 0x06);  // accelerometer +-2 g, 125 Hz
  bus.write8(dev_, REG_CTRL7, 0x01);  // accelerometer enabled
  return true;
}

bool Imu::read(float &ax, float &ay, float &az)
{
  if (!dev_) return false;
  uint8_t b[6];
  if (!bus_->read(dev_, REG_AX_L, b, sizeof(b))) return false;
  const float k = 1.0f / 16384.0f;  // LSB per g at +-2 g
  ax = (int16_t)(b[0] | (b[1] << 8)) * k;
  ay = (int16_t)(b[2] | (b[3] << 8)) * k;
  az = (int16_t)(b[4] | (b[5] << 8)) * k;
  return true;
}

}  // namespace hw
