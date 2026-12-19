#include "AudioIo.h"
#include "Pins.h"

namespace hw {

bool AudioIo::begin()
{
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.dma_desc_num = 6;     // 6 x 480 frames = 60 ms of buffering per direction
  chan.dma_frame_num = 480;
  chan.auto_clear = true;    // the DAC gets zeros when the task is late, not a repeat of the last buffer
  if (i2s_new_channel(&chan, &tx_, &rx_) != ESP_OK) {
    Serial.println("i2s: channel allocation failed");
    tx_ = rx_ = nullptr;
    return false;
  }
  i2s_std_config_t cfg = {};
  cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE);
  cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  cfg.gpio_cfg.mclk = (gpio_num_t)pins::I2S_MCLK;
  cfg.gpio_cfg.bclk = (gpio_num_t)pins::I2S_BCLK;
  cfg.gpio_cfg.ws = (gpio_num_t)pins::I2S_LRCK;
  cfg.gpio_cfg.dout = (gpio_num_t)pins::I2S_DOUT;
  cfg.gpio_cfg.din = (gpio_num_t)pins::I2S_DIN;
  bool ok = i2s_channel_init_std_mode(tx_, &cfg) == ESP_OK && i2s_channel_init_std_mode(rx_, &cfg) == ESP_OK;
  ok = ok && i2s_channel_enable(tx_) == ESP_OK && i2s_channel_enable(rx_) == ESP_OK;
  if (!ok) {
    Serial.println("i2s: init failed");
    return false;
  }
  return true;
}

int AudioIo::read(int16_t *stereo, int frames, int timeoutMs)
{
  size_t got = 0;
  if (i2s_channel_read(rx_, stereo, frames * 4, &got, timeoutMs) != ESP_OK) return (int)(got / 4);
  return (int)(got / 4);
}

int AudioIo::write(const int16_t *stereo, int frames, int timeoutMs)
{
  size_t put = 0;
  i2s_channel_write(tx_, stereo, frames * 4, &put, timeoutMs);
  return (int)(put / 4);
}

}  // namespace hw
