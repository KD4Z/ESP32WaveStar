#pragma once
// Waveshare ESP32-S3-Touch-LCD-3.49 pin and address map (V1 and V2/PCB "Rev1.1"), taken from the vendor schematics (docs in the Waveshare wiki).
namespace pins {

// Panel: AXS15231B over QSPI, native portrait 172x640, mounted as a 640x172 landscape strip
constexpr int LCD_CS = 9, LCD_SCK = 10, LCD_D0 = 11, LCD_D1 = 12, LCD_D2 = 13, LCD_D3 = 14;
constexpr int V1_LCD_RST = 21;  // on V2 this pin is the panel's TE output
constexpr int V1_LCD_BL = 8, V2_LCD_BL = 42;  // backlight PWM moved between the revisions

// Main I2C bus (RTC, TCA9554 expander, ES8311 DAC, ES7210 ADC) and touch I2C bus (AXS15231B)
constexpr int I2C_SCL = 48, I2C_SDA = 47;
constexpr int TOUCH_SCL = 18, TOUCH_SDA = 17;

// Audio: both codecs are slaves of the ESP32's I2S master
constexpr int I2S_MCLK = 7, I2S_BCLK = 15, I2S_LRCK = 46, I2S_DOUT = 45, I2S_DIN = 6;

constexpr int BOOT_BUTTON = 0;   // low while pressed
constexpr int PWR_BUTTON = 16;   // low while pressed
constexpr int BATTERY_ADC = 4;   // ADC1 channel 3

}  // namespace pins

namespace addr {
constexpr uint8_t QMI8658 = 0x6B, QMI8658_ALT = 0x6A, TCA9554 = 0x20, TOUCH = 0x3B, ES8311 = 0x18, ES7210 = 0x40, RTC_PCF85063 = 0x51;
}

// TCA9554 expander outputs
namespace exio {
constexpr int V2_BL_EN = 1;
constexpr int BATTERY_LATCH = 6;  // must stay high or the board switches itself off on battery power
constexpr int AMP_EN = 7;         // speaker amplifier
}
