#include <Arduino.h>

#include "config.h"
#include "display.hpp"
#include "hw.hpp"

namespace {

int last_x = -1;
int last_y = -1;

void paint_touch(int x, int y) {
  auto& lcd = display_device();
  if (last_x >= 0) {
    lcd.fillCircle(last_x, last_y, 10, 0x1082);
  }
  lcd.fillCircle(x, y, 10, 0xFD20);
  last_x = x;
  last_y = y;

  lcd.fillRect(16, 210, 290, 90, 0x1082);
  lcd.setTextColor(0xFFFF);
  lcd.setTextSize(2);
  lcd.setCursor(16, 210);
  lcd.printf("Touch %3d , %3d", x, y);
  lcd.setCursor(16, 240);
  lcd.print(simulate_hw ? "simulate_hw: an" : "simulate_hw: aus");
  lcd.setCursor(16, 270);
  lcd.printf("Servo %d  HX711 %d/%d", PIN_SERVO, PIN_HX711_DT, PIN_HX711_SCK);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  display_begin();
  hw_begin();
  Serial.println("HaniMandl WT32-SC01, simulate_hw an");
}

void loop() {
  hw_poll();
  TouchState touch;
  if (display_read_touch(&touch) && touch.down) {
    paint_touch(touch.x, touch.y);
  }
  delay(15);
}
