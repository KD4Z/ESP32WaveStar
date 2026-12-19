#include "Expander.h"

namespace hw {

static constexpr uint8_t REG_OUTPUT = 0x01, REG_CONFIG = 0x03;

bool Expander::begin(I2cBus &bus)
{
  bus_ = &bus;
  dev_ = bus.add(addr::TCA9554);
  if (!dev_) {
    Serial.println("expander: TCA9554 not found");
    return false;
  }
  mx_ = xSemaphoreCreateMutex();
  // Level first, then make the pins outputs, so the battery latch never glitches low.
  setOutput(exio::BATTERY_LATCH, true);
  setOutput(exio::AMP_EN, false);
  makeOutput(exio::BATTERY_LATCH);
  makeOutput(exio::AMP_EN);
  return true;
}

void Expander::setOutput(int bit, bool high)
{
  if (!dev_) return;
  xSemaphoreTake(mx_, portMAX_DELAY);
  uint8_t v = 0xFF;  // if the read fails, do not pull the battery latch low
  bus_->read(dev_, REG_OUTPUT, &v, 1);
  v = high ? (v | (1 << bit)) : (v & ~(1 << bit));
  bus_->write8(dev_, REG_OUTPUT, v);
  xSemaphoreGive(mx_);
}

void Expander::makeOutput(int bit)
{
  if (!dev_) return;
  xSemaphoreTake(mx_, portMAX_DELAY);
  uint8_t cfg = 0xFF;
  bus_->read(dev_, REG_CONFIG, &cfg, 1);
  bus_->write8(dev_, REG_CONFIG, cfg & ~(1 << bit));
  xSemaphoreGive(mx_);
}

}  // namespace hw
