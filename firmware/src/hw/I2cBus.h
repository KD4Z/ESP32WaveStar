#pragma once
// Thin wrapper over the ESP-IDF 5 I2C master driver (the bus is the one thing the codecs, the expander and the touch
// controller share). Calls are serialised with a mutex because the audio, UI and network tasks all end up here.
#include <Arduino.h>
#include <driver/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace hw {

class I2cBus {
 public:
  I2cBus(int sclPin, int sdaPin, int port);
  // Adds a 7-bit device; nullptr on failure.
  i2c_master_dev_handle_t add(uint8_t addr, uint32_t speedHz = 300000);
  bool write(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *buf, size_t len);
  bool write8(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value) { return write(dev, reg, &value, 1); }
  bool read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
  uint8_t read8(i2c_master_dev_handle_t dev, uint8_t reg)
  {
    uint8_t v = 0;
    read(dev, reg, &v, 1);
    return v;
  }
  // read-modify-write of the bits in mask
  bool update8(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t mask, uint8_t value)
  {
    return write8(dev, reg, (read8(dev, reg) & ~mask) | (value & mask));
  }
  // write a command, then read the answer in one transaction (the touch controller)
  bool writeRead(i2c_master_dev_handle_t dev, const uint8_t *cmd, size_t cmdLen, uint8_t *out, size_t outLen);
  bool probe(uint8_t addr);

 private:
  i2c_master_bus_handle_t bus_ = nullptr;
  SemaphoreHandle_t mx_;
};

}  // namespace hw
