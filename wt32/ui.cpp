#include "ui.hpp"

#include <cstring>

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
uint32_t drawn_layout = 0xFFFFFFFF;

struct TextMark {
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  uint8_t size;
  uint16_t color;
  bool used;
  bool dirty;
  char text[40];
};

struct ButtonMark {
  int id;
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  uint8_t state;
  bool used;
  bool dirty;
  char label[40];
};

struct SliderMark {
  int id;
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  int value;
  bool used;
  bool dirty;
};

struct ProgressMark {
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  int filled;
  uint16_t track;
  uint16_t bar;
  bool valid;
  bool used;
  bool dirty;
};

TextMark texts[48];
ButtonMark buttons[48];
SliderMark sliders[4];
ProgressMark progress{};
int text_count = 0;
int button_count = 0;
int slider_count = 0;

bool inside(int x, int y, int w, int h, int tx, int ty) {
  return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

bool overlap(int x, int y, int w, int h, int x2, int y2, int w2, int h2) {
  return w > 0 && h > 0 && w2 > 0 && h2 > 0 && x < x2 + w2 && x + w > x2 && y < y2 + h2 && y + h > y2;
}

void dirty_overlaps(int x, int y, int w, int h) {
  for (int i = 0; i < text_count; ++i) {
    if (texts[i].used && overlap(x, y, w, h, texts[i].x, texts[i].y, texts[i].w, texts[i].h)) {
      texts[i].dirty = true;
    }
  }
  for (int i = 0; i < button_count; ++i) {
    if (buttons[i].used && overlap(x, y, w, h, buttons[i].x, buttons[i].y, buttons[i].w, buttons[i].h)) {
      buttons[i].dirty = true;
    }
  }
  for (int i = 0; i < slider_count; ++i) {
    if (sliders[i].used && overlap(x, y, w, h, sliders[i].x, sliders[i].y, sliders[i].w, sliders[i].h)) {
      sliders[i].dirty = true;
    }
  }
  if (progress.valid && progress.used &&
      overlap(x, y, w, h, progress.x, progress.y, progress.w, progress.h)) {
    progress.dirty = true;
  }
}

template <typename T>
void erase_unused(T* items, int& count) {
  for (int i = 0; i < count;) {
    if (items[i].used) {
      ++i;
      continue;
    }
    display_device().fillRect(items[i].x, items[i].y, items[i].w, items[i].h, COL_BG);
    dirty_overlaps(items[i].x, items[i].y, items[i].w, items[i].h);
    items[i] = items[count - 1];
    --count;
  }
}

void drop_stale() {
  erase_unused(texts, text_count);
  erase_unused(buttons, button_count);
  erase_unused(sliders, slider_count);
  if (progress.valid && !progress.used) {
    display_device().fillRect(progress.x, progress.y, progress.w, progress.h, COL_BG);
    dirty_overlaps(progress.x, progress.y, progress.w, progress.h);
    progress.valid = false;
  }
  for (int i = 0; i < text_count; ++i) {
    texts[i].used = false;
  }
  for (int i = 0; i < button_count; ++i) {
    buttons[i].used = false;
  }
  for (int i = 0; i < slider_count; ++i) {
    sliders[i].used = false;
  }
  if (progress.valid) {
    progress.used = false;
  }
}

void forget_all() {
  text_count = 0;
  button_count = 0;
  slider_count = 0;
  progress.valid = false;
}

}  // namespace

void ui_clear_capture() { armed = UI_NONE; }

void ui_begin_frame(uint32_t layout) {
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
  if (display_has_buffer() || layout != drawn_layout) {
    lcd.fillScreen(COL_BG);
    forget_all();
    drawn_layout = layout;
  } else {
    drop_stale();
  }
  lcd.setFont(nullptr);
  lcd.setTextSize(2);
  lcd.setTextColor(COL_TEXT);
}

void ui_end_frame() {
  if (released) {
    armed = UI_NONE;
  }
  display_flush();
}

bool ui_tapped() { return pressed; }

void ui_text(int x, int y, const char* text, uint8_t size, uint16_t color) {
  auto& lcd = display_device();
  const int w = static_cast<int>(strlen(text)) * 6 * size + 4;
  const int h = 8 * size;
  if (!display_has_buffer()) {
    for (int i = 0; i < text_count; ++i) {
      if (texts[i].x != x || texts[i].y != y) {
        continue;
      }
      texts[i].used = true;
      const bool same = !texts[i].dirty && texts[i].size == size && texts[i].color == color &&
                        strncmp(texts[i].text, text, sizeof(texts[i].text)) == 0;
      texts[i].dirty = false;
      if (same) {
        return;
      }
      const int cw = texts[i].w > w ? texts[i].w : w;
      const int ch = texts[i].h > h ? texts[i].h : h;
      lcd.fillRect(x, y, cw, ch, COL_BG);
      texts[i].w = static_cast<int16_t>(w);
      texts[i].h = static_cast<int16_t>(h);
      texts[i].size = size;
      texts[i].color = color;
      strncpy(texts[i].text, text, sizeof(texts[i].text) - 1);
      texts[i].text[sizeof(texts[i].text) - 1] = '\0';
      lcd.setTextSize(size);
      lcd.setTextColor(color);
      lcd.setCursor(x, y);
      lcd.print(text);
      return;
    }
    if (text_count < 48) {
      TextMark& mark = texts[text_count++];
      mark = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h),
              size, color, true, false, {}};
      strncpy(mark.text, text, sizeof(mark.text) - 1);
      mark.text[sizeof(mark.text) - 1] = '\0';
    }
  }
  lcd.setTextSize(size);
  lcd.setTextColor(color);
  lcd.setCursor(x, y);
  lcd.print(text);
}

