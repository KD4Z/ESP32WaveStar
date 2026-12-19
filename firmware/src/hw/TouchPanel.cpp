#include "TouchPanel.h"
#include "Pins.h"
#include "TouchMap.h"

namespace hw {

bool TouchPanel::begin()
{
  static I2cBus bus(pins::TOUCH_SCL, pins::TOUCH_SDA, 1);
  bus_ = &bus;
  dev_ = bus.add(addr::TOUCH);
  if (!dev_) Serial.println("touch: controller not found");
  return dev_ != nullptr;
}

bool TouchPanel::read(int &x, int &y)
{
  if (!dev_) return false;
  static const uint8_t cmd[11] = { 0xb5, 0xab, 0xa5, 0x5a, 0x00, 0x00, 0x00, 0x0e, 0x00, 0x00, 0x00 };
  uint8_t buf[32] = {};
  if (!bus_->writeRead(dev_, cmd, sizeof(cmd), buf, sizeof(buf))) return false;
  if (!(buf[1] > 0 && buf[1] < 5)) return false;  // number of touch points
  memcpy(raw, buf, sizeof(raw));
  // The controller reports along the long edge first (0..639), then the short one (0..171), mirrored against the strip.
  int along = ((buf[2] & 0x0f) << 8) | buf[3];
  int across = ((buf[4] & 0x0f) << 8) | buf[5];
  rawAlong = along;
  rawAcross = across;
  touchToPixel(along, across, x, y);
  return true;
}

}  // namespace hw
