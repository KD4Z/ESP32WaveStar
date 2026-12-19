#include "Display.h"
#include "Pins.h"
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <driver/spi_master.h>
#include <esp_lcd_io_spi.h>
#include <esp_lcd_panel_io.h>
#include "ExternLib/axs15231b/esp_lcd_axs15231b.h"

namespace hw {

// Native panel is portrait: 172 wide, 640 tall; rows go out in chunks of this many native rows.
static constexpr int NATIVE_W = 172, CHUNK_ROWS = 32;
static constexpr uint32_t SPI_HZ = 40 * 1000 * 1000;
static constexpr int FLUSH_TIMEOUT_MS = 500, FLUSH_MAX_FAILS = 2;
static constexpr int BL_MIN_PCT = 5;
static constexpr int BL_OFF_DUTY = 256;
static constexpr int BL_DUTY_DIMMEST = 150;  // PWM duty (of 256, active low) at the dimmest lit level; above ~165 the LED driver is off

static bool onFlushDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *ctx)
{
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR((SemaphoreHandle_t)ctx, &woken);
  return woken == pdTRUE;
}

// V2 (PCB "Rev1.1") wires the panel's TE output to GPIO21, where V1 has the panel reset. With TE switched on the panel
// pulses that pin once a frame; only those pulses mean V2. On V1 the pull-up just keeps the reset released.
void Display::detectRevision()
{
  const int pin = pins::V1_LCD_RST;
  int edges = 0, last = digitalRead(pin);
  const uint32_t t0 = micros();
  while (micros() - t0 < 150000) {
    int v = digitalRead(pin);
    if (v != last) edges++;
    last = v;
  }
  v2_ = edges >= 6 && edges <= 80;
  Serial.printf("display: board %s (te edges %d)\n", v2_ ? "v2" : "v1", edges);
}

// V1 only: the panel reset is a plain GPIO. Release, hold low long enough for the controller to settle, release again.
void Display::pulseResetV1()
{
  const int pin = pins::V1_LCD_RST;
  struct Step { int level; int holdMs; };
  static const Step seq[] = { {1, 30}, {0, 250}, {1, 30} };
  pinMode(pin, OUTPUT);
  for (const Step &st : seq) {
    digitalWrite(pin, st.level);
    vTaskDelay(pdMS_TO_TICKS(st.holdMs));
  }
  pinMode(pin, INPUT_PULLUP);  // back to being the TE input line
}

// The LED driver dims on a 50 kHz, 8 bit PWM; start it fully off (active low: a duty of 256, i.e. 100 %, keeps the pin high).
void Display::startBacklightPwm(int gpio)
{
  ledc_timer_config_t t = {};
  t.speed_mode = LEDC_LOW_SPEED_MODE;
  t.timer_num = LEDC_TIMER_3;
  t.duty_resolution = LEDC_TIMER_8_BIT;
  t.freq_hz = 50000;
  t.clk_cfg = LEDC_USE_RC_FAST_CLK;
  ledc_timer_config(&t);

  ledc_channel_config_t c = {};
  c.speed_mode = LEDC_LOW_SPEED_MODE;
  c.channel = LEDC_CHANNEL_1;
  c.timer_sel = LEDC_TIMER_3;
  c.gpio_num = gpio;
  c.intr_type = LEDC_INTR_DISABLE;
  c.hpoint = 0;
  c.duty = BL_OFF_DUTY;
  ledc_channel_config(&c);
}

bool Display::begin(Expander &io)
{
  flushDone_ = xSemaphoreCreateCounting(2, 0);
  for (auto &b : dma_) b = (uint16_t *)heap_caps_malloc(NATIVE_W * CHUNK_ROWS * sizeof(uint16_t), MALLOC_CAP_DMA);
  if (!dma_[0] || !dma_[1]) {
    Serial.println("display: no DMA memory");
    return false;
  }
  pinMode(pins::V1_LCD_RST, INPUT_PULLUP);  // TE on V2; driven only once V1 is known

  spi_bus_config_t bus = {};
  bus.data0_io_num = pins::LCD_D0;
  bus.data1_io_num = pins::LCD_D1;
  bus.sclk_io_num = pins::LCD_SCK;
  bus.data2_io_num = pins::LCD_D2;
  bus.data3_io_num = pins::LCD_D3;
  bus.max_transfer_sz = NATIVE_W * CHUNK_ROWS * sizeof(uint16_t);
  ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO));

  esp_lcd_panel_io_handle_t panelIo = nullptr;
  esp_lcd_panel_io_spi_config_t ioCfg = {};
  ioCfg.cs_gpio_num = pins::LCD_CS;
  ioCfg.dc_gpio_num = -1;
  ioCfg.spi_mode = 3;
  ioCfg.pclk_hz = SPI_HZ;
  ioCfg.trans_queue_depth = 10;
  ioCfg.on_color_trans_done = onFlushDone;
  ioCfg.user_ctx = flushDone_;
  ioCfg.lcd_cmd_bits = 32;
  ioCfg.lcd_param_bits = 8;
  ioCfg.flags.quad_mode = true;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &ioCfg, &panelIo));

  static const uint8_t noParam[] = { 0x00 };
  static const axs15231b_lcd_init_cmd_t initCmds[] = {
    { 0x11, noParam, 0, 100 },  // sleep out
    { 0x29, noParam, 0, 100 },  // display on
    { 0x35, noParam, 1, 0 },    // tearing-effect output on, for detectRevision()
  };
  axs15231b_vendor_config_t vendor = {};
  vendor.flags.use_qspi_interface = 1;
  vendor.init_cmds = initCmds;
  vendor.init_cmds_size = sizeof(initCmds) / sizeof(initCmds[0]);

  esp_lcd_panel_dev_config_t cfg = {};
  cfg.reset_gpio_num = -1;
  cfg.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  cfg.bits_per_pixel = 16;
  cfg.vendor_config = &vendor;
  ESP_ERROR_CHECK(esp_lcd_new_panel_axs15231b(panelIo, &cfg, &panel_));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
  detectRevision();

  if (v2_) {
    // The reset is on the expander there and not needed; the backlight enable is.
    io.setOutput(exio::V2_BL_EN, true);
    io.makeOutput(exio::V2_BL_EN);
  } else {
    pulseResetV1();
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
  }

  startBacklightPwm(v2_ ? pins::V2_LCD_BL : pins::V1_LCD_BL);
  return true;
}

