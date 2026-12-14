#include "hw.hpp"

#include <math.h>

#include <ESP32Servo.h>
#include <HX711.h>

#include "config.h"

bool simulate_hw = true;

namespace {

constexpr uint8_t BUZZER_SHORT = 1;
constexpr uint8_t BUZZER_LONG = 2;
constexpr uint8_t BUZZER_SUCCESS = 3;
constexpr uint8_t BUZZER_ERROR = 4;

HX711 scale;
Servo servo;

int valve_closed = 0;
int valve_open = 85;
int servo_angle = 0;
bool servo_attached = false;

bool scale_present = false;
float sim_grams = 0;
bool jar_present = false;
uint32_t last_poll_ms = 0;

struct BeepStep {
  uint16_t on_ms;
  uint16_t off_ms;
};

BeepStep beep_steps[6];
uint8_t beep_count = 0;
uint8_t beep_index = 0;
bool beep_on = false;
uint32_t beep_next_ms = 0;

void beep_clear() {
  beep_count = 0;
  beep_index = 0;
  beep_on = false;
  if (!simulate_hw) {
    digitalWrite(PIN_BUZZER, LOW);
  }
}

void beep_start(const BeepStep* steps, uint8_t count) {
  beep_clear();
  for (uint8_t i = 0; i < count && i < 6; ++i) {
    beep_steps[i] = steps[i];
  }
  beep_count = count;
  beep_index = 0;
  beep_on = true;
  beep_next_ms = millis() + steps[0].on_ms;
  if (!simulate_hw) {
    digitalWrite(PIN_BUZZER, HIGH);
  }
}

void beep_poll() {
  if (beep_count == 0) {
    return;
  }
  const uint32_t now = millis();
  if (static_cast<int32_t>(now - beep_next_ms) < 0) {
    return;
  }
  if (beep_on) {
    beep_on = false;
    if (!simulate_hw) {
      digitalWrite(PIN_BUZZER, LOW);
    }
    beep_next_ms = now + beep_steps[beep_index].off_ms;
    return;
  }
  ++beep_index;
  if (beep_index >= beep_count) {
    beep_clear();
    return;
  }
  beep_on = true;
  beep_next_ms = now + beep_steps[beep_index].on_ms;
  if (!simulate_hw) {
    digitalWrite(PIN_BUZZER, HIGH);
  }
}

// Der HX711 haelt den Datenpin niedrig, sobald ein Messwert bereit ist.
// Der Pull-up laesst einen offenen Pin hoch, damit er nicht wie "bereit" aussieht.
// begin() darf erst danach laufen: ohne Chip wartet die Bibliothek sonst endlos.
bool probe_scale() {
  pinMode(PIN_HX711_SCK, OUTPUT);
  digitalWrite(PIN_HX711_SCK, LOW);
  pinMode(PIN_HX711_DT, INPUT_PULLUP);
  const uint32_t start = millis();
  while (static_cast<int32_t>(millis() - start) < 800) {
    if (digitalRead(PIN_HX711_DT) == LOW) {
      delay(2);
      if (digitalRead(PIN_HX711_DT) == LOW) {
        return true;
      }
    }
    delay(5);
  }
  return false;
}

void attach_scale() {
  scale_present = probe_scale();
  if (!scale_present) {
    return;
  }
  scale.begin(PIN_HX711_DT, PIN_HX711_SCK);
  scale.power_up();
}

void attach_real() {
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);

  ESP32PWM::allocateTimer(0);
  servo.setPeriodHertz(50);
  servo.attach(PIN_SERVO, SERVO_PULSE_MIN, SERVO_PULSE_MAX);
  servo_attached = true;
  const int physical = QUETSCHHAHN_LINKS ? (180 - servo_angle) : servo_angle;
  servo.write(physical);

  attach_scale();
}

void detach_real() {
  if (servo_attached) {
    servo.detach();
    servo_attached = false;
  }
  digitalWrite(PIN_BUZZER, LOW);
  scale_present = false;
}

}  // namespace

void hw_begin() {
  last_poll_ms = millis();
  servo_angle = valve_closed;
  simulate_hw = !probe_scale();
  if (!simulate_hw) {
    attach_real();
  }
}

