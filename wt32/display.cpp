#include "display.hpp"

#include <Wire.h>

#include "config.h"

namespace {

Arduino_ESP32SPI bus(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_SCLK, PIN_LCD_MOSI, PIN_LCD_MISO);
Arduino_ST7796 panel(&bus, PIN_LCD_RST, 0, true, SCREEN_W, SCREEN_H);

constexpr uint8_t TOUCH_ADDR = 0x38;

void backlight_on() {
  ledcAttach(PIN_LCD_BL, 5000, 8);
  ledcWrite(PIN_LCD_BL, 220);
}

}  // namespace

Arduino_GFX& display_device() { return panel; }

void display_begin() {
  backlight_on();
  panel.begin(40000000);
  panel.invertDisplay(true);
  panel.fillScreen(0x1082);
  panel.setTextColor(0xFFFF);
  panel.setTextSize(3);
  panel.setCursor(16, 40);
  panel.print("HaniMandl");
  panel.setCursor(16, 80);
  panel.print("WT32-SC01");
  panel.setTextSize(2);
  panel.setCursor(16, 140);
  panel.print("Display und Touch aktiv");
  panel.setCursor(16, 170);
  panel.print("Tippen zeichnet einen Punkt");

  Wire1.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
  Wire1.setClock(400000);
}

bool display_read_touch(TouchState* touch) {
  touch->down = false;
  touch->x = 0;
  touch->y = 0;

  Wire1.beginTransmission(TOUCH_ADDR);
  Wire1.write(0x02);
  if (Wire1.endTransmission(false) != 0) {
    return false;
  }
  if (Wire1.requestFrom(TOUCH_ADDR, static_cast<uint8_t>(5)) != 5) {
    return false;
  }

  const uint8_t points = Wire1.read() & 0x0F;
  const uint8_t xh = Wire1.read();
  const uint8_t xl = Wire1.read();
  const uint8_t yh = Wire1.read();
  const uint8_t yl = Wire1.read();
  if (points == 0 || points > 2) {
    return false;
  }

  int x = ((xh & 0x0F) << 8) | xl;
  int y = ((yh & 0x0F) << 8) | yl;
  if (x >= SCREEN_W || y >= SCREEN_H) {
    return false;
  }
  touch->down = true;
  touch->x = x;
  touch->y = y;
  return true;
}
