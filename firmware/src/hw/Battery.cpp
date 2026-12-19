#include "Battery.h"

#include <algorithm>
#include <esp_log.h>

namespace hw {

namespace {

constexpr const char *TAG = "battery";

constexpr int BURST = 9;                 // readings per poll; the median is used, so a radio-burst dip is ignored
constexpr float FILTER_GAIN = 0.1f;      // at one poll per few seconds this is a time constant of about a minute
constexpr uint32_t TREND_WINDOW_MS = 120000;
constexpr float TREND_DELTA_V = 0.02f;   // movement over a window that counts as charging (up) or discharging (down)
constexpr float PLATEAU_V = 4.18f;       // a cell only rests this high while a charger is holding it

// Open-circuit cell volts to percent, measured for a typical 3.7 V Li-ion pouch cell. Highest voltage first.
struct CurvePoint { float volts; float pct; };
constexpr CurvePoint kCurve[] = {
  {4.15f, 100}, {4.05f, 90}, {3.97f, 80}, {3.90f, 70}, {3.84f, 60}, {3.80f, 50},
  {3.77f, 40},  {3.74f, 30}, {3.70f, 20}, {3.64f, 10}, {3.30f, 0},
};
constexpr int kCurveLen = sizeof(kCurve) / sizeof(kCurve[0]);

float curvePct(float v)
{
  if (v >= kCurve[0].volts) return 100;
  for (int i = 1; i < kCurveLen; i++) {
    if (v >= kCurve[i].volts) {
      const CurvePoint &hi = kCurve[i - 1], &lo = kCurve[i];
      return lo.pct + (v - lo.volts) / (hi.volts - lo.volts) * (hi.pct - lo.pct);
    }
  }
  return 0;
}

}  // namespace

bool Battery::begin(int gpio, float dividerRatio)
{
  ratio_ = dividerRatio;

  adc_unit_t unitId;
  if (adc_oneshot_io_to_channel(gpio, &unitId, &chan_) != ESP_OK || unitId != ADC_UNIT_1) {
    ESP_LOGE(TAG, "GPIO %d is not an ADC1 pin", gpio);
    return false;
  }

  adc_oneshot_unit_init_cfg_t unitCfg = {};
  unitCfg.unit_id = unitId;
  if (adc_oneshot_new_unit(&unitCfg, &unit_) != ESP_OK) return false;

  adc_oneshot_chan_cfg_t chanCfg = {};
  chanCfg.atten = ADC_ATTEN_DB_12;
  chanCfg.bitwidth = ADC_BITWIDTH_12;
  if (adc_oneshot_config_channel(unit_, chan_, &chanCfg) != ESP_OK) return false;

  adc_cali_curve_fitting_config_t calCfg = {};
  calCfg.unit_id = unitId;
  calCfg.chan = chan_;
  calCfg.atten = chanCfg.atten;
  calCfg.bitwidth = chanCfg.bitwidth;
  if (adc_cali_create_scheme_curve_fitting(&calCfg, &cal_) != ESP_OK) {
    ESP_LOGW(TAG, "no ADC calibration; readings will be uncorrected");
    cal_ = nullptr;
  }
  return true;
}

float Battery::readOnceV()
{
  if (!unit_) return 0;
  int raw = 0;
  if (adc_oneshot_read(unit_, chan_, &raw) != ESP_OK) return 0;
  int mv = raw * 3100 / 4095;  // rough fallback scale if there is no calibration
  if (cal_) adc_cali_raw_to_voltage(cal_, raw, &mv);
  return mv * 0.001f * ratio_;
}

void Battery::poll(uint32_t nowMs)
{
  float burst[BURST];
  int n = 0;
  for (int i = 0; i < BURST; i++) {
    float v = readOnceV();
    if (v > 0) burst[n++] = v;
  }
  if (n == 0) return;
  std::sort(burst, burst + n);
  const float median = burst[n / 2];

  filtV_ = filtV_ > 0 ? filtV_ + FILTER_GAIN * (median - filtV_) : median;

  // Charging is a guess: voltage that has climbed over the window means a charger is attached, one that has fallen means it
  // is not. The verdict is held between windows so the icon does not flicker.
  if (!trendArmed_) {
    trendArmed_ = true;
    trendRefV_ = filtV_;
    trendRefMs_ = nowMs;
  } else if (nowMs - trendRefMs_ >= TREND_WINDOW_MS) {
    const float moved = filtV_ - trendRefV_;
    if (moved >= TREND_DELTA_V) charging_ = true;
    else if (moved <= -TREND_DELTA_V) charging_ = false;
    trendRefV_ = filtV_;
    trendRefMs_ = nowMs;
  }
  if (filtV_ >= PLATEAU_V) charging_ = true;
}

int Battery::percent() const
{
  if (filtV_ <= 0) return -1;
  return (int)(curvePct(filtV_) + 0.5f);
}

}  // namespace hw
