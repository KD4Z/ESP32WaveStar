#include "I2cBus.h"

namespace hw {

I2cBus::I2cBus(int sclPin, int sdaPin, int port)
{
  mx_ = xSemaphoreCreateMutex();
  i2c_master_bus_config_t cfg = {};
  cfg.clk_source = I2C_CLK_SRC_DEFAULT;
  cfg.i2c_port = (i2c_port_t)port;
  cfg.scl_io_num = (gpio_num_t)sclPin;
  cfg.sda_io_num = (gpio_num_t)sdaPin;
  cfg.glitch_ignore_cnt = 7;
  cfg.flags.enable_internal_pullup = true;
  if (i2c_new_master_bus(&cfg, &bus_) != ESP_OK) {
    bus_ = nullptr;
    Serial.printf("i2c: bus %d failed\n", port);
  }
}

i2c_master_dev_handle_t I2cBus::add(uint8_t addr, uint32_t speedHz)
{
  if (!bus_) return nullptr;
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = addr;
  cfg.scl_speed_hz = speedHz;
  i2c_master_dev_handle_t dev = nullptr;
  return i2c_master_bus_add_device(bus_, &cfg, &dev) == ESP_OK ? dev : nullptr;
}

bool I2cBus::write(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *buf, size_t len)
{
  if (!dev || len > 32) return false;
  uint8_t tmp[33];
  tmp[0] = reg;
  for (size_t i = 0; i < len; i++) tmp[i + 1] = buf[i];
  xSemaphoreTake(mx_, portMAX_DELAY);
  bool ok = i2c_master_bus_wait_all_done(bus_, 1000) == ESP_OK && i2c_master_transmit(dev, tmp, len + 1, 1000) == ESP_OK;
  xSemaphoreGive(mx_);
  return ok;
}

bool I2cBus::read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
  if (!dev) return false;
  xSemaphoreTake(mx_, portMAX_DELAY);
  bool ok = i2c_master_bus_wait_all_done(bus_, 1000) == ESP_OK && i2c_master_transmit_receive(dev, &reg, 1, buf, len, 1000) == ESP_OK;
  xSemaphoreGive(mx_);
  return ok;
}

bool I2cBus::writeRead(i2c_master_dev_handle_t dev, const uint8_t *cmd, size_t cmdLen, uint8_t *out, size_t outLen)
{
  if (!dev) return false;
  xSemaphoreTake(mx_, portMAX_DELAY);
  bool ok = i2c_master_bus_wait_all_done(bus_, 1000) == ESP_OK && i2c_master_transmit_receive(dev, cmd, cmdLen, out, outLen, 1000) == ESP_OK;
  xSemaphoreGive(mx_);
  return ok;
}

bool I2cBus::probe(uint8_t addr)
{
  xSemaphoreTake(mx_, portMAX_DELAY);
  bool ok = bus_ && i2c_master_probe(bus_, addr, 50) == ESP_OK;
  xSemaphoreGive(mx_);
  return ok;
}

}  // namespace hw
