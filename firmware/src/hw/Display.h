#pragma once
// The 3.49" 172x640 IPS panel (AXS15231B, QSPI) mounted as a 640x172 landscape strip, plus its PWM backlight.
// Frames are RGB565 little endian, row major, 640x172; push() rotates them into the native portrait panel.
#include <Arduino.h>
#include <esp_lcd_panel_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Expander.h"
#include "../ui/Orient.h"

namespace hw {

using ui::Orient;

class Display {
 public:
  static constexpr int WIDTH = 640, HEIGHT = 172;

  // Brings up the panel (and finds out whether this is a V1 or V2 board); the backlight stays dark until setBacklight().
  bool begin(Expander &io);
  // Sends a finished frame. Blocks for the SPI transfer (about 10 ms).
  // The frame is 640x172 for Landscape/LandscapeFlip and 172x640 for Portrait/PortraitFlip.
  void push(const uint16_t *frame, Orient o = Orient::Landscape);
  // 0 = off, 5..100 = lit. Brightness is perceptual (the curve spreads the dim end).
  void setBacklight(int pct);
  bool isV2() const { return v2_; }
  const char *revision() const { return v2_ ? "v2" : "v1"; }

 private:
  void detectRevision();
  void pulseResetV1();
  void startBacklightPwm(int gpio);
  bool waitFlush();
  bool v2_ = false;
  esp_lcd_panel_handle_t panel_ = nullptr;
  SemaphoreHandle_t flushDone_ = nullptr;
  uint16_t *dma_[2] = {};
  int flushFails_ = 0;
};

}  // namespace hw
