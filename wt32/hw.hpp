#pragma once

#include <Arduino.h>

// Nicht in den Preferences. Beim Start aus, wenn die Waage antwortet,
// sonst an. Der Menueschalter gilt nur bis zum naechsten Neustart.
extern bool simulate_hw;

void hw_begin();
void hw_poll();
void hw_set_simulate(bool enabled);

void hw_valve_limits(int closed_angle, int open_angle);
void hw_servo_write(int angle);
int hw_servo_angle();

void hw_buzzer(uint8_t type);
bool hw_buzzer_active();

long hw_scale_grams(int samples);
bool hw_scale_present();
bool hw_scale_raw_ready(long* raw);
void hw_scale_apply(float factor, long offset);
bool hw_scale_tare();
bool hw_scale_calibrate(int known_grams, float* factor, long* offset);

void hw_jar_place(int absolute_grams);
void hw_jar_remove();
bool hw_jar_present();
