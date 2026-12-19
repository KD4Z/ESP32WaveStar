#include "Codecs.h"
#include "Pins.h"

namespace hw {

// ---------- ES8311 ----------

bool Es8311::begin(I2cBus &bus)
{
  bus_ = &bus;
  dev_ = bus.add(addr::ES8311);
  if (!dev_) return false;
  auto w = [&](uint8_t reg, uint8_t v) { return bus_->write8(dev_, reg, v); };
  auto r = [&](uint8_t reg) { return bus_->read8(dev_, reg); };
  bool ok = w(0x00, 0x1F);  // reset
  delay(20);
  ok &= w(0x00, 0x00);
  ok &= w(0x00, 0x80);  // power on
  ok &= w(0x01, 0x3F);  // all clocks
  ok &= w(0x06, r(0x06) & ~(1 << 5));
  // 12.288 MHz MCLK, 48 kHz: pre_div 1, x1, adc/dac div 1, single speed, LRCK 256, BCLK div 4, OSR 0x10
  ok &= w(0x02, r(0x02) & 0x07);
  ok &= w(0x03, 0x10);
  ok &= w(0x04, 0x10);
  ok &= w(0x05, 0x00);
  ok &= w(0x06, (r(0x06) & 0xE0) | 3);
  ok &= w(0x07, r(0x07) & 0xC0);
  ok &= w(0x08, 0xFF);
  ok &= w(0x09, r(0x09) | (3 << 2));  // 16 bit in
  ok &= w(0x0A, r(0x0A) | (3 << 2));  // 16 bit out
  ok &= w(0x0D, 0x01);                // analog power
  ok &= w(0x0E, 0x02);
  ok &= w(0x12, 0x00);                // DAC on
  ok &= w(0x13, 0x10);                // output driver
  ok &= w(0x1C, 0x6A);
  ok &= w(0x37, 0x08);                // DAC EQ bypass
  ok &= w(0x32, 80 * 256 / 100 - 1);  // DAC level: the volume control is digital, in the audio engine
  ok_ = ok;
  return ok;
}

void Es8311::mute(bool on)
{
  if (dev_) bus_->update8(dev_, 0x31, 0x60, on ? 0x60 : 0x00);
}

// ---------- ES7210 ----------
// Register sequence after Espressif's ES7210 driver (esp_codec_dev, Apache-2.0):
// slave mode, 12.288 MHz MCLK, 48 kHz, 16 bit I2S, MIC1 and MIC2 on.

namespace es7210 {
constexpr uint8_t R_RESET = 0x00, R_CLOCK_OFF = 0x01, R_MAINCLK = 0x02, R_POWER_DOWN = 0x06, R_OSR = 0x07, R_MODE = 0x08, R_TIME0 = 0x09,
                  R_TIME1 = 0x0A, R_SDP1 = 0x11, R_SDP2 = 0x12, R_HPF34_2 = 0x20, R_HPF34_1 = 0x21, R_HPF12_1 = 0x22, R_HPF12_2 = 0x23,
                  R_ANALOG = 0x40, R_BIAS12 = 0x41, R_BIAS34 = 0x42, R_GAIN1 = 0x43, R_POWER1 = 0x47, R_POWER12 = 0x4B, R_POWER34 = 0x4C;
}

bool Es7210::select()
{
  using namespace es7210;
  bool ok = true;
  for (int i = 0; i < 4; i++) ok &= upd(R_GAIN1 + i, 0x10, 0x00);
  ok &= bus_->write8(dev_, R_POWER12, 0xff);
  ok &= bus_->write8(dev_, R_POWER34, 0xff);
  ok &= upd(R_CLOCK_OFF, 0x0b, 0x00);
  ok &= bus_->write8(dev_, R_POWER12, 0x00);
  for (int i = 0; i < 2; i++) {  // MIC1, MIC2
    ok &= upd(R_GAIN1 + i, 0x10, 0x10);
    ok &= upd(R_GAIN1 + i, 0x0f, gain_);
  }
  ok &= bus_->write8(dev_, R_SDP2, 0x00);  // two slots, no TDM
  return ok;
}

bool Es7210::begin(I2cBus &bus)
{
  using namespace es7210;
  bus_ = &bus;
  dev_ = bus.add(addr::ES7210);
  if (!dev_) return false;
  auto w = [&](uint8_t reg, uint8_t v) { return bus_->write8(dev_, reg, v); };
  bool ok = w(R_RESET, 0xff);
  delay(5);
  ok &= w(R_RESET, 0x41);
  ok &= w(R_CLOCK_OFF, 0x3f);
  ok &= w(R_TIME0, 0x30);
  ok &= w(R_TIME1, 0x30);
  ok &= w(R_HPF12_2, 0x2a);
  ok &= w(R_HPF12_1, 0x0a);
  ok &= w(R_HPF34_2, 0x0a);
  ok &= w(R_HPF34_1, 0x2a);
  ok &= upd(R_MODE, 0x01, 0x00);  // slave: the ESP32 drives the clocks
  ok &= w(R_ANALOG, 0x43);
  ok &= w(R_BIAS12, 0x70);        // mic bias 2.87 V
  ok &= w(R_BIAS34, 0x70);
  ok &= w(R_OSR, 0x20);
  ok &= w(R_MAINCLK, 0xc1);       // 12.288 MHz / 48 kHz
  ok &= select();
  ok &= upd(R_SDP1, 0xe0, 0x60);  // 16 bit
  ok &= upd(R_SDP1, 0x03, 0x00);  // I2S format
  clockOff_ = bus_->read8(dev_, R_CLOCK_OFF);
  ok_ = ok;
  stop();                       // quiet until the first call
  return ok;
}

void Es7210::start()
{
  using namespace es7210;
  if (!ok_) return;
  bus_->write8(dev_, R_CLOCK_OFF, clockOff_);
  bus_->write8(dev_, R_POWER_DOWN, 0x00);
  bus_->write8(dev_, R_ANALOG, 0x43);
  for (int i = 0; i < 4; i++) bus_->write8(dev_, R_POWER1 + i, 0x08);
  select();
  bus_->write8(dev_, R_ANALOG, 0x43);
  bus_->write8(dev_, R_RESET, 0x71);
  bus_->write8(dev_, R_RESET, 0x41);
}

void Es7210::stop()
{
  using namespace es7210;
  if (!dev_) return;
  for (int i = 0; i < 4; i++) bus_->write8(dev_, R_POWER1 + i, 0xff);
  bus_->write8(dev_, R_POWER12, 0xff);
  bus_->write8(dev_, R_POWER34, 0xff);
  bus_->write8(dev_, R_ANALOG, 0xc0);
  bus_->write8(dev_, R_CLOCK_OFF, 0x7f);
  bus_->write8(dev_, R_POWER_DOWN, 0x07);
}

void Es7210::setGainStep(int step)
{
  gain_ = constrain(step, 0, 14);
  if (!ok_) return;
  upd(es7210::R_GAIN1, 0x0f, gain_);
  upd(es7210::R_GAIN1 + 1, 0x0f, gain_);
}

}  // namespace hw
