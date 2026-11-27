#include "display.hpp"

#include <Wire.h>

#include "config.h"

namespace {

class PSRAMCanvas : public Arduino_Canvas {
 public:
  PSRAMCanvas(int16_t w, int16_t h, Arduino_G* output) : Arduino_Canvas(w, h, output) {}

  bool begin(int32_t speed = GFX_NOT_DEFINED) override {
    if (psramFound() && _framebuffer == nullptr) {
      const size_t bytes = static_cast<size_t>(width()) * static_cast<size_t>(height()) * 2;
      _framebuffer = static_cast<uint16_t*>(ps_malloc(bytes));
    }
    return Arduino_Canvas::begin(speed);
  }
};

Arduino_ESP32SPI bus(PIN_LCD_DC, PIN_LCD_CS, PIN_LCD_SCLK, PIN_LCD_MOSI, PIN_LCD_MISO);
Arduino_ST7796 panel(&bus, PIN_LCD_RST, 0, true, SCREEN_W, SCREEN_H);
PSRAMCanvas canvas(SCREEN_W, SCREEN_H, &panel);
bool canvas_ok = false;

constexpr uint8_t TOUCH_ADDR = 0x38;

void backlight_on() {
  ledcAttach(PIN_LCD_BL, 5000, 8);
  ledcWrite(PIN_LCD_BL, 220);
}

}  // namespace

Arduino_GFX& display_device() {
  return canvas_ok ? static_cast<Arduino_GFX&>(canvas) : static_cast<Arduino_GFX&>(panel);
}

void display_begin() {
  backlight_on();
  Serial.printf("PSRAM %s, %u Bytes\n", psramFound() ? "da" : "fehlt", ESP.getPsramSize());
  canvas_ok = canvas.begin(40000000);
  panel.invertDisplay(true);
  if (!canvas_ok) {
    panel.fillScreen(0x1082);
    Serial.println("Kein Bildpuffer");
  } else {
    Serial.printf("Bildpuffer bereit, PSRAM frei %u\n", ESP.getFreePsram());
  }
  display_device().setTextColor(0xFFFF);
  display_device().setTextSize(2);
  Wire1.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
  Wire1.setClock(400000);
}

void display_flush() {
  if (canvas_ok) {
    canvas.flush();
  }
}

bool display_has_buffer() { return canvas_ok; }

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
