#pragma once

#include <Arduino.h>
#include <Arduino_GFX_Library.h>

struct TouchState {
  bool down;
  int x;
  int y;
};

Arduino_GFX& display_device();
void display_begin();
void display_flush();
bool display_has_buffer();
bool display_read_touch(TouchState* touch);
