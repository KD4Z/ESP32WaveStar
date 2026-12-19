#pragma once
// Cell voltage, charge percentage and a charging guess for the Touch LCD 3.49.
//
// The cell is sensed through a resistor divider on one ADC1 pin (see pins::BATTERY_ADC and the board schematic). There is no
// charge-status line on this board, so "charging" is inferred from how the filtered voltage moves.
#include <Arduino.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_adc/adc_cali.h>

namespace hw {

class Battery {
public:
  // dividerRatio: cell volts per volt at the pin.
  bool begin(int gpio, float dividerRatio);

  // Take a burst of readings and advance the filters. Call every few seconds.
  void poll(uint32_t nowMs);

  float volts() const { return filtV_; }     // filtered cell voltage, 0 until the first good burst
  int percent() const;                       // 0..100 from the discharge curve; -1 if no reading yet
  bool charging() const { return charging_; }

private:
  float readOnceV();                         // one calibrated reading in cell volts, <= 0 on failure

  adc_oneshot_unit_handle_t unit_ = nullptr;
  adc_cali_handle_t cal_ = nullptr;
  adc_channel_t chan_ = ADC_CHANNEL_0;
  float ratio_ = 1.0f;
  float filtV_ = 0;
  bool charging_ = false;
  float trendRefV_ = 0;
  uint32_t trendRefMs_ = 0;
  bool trendArmed_ = false;
};

}  // namespace hw
