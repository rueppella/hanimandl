#include "app.hpp"

#include <Preferences.h>
#include <stdio.h>

#include "config.h"
#include "display.hpp"
#include "hw.hpp"
#include "ui.hpp"

namespace {

enum class Page { Boot, Hand, Auto, Menu, Tara, Cal, Korrektur, Fuell, AutoSet, Servo, Param, Counter, Trip, Clear };

struct Glass {
  int weight;
  int type;
  int tara;
  int trip;
  int count;
};

constexpr int kMaxWeight = 1000;
constexpr float kFineDose = 60.0f;
constexpr uint16_t COL_TEXT = 0xFFFF;
constexpr uint16_t COL_DIM = 0xBDF7;
constexpr uint16_t COL_AMBER = 0xFD20;
constexpr uint16_t COL_OK = 0x07E0;

const char* kTypes[] = {"DIB", "TOF", "DEE"};
const int kDefaultWeight[] = {125, 250, 250, 500, 500};
const int kDefaultType[] = {0, 1, 2, 1, 0};

Page page = Page::Boot;
Glass glasses[5];
int glass_index = 3;
int korrektur = 0;
int autostart = 0;
int autokorrektur = 0;
int kulanz = 5;
int winkel_min = 0;
int winkel_max = 85;
int winkel_fein = 35;
int buzzermode = 0;
int kali_gewicht = 500;
int setup_modern = 1;
int glastoleranz = 20;
float faktor = 0;
long gewicht_leer = 0;
int oeffnung = 50;
int tara_hand = 0;
int tara_glas = 0;
int servo_aktiv = 0;
int auto_aktiv = 0;
int winkel = 0;
int autokorrektur_gr = 0;
int gewicht_vorher = 0;
int sammler_num = 5;
bool gezaehlt = true;
bool start_pending = false;
uint32_t start_ms = 0;
uint32_t boot_ms = 0;
int slider_field = 0;
int cal_step = 0;
int counter_step = 0;
bool counter_trip = false;
long checksum = 0;
long absolute_g = 0;
char line[64];

struct Snap {
  int korrektur;
  int winkel_min;
  int winkel_fein;
  int winkel_max;
  int autostart;
  int autokorrektur;
  int kulanz;
  int glastoleranz;
  int buzzermode;
  int setup_modern;
  int weights[5];
  int types[5];
  int glass_index;
  bool livesetup;
} snap;

bool livesetup = false;
int edit_step = 25;
int edit_for = -1;
Preferences preferences;

int iabs(int value) { return value < 0 ? -value : value; }

int step2weight(int step) {
  int sum = 0;
  if (step > 210) {
    sum += (step - 210) * 1000;
    step = 210;
  }
  if (step > 200) {
    sum += (step - 200) * 500;
    step = 200;
  }
  if (step > 160) {
    sum += (step - 160) * 100;
    step = 160;
  }
  if (step > 140) {
    sum += (step - 140) * 25;
    step = 140;
  }
  if (step > 50) {
    sum += (step - 50) * 5;
    step = 50;
  }
  return sum + step;
}

int weight2step(int sum) {
  int step = 0;
  if (sum > 10000) {
    step += (sum - 10000) / 1000;
    sum = 10000;
  }
  if (sum > 5000) {
    step += (sum - 5000) / 500;
    sum = 5000;
  }
  if (sum > 1000) {
    step += (sum - 1000) / 100;
    sum = 1000;
  }
  if (sum > 500) {
    step += (sum - 500) / 25;
    sum = 500;
  }
  if (sum > 50) {
    step += (sum - 50) / 5;
    sum = 50;
  }
  return step + sum;
}

void buzz(uint8_t type) {
  if (buzzermode) {
    hw_buzzer(type);
  }
}

long make_checksum() {
  long sum = static_cast<long>(faktor * 1000.0f) + glass_index + gewicht_leer + korrektur + autostart + autokorrektur +
             winkel_min + winkel_max + winkel_fein + kulanz + buzzermode + kali_gewicht + setup_modern + glastoleranz +
             oeffnung;
  for (int i = 0; i < 5; ++i) {
    sum += glasses[i].weight + glasses[i].type + glasses[i].tara + glasses[i].trip + glasses[i].count;
  }
  return sum;
}

void prefs_load() {
  preferences.begin("EEPROM", false);
  faktor = preferences.getFloat("faktor", 0.0f);
  oeffnung = static_cast<int>(preferences.getUInt("pos", 50));
  gewicht_leer = static_cast<long>(preferences.getUInt("gewicht_leer", 0));
  korrektur = preferences.getInt("korrektur", 0);
  autostart = static_cast<int>(preferences.getUInt("autostart", 0));
  autokorrektur = static_cast<int>(preferences.getUInt("autokorrektur", 0));
  kulanz = static_cast<int>(preferences.getUInt("kulanz_gr", 5));
  glass_index = static_cast<int>(preferences.getUInt("fmenge_index", 3));
  winkel_min = static_cast<int>(preferences.getUInt("winkel_min", 0));
  winkel_max = static_cast<int>(preferences.getUInt("winkel_max", 85));
  winkel_fein = static_cast<int>(preferences.getUInt("winkel_fein", 35));
  buzzermode = static_cast<int>(preferences.getUInt("buzzermode", 0));
  kali_gewicht = static_cast<int>(preferences.getUInt("kali_gewicht", 500));
  setup_modern = static_cast<int>(preferences.getUInt("setup_modern", 1));
  glastoleranz = static_cast<int>(preferences.getUInt("glastoleranz", 20));
  for (int i = 0; i < 5; ++i) {
    snprintf(line, sizeof(line), "Gewicht%d", i);
    glasses[i].weight = preferences.getInt(line, kDefaultWeight[i]);
    snprintf(line, sizeof(line), "GlasTyp%d", i);
    glasses[i].type = preferences.getInt(line, kDefaultType[i]);
    snprintf(line, sizeof(line), "Tara%d", i);
    glasses[i].tara = preferences.getInt(line, -9999);
    snprintf(line, sizeof(line), "TripCount%d", i);
    glasses[i].trip = preferences.getInt(line, 0);
    snprintf(line, sizeof(line), "Count%d", i);
    glasses[i].count = preferences.getInt(line, 0);
    if (glasses[i].type < 0 || glasses[i].type > 2) {
      glasses[i].type = 0;
    }
  }
  preferences.end();

  if (glass_index < 0 || glass_index > 4) {
    glass_index = 3;
  }
  if (oeffnung < 0) {
    oeffnung = 0;
  }
  if (oeffnung > 100) {
    oeffnung = 100;
  }
  if (korrektur < -90) {
    korrektur = -90;
  }
  if (korrektur > 20) {
    korrektur = 20;
  }
  if (winkel_min < 0) {
    winkel_min = 0;
  }
  if (winkel_max > 180) {
    winkel_max = 180;
  }
  if (winkel_fein < winkel_min) {
    winkel_fein = winkel_min;
  }
  if (winkel_max < winkel_fein) {
    winkel_max = winkel_fein;
  }
  checksum = make_checksum();
}

void prefs_save() {
  const long next = make_checksum();
  if (next == checksum) {
    return;
  }
  preferences.begin("EEPROM", false);
  preferences.putFloat("faktor", faktor);
  preferences.putUInt("pos", static_cast<uint32_t>(oeffnung));
  preferences.putUInt("gewicht_leer", static_cast<uint32_t>(gewicht_leer));
  preferences.putInt("korrektur", korrektur);
  preferences.putUInt("autostart", static_cast<uint32_t>(autostart));
  preferences.putUInt("autokorrektur", static_cast<uint32_t>(autokorrektur));
  preferences.putUInt("kulanz_gr", static_cast<uint32_t>(kulanz));
  preferences.putUInt("fmenge_index", static_cast<uint32_t>(glass_index));
  preferences.putUInt("winkel_min", static_cast<uint32_t>(winkel_min));
  preferences.putUInt("winkel_max", static_cast<uint32_t>(winkel_max));
  preferences.putUInt("winkel_fein", static_cast<uint32_t>(winkel_fein));
  preferences.putUInt("buzzermode", static_cast<uint32_t>(buzzermode));
  preferences.putUInt("kali_gewicht", static_cast<uint32_t>(kali_gewicht));
  preferences.putUInt("setup_modern", static_cast<uint32_t>(setup_modern));
  preferences.putUInt("glastoleranz", static_cast<uint32_t>(glastoleranz));
  for (int i = 0; i < 5; ++i) {
    snprintf(line, sizeof(line), "Gewicht%d", i);
    preferences.putInt(line, glasses[i].weight);
    snprintf(line, sizeof(line), "GlasTyp%d", i);
    preferences.putInt(line, glasses[i].type);
    snprintf(line, sizeof(line), "Tara%d", i);
    preferences.putInt(line, glasses[i].tara);
    snprintf(line, sizeof(line), "TripCount%d", i);
    preferences.putInt(line, glasses[i].trip);
    snprintf(line, sizeof(line), "Count%d", i);
    preferences.putInt(line, glasses[i].count);
  }
  preferences.end();
  checksum = next;
}

void close_valve() {
  servo_aktiv = 0;
  auto_aktiv = 0;
  start_pending = false;
  winkel = winkel_min;
  hw_servo_write(winkel);
}

void remember_edit() {
  snap.korrektur = korrektur;
  snap.winkel_min = winkel_min;
  snap.winkel_fein = winkel_fein;
  snap.winkel_max = winkel_max;
  snap.autostart = autostart;
  snap.autokorrektur = autokorrektur;
  snap.kulanz = kulanz;
  snap.glastoleranz = glastoleranz;
  snap.buzzermode = buzzermode;
  snap.setup_modern = setup_modern;
  snap.glass_index = glass_index;
  snap.livesetup = livesetup;
  for (int i = 0; i < 5; ++i) {
    snap.weights[i] = glasses[i].weight;
    snap.types[i] = glasses[i].type;
  }
  edit_for = -1;
}

void restore_edit() {
  korrektur = snap.korrektur;
  winkel_min = snap.winkel_min;
  winkel_fein = snap.winkel_fein;
  winkel_max = snap.winkel_max;
  autostart = snap.autostart;
  autokorrektur = snap.autokorrektur;
  kulanz = snap.kulanz;
  glastoleranz = snap.glastoleranz;
  buzzermode = snap.buzzermode;
  setup_modern = snap.setup_modern;
  glass_index = snap.glass_index;
  livesetup = false;
  for (int i = 0; i < 5; ++i) {
    glasses[i].weight = snap.weights[i];
    glasses[i].type = snap.types[i];
  }
  hw_servo_write(winkel_min);
}

bool setup_page(Page value) {
  return value != Page::Boot && value != Page::Hand && value != Page::Auto && value != Page::Menu;
}

void go(Page next, bool commit) {
  if (setup_page(page)) {
    if (commit) {
      prefs_save();
    } else {
      restore_edit();
    }
  }
  if (next == Page::Hand || next == Page::Auto || next == Page::Menu) {
    close_valve();
  }
  if (next == Page::Hand) {
    tara_hand = 0;
    slider_field = 0;
  }
  if (next == Page::Auto) {
    slider_field = 0;
    tara_glas = 0;
    gewicht_vorher = glasses[glass_index].weight + korrektur;
    sammler_num = 5;
    gezaehlt = true;
  }
  if (setup_page(next)) {
    remember_edit();
    cal_step = 0;
    counter_step = 0;
    slider_field = 0;
  }
  page = next;
  ui_clear_capture();
}

bool mode_bar() {
  const bool setup = ui_button(UI_MODE_SETUP, 6, 4, 100, 42, "Setup", page != Page::Hand && page != Page::Auto && page != Page::Boot);
  const bool automatik = ui_button(UI_MODE_AUTO, 110, 4, 100, 42, "Auto", page == Page::Auto);
  const bool hand = ui_button(UI_MODE_HAND, 214, 4, 100, 42, "Hand", page == Page::Hand);
  if (setup && page != Page::Menu) {
    go(Page::Menu, false);
    return true;
  }
  if (automatik && page != Page::Auto) {
    go(Page::Auto, false);
    return true;
  }
  if (hand && page != Page::Hand) {
    go(Page::Hand, false);
    return true;
  }
  return false;
}

void status_line() {
  snprintf(line, sizeof(line), "%s  %ldg  W=%d%s", simulate_hw ? "SIM" : "HW", absolute_g, hw_servo_angle(),
           hw_buzzer_active() ? "  SUMMER" : "");
  ui_text(8, 52, line, 1, COL_DIM);
}

void place_jar() {
  int base = glasses[glass_index].tara;
  if (base < 20) {
    base = SIM_DEFAULT_JAR_G;
  }
  hw_jar_place(base);
  absolute_g = hw_scale_grams(1);
}

void tick_hand(bool start, bool stop) {
  if (start) {
    servo_aktiv = 1;
  }
  if (stop) {
    servo_aktiv = 0;
  }
  if (servo_aktiv) {
    winkel = (winkel_max * oeffnung) / 100;
  } else {
    winkel = winkel_min;
  }
  winkel = constrain(winkel, winkel_min, winkel_max);
  hw_servo_write(winkel);
}

void tick_auto(bool start, bool stop) {
  const int idx = glass_index;
  const int fmenge = glasses[idx].weight;
  const int tara = glasses[idx].tara;
  const bool tara_ok = tara > 0;
  if (!tara_ok) {
    auto_aktiv = 0;
  }

  bool force = false;
  if (start && tara_ok) {
    if (auto_aktiv) {
      force = true;
    }
    auto_aktiv = 1;
    slider_field = 0;
  }
  if (stop) {
    winkel = winkel_min;
    servo_aktiv = 0;
    auto_aktiv = 0;
    tara_glas = 0;
    start_pending = false;
  }

  const int rel = tara_ok ? static_cast<int>(absolute_g - tara) : 0;
  const int ziel = fmenge + korrektur + tara_glas + autokorrektur_gr;

  if (tara_ok && rel < -20) {
    winkel = winkel_min;
    servo_aktiv = 0;
    tara_glas = 0;
    start_pending = false;
    if (!autostart) {
      auto_aktiv = 0;
    }
  }

  if (auto_aktiv && tara_ok && iabs(rel) <= glastoleranz && !servo_aktiv) {
    if (!start_pending) {
      start_pending = true;
      start_ms = millis();
    } else if (millis() - start_ms >= 1500) {
      start_pending = false;
      tara_glas = rel;
      servo_aktiv = 1;
      sammler_num = 0;
      gezaehlt = false;
      buzz(1);
    }
  } else if (start_pending) {
    start_pending = false;
  }

  if (autokorrektur && auto_aktiv && !servo_aktiv && winkel == winkel_min && rel >= ziel && sammler_num <= 5) {
    if (!gezaehlt) {
      glasses[idx].trip++;
      glasses[idx].count++;
      gezaehlt = true;
    }
    if (rel == gewicht_vorher && sammler_num < 5) {
      sammler_num++;
    } else if (rel != gewicht_vorher) {
      gewicht_vorher = rel;
      sammler_num = 0;
    } else if (sammler_num == 5) {
      autokorrektur_gr = (fmenge + kulanz + tara_glas) - (rel - autokorrektur_gr);
      if (korrektur + autokorrektur_gr > kulanz) {
        autokorrektur_gr = kulanz - korrektur;
      }
      buzz(3);
      sammler_num++;
    }
  }

  if (auto_aktiv && rel > 5 && force) {
    servo_aktiv = 1;
    gezaehlt = false;
    buzz(1);
  }

  if (winkel_max > 0) {
    const int min_pos = (winkel_fein * 100) / winkel_max;
    if (oeffnung < min_pos) {
      oeffnung = min_pos;
    }
  }

  if (servo_aktiv) {
    winkel = (winkel_max * oeffnung) / 100;
    if (static_cast<float>(ziel - rel) <= kFineDose) {
      winkel = static_cast<int>(((winkel_max * oeffnung) / 100.0) * ((ziel - rel) / kFineDose));
    }
    if (winkel <= winkel_fein) {
      winkel = winkel_fein;
    }
    if (rel >= ziel) {
      winkel = winkel_min;
      servo_aktiv = 0;
      if (!gezaehlt) {
        glasses[idx].trip++;
        glasses[idx].count++;
        gezaehlt = true;
      }
      if (!autostart) {
        auto_aktiv = 0;
      }
      if (autokorrektur) {
        gewicht_vorher = rel;
      }
      buzz(1);
    }
  } else if (!start_pending) {
    winkel = winkel_min;
  }
  winkel = constrain(winkel, 0, 180);
  hw_servo_write(winkel);
}

void draw_boot() {
  ui_text(16, 70, "HaniMandl", 3, COL_TEXT);
  ui_text(16, 120, "WT32-SC01", 2, COL_AMBER);
  ui_text(16, 170, simulate_hw ? "Simulation an" : "Hardware an", 2, COL_TEXT);
  ui_text(16, 220, "Display und Touch sind echt.", 1, COL_DIM);
  ui_text(16, 250, "Waage, Servo und Summer folgen", 1, COL_DIM);
  ui_text(16, 270, "dem Schalter simulate_hw.", 1, COL_DIM);
  ui_text(16, 320, "Tippen startet die Bedienung", 2, COL_TEXT);
  if (ui_tapped() || millis() - boot_ms > 2500) {
    go(Page::Hand, false);
  }
}

void draw_menu() {
  const char* names[] = {"Tara", "Kalibrieren", "Korrektur", "Fuellmenge", "Automatik", "Servowinkel",
                         "Parameter", "Zaehler", "Zaehler Trip", "Speicher loeschen"};
  for (int i = 0; i < 10; ++i) {
    if (ui_button(UI_ROW + i, 8, 80 + i * 34, 304, 32, names[i], false)) {
      Page next = Page::Menu;
      if (i == 0) next = Page::Tara;
      if (i == 1) next = Page::Cal;
      if (i == 2) next = Page::Korrektur;
      if (i == 3) next = Page::Fuell;
      if (i == 4) next = Page::AutoSet;
      if (i == 5) next = Page::Servo;
      if (i == 6) next = Page::Param;
      if (i == 7) {
        counter_trip = false;
        next = Page::Counter;
      }
      if (i == 8) {
        counter_trip = true;
        next = Page::Trip;
      }
      if (i == 9) next = Page::Clear;
      go(next, false);
      return;
    }
  }
  snprintf(line, sizeof(line), "Simulation: %s", simulate_hw ? "ein" : "aus");
  if (ui_button(UI_ROW + 10, 8, 80 + 10 * 34, 304, 32, line, simulate_hw)) {
    hw_set_simulate(!simulate_hw);
    if (!simulate_hw) {
      hw_scale_apply(faktor, gewicht_leer);
    }
    hw_valve_limits(winkel_min, winkel_max);
    hw_servo_write(winkel_min);
  }
}

void draw_tara() {
  ui_text(8, 80, "Tara speichern", 2, COL_TEXT);
  snprintf(line, sizeof(line), "Waage %ldg", absolute_g);
  ui_text(8, 108, line, 2, COL_AMBER);
  for (int i = 0; i < 5; ++i) {
    if (glasses[i].tara > 0) {
      snprintf(line, sizeof(line), "%4dg %s  %dg", glasses[i].weight, kTypes[glasses[i].type], glasses[i].tara);
    } else {
      snprintf(line, sizeof(line), "%4dg %s  fehlt", glasses[i].weight, kTypes[glasses[i].type]);
    }
    if (ui_button(UI_ROW + i, 8, 146 + i * 40, 304, 36, line, i == glass_index)) {
      glass_index = i;
      if (absolute_g > 20) {
        glasses[i].tara = static_cast<int>(absolute_g);
        prefs_save();
      }
    }
  }
  if (simulate_hw && ui_button(UI_JAR_ON, 8, 360, 148, 44, "Auflegen", false)) {
    place_jar();
  }
  if (simulate_hw && ui_button(UI_JAR_OFF, 164, 360, 148, 44, "Wegnehmen", false)) {
    hw_jar_remove();
    absolute_g = hw_scale_grams(1);
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, true);
  }
}