void hw_set_simulate(bool enabled) {
  if (simulate_hw == enabled) {
    return;
  }
  if (enabled) {
    detach_real();
    simulate_hw = true;
    return;
  }
  simulate_hw = false;
  attach_real();
}

void hw_valve_limits(int closed_angle, int open_angle) {
  valve_closed = closed_angle;
  valve_open = open_angle;
}

void hw_servo_write(int angle) {
  if (angle < 0) {
    angle = 0;
  }
  if (angle > 180) {
    angle = 180;
  }
  servo_angle = angle;
  if (!simulate_hw && servo_attached) {
    const int physical = QUETSCHHAHN_LINKS ? (180 - angle) : angle;
    servo.write(physical);
  }
}

int hw_servo_angle() { return servo_angle; }

void hw_buzzer(uint8_t type) {
  const BeepStep short_beep[] = {{100, 40}};
  const BeepStep long_beep[] = {{500, 40}};
  const BeepStep success[] = {{100, 100}, {100, 100}, {100, 40}};
  const BeepStep error[] = {{1500, 40}};
  switch (type) {
    case BUZZER_SHORT:
      beep_start(short_beep, 1);
      break;
    case BUZZER_LONG:
      beep_start(long_beep, 1);
      break;
    case BUZZER_SUCCESS:
      beep_start(success, 3);
      break;
    case BUZZER_ERROR:
      beep_start(error, 1);
      break;
    default:
      break;
  }
}

bool hw_buzzer_active() { return beep_count != 0; }

long hw_scale_grams(int samples) {
  if (simulate_hw) {
    (void)samples;
    return lroundf(sim_grams);
  }
  if (!scale_present) {
    return 0;
  }
  const int reads = samples < 1 ? 1 : samples;
  return lroundf(scale.get_units(reads));
}

bool hw_scale_present() { return simulate_hw || scale_present; }

bool hw_scale_raw_ready(long* raw) {
  if (!raw || simulate_hw || !scale_present || !scale.is_ready()) return false;
  *raw = scale.read();
  return true;
}

void hw_scale_apply(float factor, long offset) {
  if (simulate_hw || !scale_present || factor == 0.0f) {
    return;
  }
  scale.set_scale(factor);
  scale.set_offset(offset);
}

bool hw_scale_tare() {
  if (simulate_hw || !scale_present) {
    return false;
  }
  scale.set_scale();
  scale.tare(10);
  return true;
}

bool hw_scale_calibrate(int known_grams, float* factor, long* offset) {
  if (simulate_hw || !scale_present || known_grams <= 0 || factor == nullptr || offset == nullptr) {
    return false;
  }
  const float raw = scale.get_units(10);
  if (raw == 0.0f) {
    return false;
  }
  *factor = raw / static_cast<float>(known_grams);
  scale.set_scale(*factor);
  *offset = scale.get_offset();
  return true;
}

void hw_jar_place(int absolute_grams) {
  if (absolute_grams < 0) {
    absolute_grams = 0;
  }
  sim_grams = static_cast<float>(absolute_grams);
  jar_present = true;
}

void hw_jar_remove() {
  sim_grams = 0;
  jar_present = false;
}

bool hw_jar_present() { return jar_present; }

void hw_poll() {
  const uint32_t now = millis();
  float dt = (now - last_poll_ms) / 1000.0f;
  last_poll_ms = now;
  if (dt < 0.0f || dt > 0.25f) {
    dt = 0.0f;
  }
  beep_poll();

  // Simulierter Honigfluss: nur mit Glas auf der Waage und geoeffnetem Hahn.
  // Bei vollem Winkel etwa SIM_FLOW_GPS, dazwischen linear.
  if (simulate_hw && jar_present && valve_open > valve_closed && servo_angle > valve_closed) {
    float span = static_cast<float>(servo_angle - valve_closed) / static_cast<float>(valve_open - valve_closed);
    if (span > 1.0f) {
      span = 1.0f;
    }
    sim_grams += SIM_FLOW_GPS * span * dt;
    if (sim_grams > SIM_WEIGHT_MAX_G) {
      sim_grams = SIM_WEIGHT_MAX_G;
    }
  }
}
