#include "ui.hpp"

#include "config.h"
#include "display.hpp"

namespace {

constexpr uint16_t COL_BG = 0x1082;
constexpr uint16_t COL_BTN = 0x2945;
constexpr uint16_t COL_ON = 0xFD20;
constexpr uint16_t COL_TEXT = 0xFFFF;
constexpr uint16_t COL_TEXT_ON = 0x0000;
constexpr uint16_t COL_TRACK = 0x4A69;

bool was_down = false;
bool pressed = false;
bool released = false;
int px = 0;
int py = 0;
int rx = 0;
int ry = 0;
int armed = UI_NONE;

bool inside(int x, int y, int w, int h, int tx, int ty) {
  return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

}  // namespace

void ui_clear_capture() { armed = UI_NONE; }

void ui_begin_frame() {
  TouchState touch;
  const bool down = display_read_touch(&touch) && touch.down;
  pressed = down && !was_down;
  released = !down && was_down;
  if (down) {
    px = touch.x;
    py = touch.y;
    if (pressed) {
      rx = px;
      ry = py;
    }
  }
  was_down = down;

  auto& lcd = display_device();
  lcd.fillScreen(COL_BG);
  lcd.setFont(nullptr);
  lcd.setTextSize(2);
  lcd.setTextColor(COL_TEXT);
}

void ui_end_frame() {
  if (released) {
    armed = UI_NONE;
  }
}

bool ui_tapped() { return pressed; }

void ui_text(int x, int y, const char* text, uint8_t size, uint16_t color) {
  auto& lcd = display_device();
  lcd.setTextSize(size);
  lcd.setTextColor(color);
  lcd.setCursor(x, y);
  lcd.print(text);
}

void ui_panel(int x, int y, int w, int h, uint16_t color) {
  display_device().fillRoundRect(x, y, w, h, 6, color);
}

bool ui_button(int id, int x, int y, int w, int h, const char* label, bool selected) {
  const bool click = released && armed == id && inside(x, y, w, h, px, py) && inside(x, y, w, h, rx, ry);
  if (pressed && inside(x, y, w, h, px, py) && armed == UI_NONE) {
    armed = id;
  }

  auto& lcd = display_device();
  const bool held = armed == id && was_down;
  const uint16_t fill = (selected || held) ? COL_ON : COL_BTN;
  lcd.fillRoundRect(x, y, w, h, 6, fill);
  lcd.setTextSize(2);
  lcd.setTextColor((selected || held) ? COL_TEXT_ON : COL_TEXT);
  const int tw = static_cast<int>(strlen(label)) * 12;
  int tx = x + (w - tw) / 2;
  if (tx < x + 4) {
    tx = x + 4;
  }
  lcd.setCursor(tx, y + (h - 16) / 2);
  lcd.print(label);
  return click;
}

bool ui_slider(int id, int x, int y, int w, int h, int* value, int min_value, int max_value, int step) {
  if (step < 1) {
    step = 1;
  }
  if (pressed && inside(x, y, w, h, px, py) && armed == UI_NONE) {
    armed = id;
  }

  bool changed = false;
  if (armed == id && was_down && max_value > min_value) {
    const int track_x = x + 8;
    const int track_w = w - 16;
    int rel = px - track_x;
    if (rel < 0) {
      rel = 0;
    }
    if (rel > track_w) {
      rel = track_w;
    }
    int next = min_value + (rel * (max_value - min_value)) / track_w;
    next = min_value + ((next - min_value) / step) * step;
    if (next < min_value) {
      next = min_value;
    }
    if (next > max_value) {
      next = max_value;
    }
    if (next != *value) {
      *value = next;
      changed = true;
    }
  }

  auto& lcd = display_device();
  const int track_x = x + 8;
  const int track_w = w - 16;
  const int track_y = y + h / 2 - 4;
  lcd.fillRoundRect(track_x, track_y, track_w, 8, 4, COL_TRACK);
  int span = max_value - min_value;
  if (span < 1) {
    span = 1;
  }
  int knob = track_x + ((*value - min_value) * track_w) / span;
  if (knob < track_x) {
    knob = track_x;
  }
  if (knob > track_x + track_w) {
    knob = track_x + track_w;
  }
  lcd.fillCircle(knob, y + h / 2, 12, COL_ON);
  return changed;
}