void draw_cal() {
  ui_text(8, 90, "Kalibrieren", 2, COL_TEXT);
  if (simulate_hw) {
    ui_text(8, 150, "Simulation,", 2, COL_AMBER);
    ui_text(8, 182, "keine Kalibrierung.", 2, COL_TEXT);
    ui_text(8, 230, "Es wird nichts gespeichert.", 1, COL_DIM);
  } else if (!hw_scale_present()) {
    ui_text(8, 160, "Keine Waage.", 2, COL_TEXT);
  } else if (cal_step == 0) {
    ui_text(8, 150, "Waage leeren,", 2, COL_TEXT);
    ui_text(8, 182, "dann OK.", 2, COL_TEXT);
    if (ui_button(UI_OK, 8, 360, 304, 44, "OK", false)) {
      if (hw_scale_tare()) {
        cal_step = 1;
      }
    }
  } else {
    snprintf(line, sizeof(line), "Eichgewicht %dg", kali_gewicht);
    ui_text(8, 150, line, 2, COL_AMBER);
    ui_text(8, 190, "Gewicht aufstellen, dann OK.", 1, COL_DIM);
    ui_slider(UI_SLIDER, 8, 240, 304, 52, &kali_gewicht, 100, 2000, 10);
    if (ui_button(UI_OK, 8, 360, 304, 44, "OK", false)) {
      float next_factor = 0;
      long offset = 0;
      if (hw_scale_calibrate(kali_gewicht, &next_factor, &offset)) {
        faktor = next_factor;
        gewicht_leer = offset;
        prefs_save();
        go(Page::Menu, true);
        return;
      }
    }
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_korrektur() {
  ui_text(8, 90, "Korrektur", 2, COL_TEXT);
  snprintf(line, sizeof(line), "%d g", korrektur);
  ui_text(24, 150, line, 4, COL_AMBER);
  snprintf(line, sizeof(line), "vorher: %d g", snap.korrektur);
  ui_text(8, 230, line, 2, COL_DIM);
  ui_slider(UI_SLIDER, 8, 290, 304, 56, &korrektur, -90, 20, 1);
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    go(Page::Menu, true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_fuell() {
  ui_text(8, 78, "Fuellmenge", 2, COL_TEXT);
  for (int i = 0; i < 5; ++i) {
    snprintf(line, sizeof(line), "%4dg %s", glasses[i].weight, kTypes[glasses[i].type]);
    if (ui_button(UI_ROW + i, 8, 112 + i * 36, 220, 34, line, i == glass_index)) {
      glass_index = i;
      edit_for = -1;
    }
  }
  if (ui_button(UI_TYPE, 236, 112, 76, 34, "Typ", false)) {
    glasses[glass_index].type = (glasses[glass_index].type + 1) % 3;
  }
  if (edit_for != glass_index) {
    edit_step = weight2step(glasses[glass_index].weight);
    edit_for = glass_index;
  }
  const int step_max = weight2step(kMaxWeight);
  ui_slider(UI_SLIDER, 8, 300, 304, 48, &edit_step, 25, step_max, 1);
  glasses[glass_index].weight = step2weight(edit_step);
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    go(Page::Menu, true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_autoset() {
  ui_text(8, 78, "Automatik", 2, COL_TEXT);
  snprintf(line, sizeof(line), "Autostart %s", autostart ? "ein" : "aus");
  if (ui_button(UI_ROW + 0, 8, 116, 304, 36, line, slider_field == 0)) {
    autostart = autostart ? 0 : 1;
  }
  snprintf(line, sizeof(line), "Glastoleranz %d g", glastoleranz);
  if (ui_button(UI_ROW + 1, 8, 156, 304, 36, line, slider_field == 1)) {
    slider_field = 1;
  }
  snprintf(line, sizeof(line), "Autokorrektur %s", autokorrektur ? "ein" : "aus");
  if (ui_button(UI_ROW + 2, 8, 196, 304, 36, line, slider_field == 2)) {
    autokorrektur = autokorrektur ? 0 : 1;
  }
  snprintf(line, sizeof(line), "Kulanz %d g", kulanz);
  if (ui_button(UI_ROW + 3, 8, 236, 304, 36, line, slider_field == 3)) {
    slider_field = 3;
  }
  if (slider_field == 1) {
    ui_slider(UI_SLIDER, 8, 290, 304, 52, &glastoleranz, 0, 99, 1);
  } else if (slider_field == 3) {
    ui_slider(UI_SLIDER, 8, 290, 304, 52, &kulanz, 0, 99, 1);
  }
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    go(Page::Menu, true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_servo() {
  ui_text(8, 78, "Servowinkel", 2, COL_TEXT);
  snprintf(line, sizeof(line), "Livesetup %s", livesetup ? "ein" : "aus");
  if (ui_button(UI_ROW + 0, 8, 116, 304, 36, line, slider_field == 0)) {
    livesetup = !livesetup;
    slider_field = 0;
    if (!livesetup) {
      hw_servo_write(winkel_min);
    }
  }
  snprintf(line, sizeof(line), "Minimum %d", winkel_min);
  if (ui_button(UI_ROW + 1, 8, 156, 304, 36, line, slider_field == 1)) {
    slider_field = 1;
  }
  snprintf(line, sizeof(line), "Feindos. %d", winkel_fein);
  if (ui_button(UI_ROW + 2, 8, 196, 304, 36, line, slider_field == 2)) {
    slider_field = 2;
  }
  snprintf(line, sizeof(line), "Maximum %d", winkel_max);
  if (ui_button(UI_ROW + 3, 8, 236, 304, 36, line, slider_field == 3)) {
    slider_field = 3;
  }
  if (slider_field == 1) {
    ui_slider(UI_SLIDER, 8, 286, 304, 52, &winkel_min, 0, winkel_fein, 1);
    if (livesetup) {
      hw_servo_write(winkel_min);
    }
  } else if (slider_field == 2) {
    ui_slider(UI_SLIDER, 8, 286, 304, 52, &winkel_fein, winkel_min, winkel_max, 1);
    if (livesetup) {
      hw_servo_write(winkel_fein);
    }
  } else if (slider_field == 3) {
    ui_slider(UI_SLIDER, 8, 286, 304, 52, &winkel_max, winkel_fein, 180, 1);
    if (livesetup) {
      hw_servo_write(winkel_max);
    }
  }
  hw_valve_limits(winkel_min, winkel_max);
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    livesetup = false;
    hw_servo_write(winkel_min);
    go(Page::Menu, true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_param() {
  ui_text(8, 90, "Parameter", 2, COL_TEXT);
  snprintf(line, sizeof(line), "Summer %s", buzzermode ? "ein" : "aus");
  if (ui_button(UI_ROW + 0, 8, 150, 304, 44, line, false)) {
    buzzermode = buzzermode ? 0 : 1;
  }
  snprintf(line, sizeof(line), "Menue %s", setup_modern ? "Scroll" : "Liste");
  if (ui_button(UI_ROW + 1, 8, 206, 304, 44, line, false)) {
    setup_modern = setup_modern ? 0 : 1;
  }
  ui_text(8, 270, "Dieses Display zeigt immer", 1, COL_DIM);
  ui_text(8, 290, "die Liste. Der Wert bleibt", 1, COL_DIM);
  ui_text(8, 310, "fuer das OLED gespeichert.", 1, COL_DIM);
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    go(Page::Menu, true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_counter() {
  const char* title = counter_trip ? "Zaehler Trip" : "Zaehler";
  ui_text(8, 78, title, 2, COL_TEXT);
  if (counter_step == 0) {
    for (int i = 0; i < 5; ++i) {
      const int count = counter_trip ? glasses[i].trip : glasses[i].count;
      snprintf(line, sizeof(line), "%4dg %s  %d St", glasses[i].weight, kTypes[glasses[i].type], count);
      ui_text(8, 120 + i * 28, line, 2, COL_TEXT);
    }
  } else if (counter_step == 1) {
    for (int i = 0; i < 5; ++i) {
      const int count = counter_trip ? glasses[i].trip : glasses[i].count;
      snprintf(line, sizeof(line), "%4dg  %5.1fkg", glasses[i].weight, glasses[i].weight * count / 1000.0);
      ui_text(8, 120 + i * 28, line, 2, COL_TEXT);
    }
  } else if (counter_step == 2) {
    float sum = 0;
    for (int i = 0; i < 5; ++i) {
      const int count = counter_trip ? glasses[i].trip : glasses[i].count;
      sum += glasses[i].weight * count / 1000.0f;
    }
    ui_text(8, 160, "Summe", 2, COL_TEXT);
    snprintf(line, sizeof(line), "%5.1f kg", sum);
    ui_text(8, 210, line, 3, COL_AMBER);
  } else {
    ui_text(8, 150, "Zaehler zuruecksetzen?", 2, COL_TEXT);
    if (ui_button(UI_RESET, 8, 220, 304, 44, "Reset", false)) {
      for (int i = 0; i < 5; ++i) {
        if (counter_trip) {
          glasses[i].trip = 0;
        } else {
          glasses[i].count = 0;
        }
      }
      prefs_save();
      go(Page::Menu, true);
      return;
    }
  }
  if (counter_step < 3 && ui_button(UI_NEXT, 8, 360, 304, 44, "Weiter", false)) {
    counter_step++;
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, true);
  }
}

void draw_clear() {
  ui_text(8, 100, "Alle Werte loeschen?", 2, COL_TEXT);
  ui_text(8, 150, "Kalibrierung und Glaeser", 1, COL_DIM);
  ui_text(8, 172, "muessen danach neu gesetzt", 1, COL_DIM);
  ui_text(8, 194, "werden.", 1, COL_DIM);
  if (ui_button(UI_RESET, 8, 280, 304, 48, "Loeschen", true)) {
    preferences.begin("EEPROM", false);
    preferences.clear();
    preferences.end();
    checksum = 0;
    prefs_load();
    go(Page::Menu, false);
    return;
  }
  if (ui_button(UI_BACK, 8, 360, 304, 48, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_operate() {
  const bool hand = page == Page::Hand;
  const bool start = ui_button(UI_START, 8, 416, 148, 48, "Start", servo_aktiv || auto_aktiv);
  const bool stop = ui_button(UI_STOP, 164, 416, 148, 48, "Stop", false);
  bool auf = false;
  bool weg = false;
  bool tara_click = false;
  if (simulate_hw) {
    auf = ui_button(UI_JAR_ON, 8, 360, 148, 48, "Auflegen", hw_jar_present());
    weg = ui_button(UI_JAR_OFF, 164, 360, 148, 48, "Wegnehmen", false);
  }
  if (hand) {
    tara_click = ui_button(UI_TARA, 8, 300, 148, 44, "Tara", tara_hand != 0);
  }

  if (!hand && !servo_aktiv) {
    snprintf(line, sizeof(line), "Oeffnung %d%%", oeffnung);
    if (ui_button(UI_ROW + 0, 8, 168, 304, 32, line, slider_field == 0)) {
      slider_field = 0;
    }
    snprintf(line, sizeof(line), "Korrektur %+d", korrektur);
    if (ui_button(UI_ROW + 1, 8, 204, 304, 32, line, slider_field == 1)) {
      slider_field = 1;
    }
    snprintf(line, sizeof(line), "Glas %dg %s", glasses[glass_index].weight, kTypes[glasses[glass_index].type]);
    if (ui_button(UI_ROW + 2, 8, 240, 304, 32, line, slider_field == 2)) {
      slider_field = 2;
    }
    if (slider_field == 1) {
      ui_slider(UI_SLIDER, 8, 284, 304, 48, &korrektur, -90, 20, 1);
    } else if (slider_field == 2) {
      ui_slider(UI_SLIDER, 8, 284, 304, 48, &glass_index, 0, 4, 1);
    } else {
      ui_slider(UI_SLIDER, 8, 284, 304, 48, &oeffnung, 0, 100, 1);
    }
  } else {
    snprintf(line, sizeof(line), "Oeffnung %d%%", oeffnung);
    ui_text(8, 176, line, 2, COL_TEXT);
    ui_slider(UI_SLIDER, 8, 214, 304, 52, &oeffnung, 0, 100, 1);
  }

  if (auf) {
    place_jar();
  }
  if (weg) {
    hw_jar_remove();
    absolute_g = hw_scale_grams(1);
  }
  if (tara_click) {
    tara_hand = static_cast<int>(absolute_g);
  }

  if (hand) {
    tick_hand(start, stop);
  } else {
    tick_auto(start, stop);
  }
  prefs_save();

  const int tara = glasses[glass_index].tara;
  const bool tara_ok = tara > 0;
  const int rel = tara_ok ? static_cast<int>(absolute_g - tara) : 0;
  const int shown = hand ? static_cast<int>(absolute_g - tara_hand) : (tara_ok ? rel - tara_glas : 0);
  if (!hand && !tara_ok) {
    ui_text(8, 112, "kein Tara", 3, COL_AMBER);
  } else if (!hand && rel < -20) {
    ui_text(8, 112, "Bitte Glas", 3, COL_AMBER);
  } else if (start_pending) {
    ui_text(8, 112, "START", 4, COL_OK);
  } else {
    const bool blink = (millis() / 250) % 2 == 0;
    const int ziel_ohne = glasses[glass_index].weight;
    const bool hide = !hand && autostart && auto_aktiv && !servo_aktiv && rel >= -5 && (rel - tara_glas) < ziel_ohne && blink;
    if (!hide) {
      snprintf(line, sizeof(line), "%d g", shown);
      ui_text(8, 108, line, 4, COL_TEXT);
    }
  }

  if (!hand && servo_aktiv) {
    const int ziel = glasses[glass_index].weight + korrektur + tara_glas + autokorrektur_gr;
    int width = 0;
    if (ziel > 0) {
      width = (rel * 304) / ziel;
    }
    if (width < 0) {
      width = 0;
    }
    if (width > 304) {
      width = 304;
    }
    ui_progress(8, 320, 304, 16, width, 0x2945, COL_OK);
  } else if (hand) {
    snprintf(line, sizeof(line), "W=%d  %s", winkel, tara_hand ? "Tara" : "Manuell");
    ui_text(8, 156, line, 2, COL_DIM);
  } else if (!servo_aktiv) {
    snprintf(line, sizeof(line), "%s  %s", auto_aktiv ? "bereit" : "gestoppt", autostart ? "AS" : "halb");
    ui_text(8, 142, line, 2, auto_aktiv ? COL_OK : COL_DIM);
  }
}

}  // namespace

void app_setup() {
  Serial.begin(115200);
  display_begin();
  prefs_load();
  hw_begin();
  if (!simulate_hw) {
    hw_scale_apply(faktor, gewicht_leer);
  }
  hw_valve_limits(winkel_min, winkel_max);
  winkel = winkel_min;
  hw_servo_write(winkel);
  boot_ms = millis();
  Serial.println(simulate_hw ? "HaniMandl WT32, simulate_hw an" : "HaniMandl WT32, simulate_hw aus");
}

void app_loop() {
  hw_poll();
  static uint32_t next_draw = 0;
  const uint32_t now = millis();
  if (static_cast<int32_t>(now - next_draw) < 0) {
    return;
  }
  next_draw = now + 50;

  hw_valve_limits(winkel_min, winkel_max);
  absolute_g = hw_scale_grams(simulate_hw ? 1 : 2);
  const uint32_t layout = (static_cast<uint32_t>(page) << 8) ^ (static_cast<uint32_t>(servo_aktiv) << 1) ^
                          (static_cast<uint32_t>(start_pending) << 2) ^ (static_cast<uint32_t>(slider_field) << 3) ^
                          (simulate_hw ? 1u << 6 : 0) ^ (static_cast<uint32_t>(auto_aktiv) << 7) ^
                          (static_cast<uint32_t>(cal_step) << 12) ^ (static_cast<uint32_t>(counter_step) << 16);
  ui_begin_frame(layout);

  if (page == Page::Boot) {
    draw_boot();
    ui_end_frame();
    return;
  }

  if (mode_bar()) {
    ui_end_frame();
    return;
  }
  status_line();

  switch (page) {
    case Page::Hand:
    case Page::Auto:
      draw_operate();
      break;
    case Page::Menu:
      draw_menu();
      break;
    case Page::Tara:
      draw_tara();
      break;
    case Page::Cal:
      draw_cal();
      break;
    case Page::Korrektur:
      draw_korrektur();
      break;
    case Page::Fuell:
      draw_fuell();
      break;
    case Page::AutoSet:
      draw_autoset();
      break;
    case Page::Servo:
      draw_servo();
      break;
    case Page::Param:
      draw_param();
      break;
    case Page::Counter:
    case Page::Trip:
      draw_counter();
      break;
    case Page::Clear:
      draw_clear();
      break;
    case Page::Boot:
      break;
  }
  ui_end_frame();
}
