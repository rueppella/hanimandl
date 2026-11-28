#pragma once

#include <Arduino.h>

// Feste Kennungen, damit ein Fingerzug ueber Frames demselben Element gehoert.
enum UiId : int {
  UI_NONE = 0,
  UI_MODE_SETUP = 1,
  UI_MODE_AUTO = 2,
  UI_MODE_HAND = 3,
  UI_START = 4,
  UI_STOP = 5,
  UI_OK = 6,
  UI_BACK = 7,
  UI_JAR_ON = 8,
  UI_JAR_OFF = 9,
  UI_TARA = 10,
  UI_TYPE = 11,
  UI_NEXT = 12,
  UI_RESET = 13,
  UI_SLIDER = 14,
  UI_ROW = 100,
  UI_PAD_0 = 220,
  UI_PAD_1 = 221,
  UI_PAD_2 = 222,
  UI_PAD_3 = 223,
  UI_PAD_4 = 224,
  UI_PAD_5 = 225,
  UI_PAD_6 = 226,
  UI_PAD_7 = 227,
  UI_PAD_8 = 228,
  UI_PAD_9 = 229,
  UI_PAD_SIGN = 230,
  UI_PAD_BACK = 231,
  UI_PAD_OK = 232,
  UI_PAD_CANCEL = 233
};

void ui_begin_frame(uint32_t layout);
void ui_end_frame();
void ui_clear_capture();

bool ui_button(int id, int x, int y, int w, int h, const char* label, bool selected, bool framed = false);
bool ui_slider(int id, int x, int y, int w, int h, int* value, int min_value, int max_value, int step);
bool ui_tapped();

void ui_text(int x, int y, const char* text, uint8_t size, uint16_t color);
void ui_progress(int x, int y, int w, int h, int filled, uint16_t track, uint16_t bar);