void ui_progress(int x, int y, int w, int h, int filled, uint16_t track, uint16_t bar) {
  if (filled < 0) {
    filled = 0;
  }
  if (filled > w) {
    filled = w;
  }
  auto& lcd = display_device();
  if (!display_has_buffer()) {
    if (progress.valid && progress.x == x && progress.y == y && progress.w == w && progress.h == h &&
        progress.filled == filled && progress.track == track && progress.bar == bar && !progress.dirty) {
      progress.used = true;
      return;
    }
    progress = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h),
                filled, track, bar, true, true, false};
  }
  lcd.fillRoundRect(x, y, w, h, 4, track);
  if (filled > 0) {
    lcd.fillRoundRect(x, y, filled, h, 4, bar);
  }
}

bool ui_button(int id, int x, int y, int w, int h, const char* label, bool selected, bool framed) {
  const bool click = released && armed == id && inside(x, y, w, h, px, py) && inside(x, y, w, h, rx, ry);
  if (pressed && inside(x, y, w, h, px, py) && armed == UI_NONE) {
    armed = id;
  }

  auto& lcd = display_device();
  const bool held = armed == id && was_down;
  const uint8_t state = static_cast<uint8_t>((selected ? 1 : 0) | (held ? 2 : 0) | (framed ? 4 : 0));
  if (!display_has_buffer()) {
    for (int i = 0; i < button_count; ++i) {
      if (buttons[i].id != id) {
        continue;
      }
      buttons[i].used = true;
      const bool same = !buttons[i].dirty && buttons[i].x == x && buttons[i].y == y && buttons[i].w == w &&
                        buttons[i].h == h && buttons[i].state == state &&
                        strncmp(buttons[i].label, label, sizeof(buttons[i].label)) == 0;
      buttons[i].dirty = false;
      if (same) {
        return click;
      }
      buttons[i].x = static_cast<int16_t>(x);
      buttons[i].y = static_cast<int16_t>(y);
      buttons[i].w = static_cast<int16_t>(w);
      buttons[i].h = static_cast<int16_t>(h);
      buttons[i].state = state;
      strncpy(buttons[i].label, label, sizeof(buttons[i].label) - 1);
      buttons[i].label[sizeof(buttons[i].label) - 1] = '\0';
      break;
    }
    bool known = false;
    for (int i = 0; i < button_count; ++i) {
      if (buttons[i].id == id) {
        known = true;
        break;
      }
    }
    if (!known && button_count < 48) {
      ButtonMark& mark = buttons[button_count++];
      mark = {id, static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h),
              state, true, false, {}};
      strncpy(mark.label, label, sizeof(mark.label) - 1);
      mark.label[sizeof(mark.label) - 1] = '\0';
    }
  }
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
  if (framed) {
    lcd.drawRoundRect(x - 4, y - 4, w + 8, h + 8, 10, COL_TEXT);
    lcd.drawRoundRect(x - 3, y - 3, w + 6, h + 6, 9, COL_TEXT);
  }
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
  if (!display_has_buffer()) {
    for (int i = 0; i < slider_count; ++i) {
      if (sliders[i].id != id) {
        continue;
      }
      sliders[i].used = true;
      const bool same = !sliders[i].dirty && sliders[i].x == x && sliders[i].y == y && sliders[i].w == w &&
                        sliders[i].h == h && sliders[i].value == *value;
      sliders[i].dirty = false;
      if (same) {
        return changed;
      }
      lcd.fillRect(sliders[i].x, sliders[i].y, sliders[i].w, sliders[i].h, COL_BG);
      sliders[i].x = static_cast<int16_t>(x);
      sliders[i].y = static_cast<int16_t>(y);
      sliders[i].w = static_cast<int16_t>(w);
      sliders[i].h = static_cast<int16_t>(h);
      sliders[i].value = *value;
      break;
    }
    bool known = false;
    for (int i = 0; i < slider_count; ++i) {
      if (sliders[i].id == id) {
        known = true;
        break;
      }
    }
    if (!known && slider_count < 4) {
      sliders[slider_count++] = {id, static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w),
                                 static_cast<int16_t>(h), *value, true, false};
    }
  }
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