void Display::setBacklight(int pct)
{
  // Active low: duty 0 is full light, and the LED driver reaches zero current at a duty of about 165 of 256.
  int duty = BL_OFF_DUTY;
  if (pct > 0) {
    float t = (constrain(pct, BL_MIN_PCT, 100) - BL_MIN_PCT) / (100.0f - BL_MIN_PCT);
    duty = lroundf(BL_DUTY_DIMMEST * (1 - powf(t, 1.7f)));
  }
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, duty);
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

// Native panel pixel (nx, ny) shows: Landscape frame (x, y) = (ny, 171 - nx); Portrait frame (nx, ny); PortraitFlip frame
// (171 - nx, 639 - ny); LandscapeFlip frame (639 - ny, nx). Two DMA buffers take turns: the next chunk is rearranged into
// one while the other is still on its way to the panel, so the work hides behind the transfer.
void Display::push(const uint16_t *frame, Orient o)
{
  if (!panel_ || !frame) return;
  while (xSemaphoreTake(flushDone_, 0) == pdTRUE) {
  }  // stale "done" counts from a frame that was cut short
  int pending = 0;
  for (int r0 = 0, n = 0; r0 < WIDTH; r0 += CHUNK_ROWS, n++) {
    uint16_t *buf = dma_[n & 1];
    if (pending == 2) {
      if (!waitFlush()) return;
      pending--;
    }
    // the panel wants the high byte first
    switch (o) {
      case Orient::Landscape:
        for (int y = 0; y < HEIGHT; y++) {
          const uint16_t *src = frame + y * WIDTH + r0;
          uint16_t *dst = buf + (NATIVE_W - 1 - y);
          for (int i = 0; i < CHUNK_ROWS; i++) dst[i * NATIVE_W] = __builtin_bswap16(src[i]);
        }
        break;
      case Orient::LandscapeFlip:
        for (int nx = 0; nx < NATIVE_W; nx++) {
          const uint16_t *src = frame + nx * WIDTH + (WIDTH - 1 - r0);
          uint16_t *dst = buf + nx;
          for (int i = 0; i < CHUNK_ROWS; i++) dst[i * NATIVE_W] = __builtin_bswap16(src[-i]);
        }
        break;
      case Orient::Portrait:
        for (int i = 0; i < CHUNK_ROWS * NATIVE_W; i++) buf[i] = __builtin_bswap16(frame[r0 * NATIVE_W + i]);
        break;
      case Orient::PortraitFlip:
        for (int i = 0; i < CHUNK_ROWS; i++) {
          const uint16_t *src = frame + (WIDTH - 1 - (r0 + i)) * NATIVE_W + (NATIVE_W - 1);
          uint16_t *dst = buf + i * NATIVE_W;
          for (int nx = 0; nx < NATIVE_W; nx++) dst[nx] = __builtin_bswap16(src[-nx]);
        }
        break;
    }
    esp_lcd_panel_draw_bitmap(panel_, 0, r0, NATIVE_W, r0 + CHUNK_ROWS, buf);
    pending++;
  }
  while (pending-- > 0)
    if (!waitFlush()) return;
}

// A chunk is 11 KB over a 40 MHz quad bus: milliseconds. Waiting forever for a lost "done" would freeze the whole
// board, so give up, and after repeated failures restart.
bool Display::waitFlush()
{
  if (xSemaphoreTake(flushDone_, pdMS_TO_TICKS(FLUSH_TIMEOUT_MS)) == pdTRUE) {
    flushFails_ = 0;
    return true;
  }
  Serial.printf("display: flush timeout (%d)\n", ++flushFails_);
  if (flushFails_ >= FLUSH_MAX_FAILS) {
    Serial.println("display: stuck, restarting");
    delay(50);
    ESP.restart();
  }
  return false;
}

}  // namespace hw
