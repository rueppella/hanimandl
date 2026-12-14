#include "app.hpp"

#include <Preferences.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "config.h"
#include "display.hpp"
#include "hw.hpp"
#include "net.hpp"
#include "ui.hpp"
#include "update.hpp"

namespace {

enum class Page {
  Boot, Hand, Auto, Menu, MenuFill, MenuMachine, MenuDevice, Update, UpdatePrompt, UpdateUrl, Tara, Cal, Korrektur,
  Fuell, AutoSet, Servo, Param, Net, Charge, Counter, Trip, Clear
};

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
constexpr uint16_t COL_ALERT = 0xF800;
constexpr int kChargeLen = 12;
constexpr int kChargeMax = 8;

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
struct CalWindow {
  double sum = 0;
  long low = 0, high = 0;
  unsigned count = 0;
};
CalWindow cal_windows[3];
CalWindow cal_current;
unsigned cal_count = 0;
uint32_t cal_window_ms = 0, cal_last_ms = 0;
long cal_zero = 0;
double cal_zero_drift = 0, cal_zero_range = 0;
double cal_noise = 1;
bool cal_noise_known = false;

void cal_start(int step) {
  cal_step = step;
  cal_current = CalWindow{};
  cal_count = 0;
  cal_window_ms = cal_last_ms = millis();
}

// Three non-overlapping windows expose both noise and slow movement.
bool cal_collect(double* mean, double* drift, double* range, float old_factor) {
  long raw;
  const uint32_t now = millis();
  if (hw_scale_raw_ready(&raw)) {
    cal_last_ms = now;
    if (!cal_current.count) cal_current.low = cal_current.high = raw;
    if (raw < cal_current.low) cal_current.low = raw;
    if (raw > cal_current.high) cal_current.high = raw;
    cal_current.sum += raw;
    ++cal_current.count;
  }
  if (now - cal_last_ms >= 2000) {
    cal_step = 4;
    return false;
  }
  if (now - cal_window_ms < 1000) return false;
  cal_window_ms = now;
  if (cal_current.count < 5) {
    cal_count = 0;
    cal_current = CalWindow{};
    return false;
  }
  if (cal_count == 3) {
    cal_windows[0] = cal_windows[1];
    cal_windows[1] = cal_windows[2];
    cal_count = 2;
  }
  cal_windows[cal_count++] = cal_current;
  cal_current = CalWindow{};
  if (cal_count < 3) return false;
  double low = cal_windows[0].sum / cal_windows[0].count;
  double high = low, sum = 0;
  unsigned count = 0;
  *range = 0;
  for (const auto& w : cal_windows) {
    const double m = w.sum / w.count;
    if (m < low) low = m;
    if (m > high) high = m;
    const double r = static_cast<double>(w.high) - w.low;
    if (r > *range) *range = r;
    sum += w.sum;
    count += w.count;
  }
  *drift = high - low;
  *mean = sum / count;
  const double scale = fabs(static_cast<double>(old_factor));
  if (scale > 0 && isfinite(scale)) {
    return *drift <= 0.3 * scale && *range <= 2.0 * scale;
  }
  // First calibration: estimate noise once, then verify both points in grams.
  if (cal_step == 1 && !cal_noise_known) {
    cal_noise = fmax(1.0, *range);
    cal_noise_known = true;
  }
  return *drift <= 0.15 * cal_noise && *range <= cal_noise;
}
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
Preferences preferences;

enum class PadField : uint8_t {
  None, Korrektur, Fuell, Toleranz, Kulanz, WinkelMin, WinkelFein, WinkelMax, Kali, Port
};

struct PadState {
  bool open;
  bool allow_sign;
  bool negative;
  int min_value;
  int max_value;
  int aux;
  PadField field;
  char digits[6];
  int length;
  const char* title;
} pad{};

struct ClosedCharge {
  char name[kChargeLen + 1];
  int16_t weight[5];
  int16_t type[5];
  int16_t count[5];
};

enum class ChargeView : uint8_t { Main, Name, Adopt, CloseAsk, DeleteAsk, List, ListDelete };

char charge_name[kChargeLen + 1] = {};
char pending_name[kChargeLen + 1] = {};
char name_edit[kChargeLen + 1] = {};
int name_len = 0;
bool name_digits = false;
ClosedCharge closed_charges[kChargeMax] = {};
int closed_count = 0;
int closed_pick = -1;
bool charge_full = false;
char charge_note[20] = {};
ChargeView charge_view = ChargeView::Main;

enum class NetField : uint8_t { None, Ssid, Pass, Host, Topic };
enum class NetKeys : uint8_t { Letters, Symbols };

constexpr int kSsidLen = 32;
constexpr int kPassLen = 63;
constexpr int kHostLen = 63;
constexpr int kTopicLen = 63;
constexpr int kUrlLen = 96;

char wifi_ssid[kSsidLen + 1] = {};
char wifi_pass[kPassLen + 1] = {};
char mqtt_host[kHostLen + 1] = {};
char mqtt_topic[kTopicLen + 1] = {};
uint16_t mqtt_port = 1883;

char draft_ssid[kSsidLen + 1] = {};
char draft_pass[kPassLen + 1] = {};
char draft_host[kHostLen + 1] = {};
char draft_topic[kTopicLen + 1] = {};
int draft_port = 1883;

NetField net_field = NetField::None;
NetKeys net_keys = NetKeys::Letters;
bool net_upper = true;
char net_edit[kPassLen + 1] = {};
int net_len = 0;
char url_edit[kUrlLen + 1] = {};
int url_len = 0;
bool url_keys = false;
bool url_upper = false;
bool url_symbols = false;
bool url_bad = false;

int iabs(int value) { return value < 0 ? -value : value; }

int trip_total() {
  int sum = 0;
  for (int i = 0; i < 5; ++i) {
    sum += glasses[i].trip;
  }
  return sum;
}

void clear_trips() {
  for (int i = 0; i < 5; ++i) {
    glasses[i].trip = 0;
  }
}

void copy_fit(char* dest, size_t size, const char* src) {
  size_t i = 0;
  if (src != nullptr) {
    while (src[i] != '\0' && i + 1 < size) {
      dest[i] = src[i];
      ++i;
    }
  }
  dest[i] = '\0';
}

long text_sum(const char* text) {
  long sum = 0;
  for (int i = 0; text[i] != '\0'; ++i) {
    sum += static_cast<unsigned char>(text[i]) * (i + 1);
  }
  return sum;
}

void copy_charge_name(char* dest, const char* src) {
  int n = 0;
  while (src[n] != '\0' && n < kChargeLen) {
    const char c = src[n];
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
      dest[n] = c;
      ++n;
    } else {
      break;
    }
  }
  dest[n] = '\0';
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
  for (int i = 0; charge_name[i] != '\0'; ++i) {
    sum += charge_name[i];
  }
  sum += closed_count * 17;
  for (int c = 0; c < closed_count; ++c) {
    for (int i = 0; closed_charges[c].name[i] != '\0'; ++i) {
      sum += closed_charges[c].name[i];
    }
    for (int g = 0; g < 5; ++g) {
      sum += closed_charges[c].weight[g] + closed_charges[c].type[g] + closed_charges[c].count[g];
    }
  }
  sum += text_sum(wifi_ssid) + text_sum(wifi_pass) + text_sum(mqtt_host) + text_sum(mqtt_topic) + mqtt_port;
  sum += text_sum(update_saved_url());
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
    if (glasses[i].trip < 0) {
      glasses[i].trip = 0;
    }
  }
  String stored_charge = preferences.getString("charge", "");
  copy_charge_name(charge_name, stored_charge.c_str());
  closed_count = static_cast<int>(preferences.getUInt("cnum", 0));
  if (closed_count < 0 || closed_count > kChargeMax) {
    closed_count = 0;
  }
  for (int c = 0; c < closed_count; ++c) {
    char key[4];
    snprintf(key, sizeof(key), "c%d", c);
    if (preferences.getBytes(key, &closed_charges[c], sizeof(ClosedCharge)) != sizeof(ClosedCharge)) {
      memset(&closed_charges[c], 0, sizeof(ClosedCharge));
    }
    closed_charges[c].name[kChargeLen] = '\0';
  }
  String stored_ssid = preferences.getString("wifi_ssid", "");
  copy_fit(wifi_ssid, sizeof(wifi_ssid), stored_ssid.c_str());
  String stored_pass = preferences.getString("wifi_pass", "");
  copy_fit(wifi_pass, sizeof(wifi_pass), stored_pass.c_str());
  String stored_host = preferences.getString("mqtt_host", "");
  copy_fit(mqtt_host, sizeof(mqtt_host), stored_host.c_str());
  String stored_topic = preferences.getString("mqtt_topic", "");
  copy_fit(mqtt_topic, sizeof(mqtt_topic), stored_topic.c_str());
  const unsigned long stored_port = preferences.getUInt("mqtt_port", 1883);
  mqtt_port = stored_port >= 1 && stored_port <= 65535 ? static_cast<uint16_t>(stored_port) : 1883;
  String stored_url = preferences.getString("upd_url", "");
  update_set_saved_url(stored_url.c_str());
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
  preferences.putString("charge", charge_name);
  preferences.putUInt("cnum", static_cast<uint32_t>(closed_count));
  for (int c = 0; c < closed_count; ++c) {
    char key[4];
    snprintf(key, sizeof(key), "c%d", c);
    preferences.putBytes(key, &closed_charges[c], sizeof(ClosedCharge));
  }
  preferences.putString("wifi_ssid", wifi_ssid);
  preferences.putString("wifi_pass", wifi_pass);
  preferences.putString("mqtt_host", mqtt_host);
  preferences.putString("mqtt_topic", mqtt_topic);
  preferences.putUInt("mqtt_port", mqtt_port);
  preferences.putString("upd_url", update_saved_url());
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

bool menu_page(Page value) {
  return value == Page::Menu || value == Page::MenuFill || value == Page::MenuMachine || value == Page::MenuDevice ||
         value == Page::Update || value == Page::UpdatePrompt || value == Page::UpdateUrl;
}

bool setup_page(Page value) {
  return value != Page::Boot && value != Page::Hand && value != Page::Auto && !menu_page(value);
}

Page section_for(Page value) {
  switch (value) {
    case Page::Tara:
    case Page::Fuell:
    case Page::Charge:
    case Page::Counter:
    case Page::Trip:
      return Page::MenuFill;
    case Page::Cal:
    case Page::Korrektur:
    case Page::AutoSet:
    case Page::Servo:
    case Page::Param:
      return Page::MenuMachine;
    case Page::Net:
    case Page::Clear:
      return Page::MenuDevice;
    default:
      return Page::Menu;
  }
}

void begin_net_draft() {
  copy_fit(draft_ssid, sizeof(draft_ssid), wifi_ssid);
  copy_fit(draft_pass, sizeof(draft_pass), wifi_pass);
  copy_fit(draft_host, sizeof(draft_host), mqtt_host);
  copy_fit(draft_topic, sizeof(draft_topic), mqtt_topic);
  draft_port = mqtt_port;
}

void net_from_settings() { net_apply(wifi_ssid, wifi_pass, mqtt_host, mqtt_port, mqtt_topic); }

void go(Page next, bool commit) {
  pad.open = false;
  charge_view = ChargeView::Main;
  name_digits = false;
  net_field = NetField::None;
  net_keys = NetKeys::Letters;
  net_upper = true;
  url_keys = false;
  url_symbols = false;
  url_bad = false;
  if (setup_page(page)) {
    if (commit) {
      prefs_save();
    } else {
      restore_edit();
    }
  }
  if (next == Page::Hand || next == Page::Auto || menu_page(next)) {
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
  if (next == Page::Net) {
    begin_net_draft();
  }
  if (next == Page::Charge) {
    charge_note[0] = '\0';
  }
  page = next;
  ui_clear_capture();
}

void leave_setup(bool commit) { go(section_for(page), commit); }

bool mode_bar() {
  const bool setup = ui_button(UI_MODE_SETUP, 6, 4, 100, 42, "Setup", page != Page::Hand && page != Page::Auto && page != Page::Boot);
  const bool automatik = ui_button(UI_MODE_AUTO, 110, 4, 100, 42, "Auto", page == Page::Auto);
  const bool hand = ui_button(UI_MODE_HAND, 214, 4, 100, 42, "Hand", page == Page::Hand);
  if (page == Page::UpdatePrompt && update_forced()) {
    return false;
  }
  if (page == Page::UpdatePrompt && (setup || automatik || hand)) {
    update_dismiss();
  }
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

  if (servo_aktiv) {
    const float remaining = static_cast<float>(ziel - rel);
    if (remaining <= kFineDose) {
      winkel = static_cast<int>((winkel_max * remaining) / kFineDose);
    } else {
      winkel = winkel_max;
    }
    if (remaining > 0 && winkel < winkel_fein) {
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

void pad_digit(char digit) {
  if (pad.length == 1 && pad.digits[0] == '0') {
    pad.digits[0] = digit;
    pad.digits[1] = '\0';
    return;
  }
  if (pad.length >= 5) {
    return;
  }
  pad.digits[pad.length++] = digit;
  pad.digits[pad.length] = '\0';
}

void pad_open(PadField field, const char* title, int value, int min_value, int max_value, int aux) {
  pad.open = true;
  pad.field = field;
  pad.title = title;
  pad.min_value = min_value;
  pad.max_value = max_value;
  pad.aux = aux;
  pad.allow_sign = min_value < 0;
  pad.negative = value < 0;
  const int mag = value < 0 ? -value : value;
  snprintf(pad.digits, sizeof(pad.digits), "%d", mag);
  pad.length = static_cast<int>(strlen(pad.digits));
  ui_clear_capture();
}

int pad_parse() {
  int mag = 0;
  for (int i = 0; i < pad.length; ++i) {
    mag = mag * 10 + (pad.digits[i] - '0');
  }
  if (pad.allow_sign && pad.negative) {
    mag = -mag;
  }
  if (mag < pad.min_value) {
    mag = pad.min_value;
  }
  if (mag > pad.max_value) {
    mag = pad.max_value;
  }
  return mag;
}

void pad_apply(int value) {
  switch (pad.field) {
    case PadField::Korrektur:
      korrektur = value;
      break;
    case PadField::Fuell:
      if (pad.aux >= 0 && pad.aux < 5) {
        glasses[pad.aux].weight = value;
      }
      break;
    case PadField::Toleranz:
      glastoleranz = value;
      break;
    case PadField::Kulanz:
      kulanz = value;
      break;
    case PadField::WinkelMin:
      winkel_min = value;
      if (livesetup) {
        hw_servo_write(winkel_min);
      }
      break;
    case PadField::WinkelFein:
      winkel_fein = value;
      if (livesetup) {
        hw_servo_write(winkel_fein);
      }
      break;
    case PadField::WinkelMax:
      winkel_max = value;
      if (livesetup) {
        hw_servo_write(winkel_max);
      }
      break;
    case PadField::Kali:
      kali_gewicht = value;
      break;
    case PadField::Port:
      draft_port = value;
      break;
    case PadField::None:
      break;
  }
  hw_valve_limits(winkel_min, winkel_max);
}

void draw_pad() {
  ui_text(8, 78, pad.title, 2, COL_TEXT);
  if (pad.length == 0) {
    snprintf(line, sizeof(line), "%s", pad.allow_sign && pad.negative ? "-" : "0");
  } else if (pad.allow_sign) {
    snprintf(line, sizeof(line), "%s%s", pad.negative ? "-" : "+", pad.digits);
  } else {
    snprintf(line, sizeof(line), "%s", pad.digits);
  }
  ui_text(16, 108, line, 3, COL_AMBER);
  snprintf(line, sizeof(line), "Bereich %d bis %d", pad.min_value, pad.max_value);
  ui_text(8, 140, line, 1, COL_DIM);

  const int x0 = 8;
  const int bw = 96;
  const int bh = 50;
  const int gap = 8;
  const int y0 = 158;
  const char* labels[9] = {"1", "2", "3", "4", "5", "6", "7", "8", "9"};
  for (int i = 0; i < 9; ++i) {
    const int col = i % 3;
    const int row = i / 3;
    if (ui_button(UI_PAD_1 + i, x0 + col * (bw + gap), y0 + row * (bh + gap), bw, bh, labels[i], false)) {
      pad_digit(labels[i][0]);
    }
  }
  const int row3 = y0 + 3 * (bh + gap);
  if (pad.allow_sign && ui_button(UI_PAD_SIGN, x0, row3, bw, bh, pad.negative ? "-" : "+", false)) {
    pad.negative = !pad.negative;
  }
  if (ui_button(UI_PAD_0, x0 + (bw + gap), row3, bw, bh, "0", false)) {
    pad_digit('0');
  }
  if (ui_button(UI_PAD_BACK, x0 + 2 * (bw + gap), row3, bw, bh, "<", false)) {
    if (pad.length > 0) {
      pad.digits[--pad.length] = '\0';
    }
  }
  const int y_act = row3 + bh + gap;
  if (ui_button(UI_PAD_CANCEL, 8, y_act, 148, bh, "Abbruch", false)) {
    pad.open = false;
  }
  if (ui_button(UI_PAD_OK, 164, y_act, 148, bh, "OK", false)) {
    pad_apply(pad_parse());
    pad.open = false;
  }
}

void draw_boot() {
  ui_text(16, 70, "HaniMandl", 3, COL_TEXT);
  ui_text(16, 120, "WT32-SC01", 2, COL_AMBER);
  ui_text(16, 170, simulate_hw ? "Simulation an" : "Hardware an", 2, COL_TEXT);
  ui_text(16, 220, "Display und Touch sind echt.", 1, COL_DIM);
  ui_text(16, 250, simulate_hw ? "Keine Waage erkannt." : "Waage erkannt.", 1, COL_DIM);
  ui_text(16, 270, "Menueschalter gilt bis Neustart.", 1, COL_DIM);
  ui_text(16, 320, "Tippen startet die Bedienung", 2, COL_TEXT);
  const bool online = wifi_ssid[0] != '\0';
  if (online && !update_settled() && !ui_tapped() && millis() - boot_ms < 8000) {
    ui_text(16, 360, "Pruefe Update", 1, COL_DIM);
    return;
  }
  if (update_wants_prompt()) {
    go(Page::UpdatePrompt, false);
    return;
  }
  if (ui_tapped() || millis() - boot_ms > 2500) {
    go(Page::Hand, false);
  }
}

bool group_item(int index, const char* label, bool selected = false) {
  return ui_button(UI_ROW + index, 8, 112 + index * 58, 304, 50, label, selected);
}

void draw_menu() {
  if (ui_button(UI_ROW, 8, 78, 304, 70, "Update", false, true)) {
    go(Page::Update, false);
    return;
  }
  if (ui_button(UI_ROW + 1, 8, 168, 304, 72, "Abfuellen", false)) {
    go(Page::MenuFill, false);
    return;
  }
  if (ui_button(UI_ROW + 2, 8, 252, 304, 72, "Maschine", false)) {
    go(Page::MenuMachine, false);
    return;
  }
  if (ui_button(UI_ROW + 3, 8, 336, 304, 72, "Geraet", false)) {
    go(Page::MenuDevice, false);
  }
}

void draw_menu_fill() {
  ui_text(8, 74, "Abfuellen", 2, COL_TEXT);
  if (group_item(0, "Tara")) {
    go(Page::Tara, false);
    return;
  }
  if (group_item(1, "Fuellmenge")) {
    go(Page::Fuell, false);
    return;
  }
  if (group_item(2, "Charge")) {
    go(Page::Charge, false);
    return;
  }
  if (group_item(3, "Zaehler")) {
    counter_trip = false;
    go(Page::Counter, false);
    return;
  }
  if (group_item(4, "Zaehler Trip")) {
    counter_trip = true;
    go(Page::Trip, false);
    return;
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_menu_machine() {
  ui_text(8, 74, "Maschine", 2, COL_TEXT);
  if (group_item(0, "Kalibrieren")) {
    go(Page::Cal, false);
    return;
  }
  if (group_item(1, "Korrektur")) {
    go(Page::Korrektur, false);
    return;
  }
  if (group_item(2, "Automatik")) {
    go(Page::AutoSet, false);
    return;
  }
  if (group_item(3, "Servowinkel")) {
    go(Page::Servo, false);
    return;
  }
  if (group_item(4, "Parameter")) {
    go(Page::Param, false);
    return;
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_menu_device() {
  ui_text(8, 74, "Geraet", 2, COL_TEXT);
  if (group_item(0, "Netzwerk")) {
    go(Page::Net, false);
    return;
  }
  if (group_item(1, "Speicher loeschen")) {
    go(Page::Clear, false);
    return;
  }
  snprintf(line, sizeof(line), "Simulation: %s", simulate_hw ? "ein" : "aus");
  if (group_item(2, line, simulate_hw)) {
    hw_set_simulate(!simulate_hw);
    if (!simulate_hw) {
      hw_scale_apply(faktor, gewicht_leer);
    }
    hw_valve_limits(winkel_min, winkel_max);
    hw_servo_write(winkel_min);
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, false);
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
    leave_setup(true);
  }
}

void draw_cal() {
  if (pad.open) {
    draw_pad();
    return;
  }
  ui_text(8, 90, "Kalibrieren", 2, COL_TEXT);
  if (simulate_hw) {
    ui_text(8, 150, "Simulation,", 2, COL_AMBER);
    ui_text(8, 182, "keine Kalibrierung.", 2, COL_TEXT);
    ui_text(8, 230, "Es wird nichts gespeichert.", 1, COL_DIM);
  } else if (!hw_scale_present()) {
    ui_text(8, 160, "Keine Waage.", 2, COL_TEXT);
  } else if (cal_step == 1 || cal_step == 3) {
    ui_text(8, 150, "Warte auf stabilen Messwert", 1, COL_TEXT);
    double mean = 0, drift = 0, range = 0;
    if (cal_collect(&mean, &drift, &range, faktor)) {
      if (cal_step == 1) {
        cal_zero = lround(mean);
        cal_zero_drift = drift;
        cal_zero_range = range;
        cal_step = 2;
      } else {
        const double next = (mean - cal_zero) / kali_gewicht;
        const double magnitude = fabs(next);
        if (!isfinite(next) || magnitude == 0 ||
            drift > 0.3 * magnitude || range > 2.0 * magnitude ||
            cal_zero_drift > 0.3 * magnitude || cal_zero_range > 2.0 * magnitude) {
          cal_step = 5;
        } else {
          faktor = static_cast<float>(next);
          gewicht_leer = cal_zero;
          hw_scale_apply(faktor, gewicht_leer);
          leave_setup(true);
          return;
        }
      }
    }
  } else if (cal_step >= 4) {
    ui_text(8, 150, cal_step == 4 ? "Keine Messwerte." : "Messung nicht stabil.", 1, COL_AMBER);
    if (ui_button(UI_OK, 8, 360, 304, 44, "Neu starten", false)) {
      cal_step = 0;
    }
  } else if (cal_step == 0) {
    ui_text(8, 150, "Waage leeren,", 2, COL_TEXT);
    ui_text(8, 182, "dann OK.", 2, COL_TEXT);
    if (ui_button(UI_OK, 8, 360, 304, 44, "OK", false)) {
      cal_noise = 1;
      cal_noise_known = false;
      cal_start(1);
    }
  } else {
    ui_text(8, 150, "Gewicht aufstellen, dann OK.", 1, COL_DIM);
    snprintf(line, sizeof(line), "Eichgewicht %dg", kali_gewicht);
    if (ui_button(UI_ROW, 8, 220, 304, 48, line, false)) {
      pad_open(PadField::Kali, "Eichgewicht", kali_gewicht, 100, 2000, 0);
    }
    if (ui_button(UI_OK, 8, 360, 304, 44, "OK", false)) {
      cal_start(3);
    }
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    leave_setup(false);
  }
}

void draw_korrektur() {
  if (pad.open) {
    draw_pad();
    return;
  }
  ui_text(8, 90, "Korrektur", 2, COL_TEXT);
  snprintf(line, sizeof(line), "%d g", korrektur);
  if (ui_button(UI_ROW, 8, 140, 304, 64, line, false)) {
    pad_open(PadField::Korrektur, "Korrektur", korrektur, -90, 20, 0);
  }
  snprintf(line, sizeof(line), "vorher: %d g", snap.korrektur);
  ui_text(8, 230, line, 2, COL_DIM);
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    leave_setup(true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    leave_setup(false);
  }
}

void draw_fuell() {
  if (pad.open) {
    draw_pad();
    return;
  }
  ui_text(8, 78, "Fuellmenge", 2, COL_TEXT);
  for (int i = 0; i < 5; ++i) {
    snprintf(line, sizeof(line), "%4dg %s", glasses[i].weight, kTypes[glasses[i].type]);
    if (ui_button(UI_ROW + i, 8, 112 + i * 36, 220, 34, line, i == glass_index)) {
      if (glass_index == i) {
        pad_open(PadField::Fuell, "Fuellmenge", glasses[i].weight, 1, kMaxWeight, i);
      } else {
        glass_index = i;
      }
    }
  }
  if (ui_button(UI_TYPE, 236, 112, 76, 34, "Typ", false)) {
    glasses[glass_index].type = (glasses[glass_index].type + 1) % 3;
  }
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    leave_setup(true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    leave_setup(false);
  }
}

void draw_autoset() {
  if (pad.open) {
    draw_pad();
    return;
  }
  ui_text(8, 78, "Automatik", 2, COL_TEXT);
  snprintf(line, sizeof(line), "Glastoleranz %d g", glastoleranz);
  if (ui_button(UI_ROW + 0, 8, 140, 304, 44, line, false)) {
    pad_open(PadField::Toleranz, "Glastoleranz", glastoleranz, 0, 99, 0);
  }
  snprintf(line, sizeof(line), "Autokorrektur %s", autokorrektur ? "ein" : "aus");
  if (ui_button(UI_ROW + 1, 8, 196, 304, 44, line, false)) {
    autokorrektur = autokorrektur ? 0 : 1;
  }
  snprintf(line, sizeof(line), "Kulanz %d g", kulanz);
  if (ui_button(UI_ROW + 2, 8, 252, 304, 44, line, false)) {
    pad_open(PadField::Kulanz, "Kulanz", kulanz, 0, 99, 0);
  }
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    leave_setup(true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    leave_setup(false);
  }
}

void draw_servo() {
  if (pad.open) {
    draw_pad();
    return;
  }
  ui_text(8, 78, "Servowinkel", 2, COL_TEXT);
  snprintf(line, sizeof(line), "Livesetup %s", livesetup ? "ein" : "aus");
  if (ui_button(UI_ROW + 0, 8, 116, 304, 36, line, false)) {
    livesetup = !livesetup;
    if (!livesetup) {
      hw_servo_write(winkel_min);
    }
  }
  snprintf(line, sizeof(line), "Minimum %d", winkel_min);
  if (ui_button(UI_ROW + 1, 8, 160, 304, 36, line, false)) {
    pad_open(PadField::WinkelMin, "Minimum", winkel_min, 0, winkel_fein, 0);
  }
  snprintf(line, sizeof(line), "Feindos. %d", winkel_fein);
  if (ui_button(UI_ROW + 2, 8, 204, 304, 36, line, false)) {
    pad_open(PadField::WinkelFein, "Feindosierung", winkel_fein, winkel_min, winkel_max, 0);
  }
  snprintf(line, sizeof(line), "Maximum %d", winkel_max);
  if (ui_button(UI_ROW + 3, 8, 248, 304, 36, line, false)) {
    pad_open(PadField::WinkelMax, "Maximum", winkel_max, winkel_fein, 180, 0);
  }
  hw_valve_limits(winkel_min, winkel_max);
  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    livesetup = false;
    hw_servo_write(winkel_min);
    leave_setup(true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    leave_setup(false);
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
    leave_setup(true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    leave_setup(false);
  }
}

int net_limit() {
  return net_field == NetField::Ssid ? kSsidLen : kPassLen;
}

bool net_allowed(char c) {
  const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
  const bool digit = c >= '0' && c <= '9';
  switch (net_field) {
    case NetField::Ssid:
      return letter || digit || c == ' ' || c == '-' || c == '_' || c == '.';
    case NetField::Pass:
      return letter || digit || c == ' ' || c == '-' || c == '_' || c == '.' || c == ',' || c == ':' || c == '@' ||
             c == '#' || c == '+' || c == '*' || c == '=' || c == '!' || c == '?' || c == '/';
    case NetField::Host:
      return letter || digit || c == '.' || c == '-';
    case NetField::Topic:
      return letter || digit || c == '/' || c == '-' || c == '_';
    case NetField::None:
      return false;
  }
  return false;
}

const char* net_symbols() {
  switch (net_field) {
    case NetField::Ssid:
      return "-_.";
    case NetField::Pass:
      return "-_.,:@#+*=!?/";
    case NetField::Host:
      return ".-";
    case NetField::Topic:
      return "/-_";
    case NetField::None:
      return "";
  }
  return "";
}

bool net_space() { return net_field == NetField::Ssid || net_field == NetField::Pass; }

void net_push(char c) {
  if (!net_allowed(c) || net_len >= net_limit()) {
    return;
  }
  net_edit[net_len++] = c;
  net_edit[net_len] = '\0';
}

void net_edit_begin(NetField field) {
  const char* src = "";
  if (field == NetField::Ssid) src = draft_ssid;
  if (field == NetField::Host) src = draft_host;
  if (field == NetField::Topic) src = draft_topic;
  copy_fit(net_edit, sizeof(net_edit), src);
  net_len = static_cast<int>(strlen(net_edit));
  net_field = field;
  net_keys = NetKeys::Letters;
  net_upper = true;
  ui_clear_capture();
}

void net_edit_commit() {
  if (net_field == NetField::Ssid) copy_fit(draft_ssid, sizeof(draft_ssid), net_edit);
  if (net_field == NetField::Pass) copy_fit(draft_pass, sizeof(draft_pass), net_edit);
  if (net_field == NetField::Host) copy_fit(draft_host, sizeof(draft_host), net_edit);
  if (net_field == NetField::Topic) copy_fit(draft_topic, sizeof(draft_topic), net_edit);
  net_field = NetField::None;
  net_keys = NetKeys::Letters;
}

constexpr int kKeyW = 28;
constexpr int kKeyH = 38;
constexpr int kKeyGap = 3;
constexpr int kPhoneRowW = 10 * kKeyW + 9 * kKeyGap;
constexpr int kPhoneX = (320 - kPhoneRowW) / 2;
constexpr int kPhoneY = 243;

int phone_y(int row) { return kPhoneY + row * (kKeyH + kKeyGap); }

int phone_center_x(int count, int index) {
  const int width = count * kKeyW + (count - 1) * kKeyGap;
  const int start = kPhoneX + (kPhoneRowW - width) / 2;
  return start + index * (kKeyW + kKeyGap);
}

void phone_chars(int row, const char* chars, int id_base, bool upper, void (*push)(char)) {
  const int count = static_cast<int>(strlen(chars));
  const int y = phone_y(row);
  for (int i = 0; i < count; ++i) {
    char c = chars[i];
    if (!upper && c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    char label[2] = {c, '\0'};
    if (ui_button(id_base + i, phone_center_x(count, i), y, kKeyW, kKeyH, label, false)) {
      push(c);
    }
  }
}

void phone_chars_at(int x, int y, const char* chars, int id_base, bool upper, void (*push)(char)) {
  const int count = static_cast<int>(strlen(chars));
  for (int i = 0; i < count; ++i) {
    char c = chars[i];
    if (!upper && c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    char label[2] = {c, '\0'};
    if (ui_button(id_base + i, x + i * (kKeyW + kKeyGap), y, kKeyW, kKeyH, label, false)) {
      push(c);
    }
  }
}

void phone_symbols(const char* symbols, void (*push)(char)) {
  char row_a[11] = {};
  char row_b[11] = {};
  const int count = static_cast<int>(strlen(symbols));
  const int first = count > 10 ? 10 : count;
  memcpy(row_a, symbols, static_cast<size_t>(first));
  const int second = count - first;
  if (second > 0) {
    memcpy(row_b, symbols + first, static_cast<size_t>(second));
  }
  if (first > 0) {
    phone_chars(1, row_a, 480, true, push);
  }
  if (second > 0) {
    phone_chars(2, row_b, 490, true, push);
  }
}

bool phone_bottom(bool symbols, bool want_space, bool want_backspace, void (*push)(char), bool* erased) {
  const int y = phone_y(3);
  const bool mode = ui_button(452, kPhoneX, y, 72, kKeyH, symbols ? "ABC" : "123", false);
  int right = kPhoneX + kPhoneRowW;
  if (want_backspace) {
    right -= 44;
    if (ui_button(451, right, y, 44, kKeyH, "<", false)) {
      *erased = true;
    }
    right -= kKeyGap;
  }
  if (want_space) {
    const int x = kPhoneX + 72 + kKeyGap;
    const int w = right - x;
    if (w >= 40 && ui_button(453, x, y, w, kKeyH, "Leer", false)) {
      push(' ');
    }
  }
  return mode;
}

void draw_net_keys() {
  const char* title = "Text";
  if (net_field == NetField::Ssid) title = "WLAN-Name";
  if (net_field == NetField::Pass) title = "Passwort";
  if (net_field == NetField::Host) title = "Broker";
  if (net_field == NetField::Topic) title = "Topic";
  ui_text(8, 70, title, 2, COL_TEXT);
  if (net_len == 0) {
    ui_text(8, 100, "_", 2, COL_DIM);
  } else {
    const char* shown = net_len > 26 ? net_edit + (net_len - 26) : net_edit;
    ui_text(8, 100, shown, 2, COL_AMBER);
  }
  if (net_field == NetField::Pass && net_len == 0 && draft_pass[0] != '\0') {
    ui_text(8, 132, "Neu eingeben. Leer loescht.", 1, COL_DIM);
  }

  bool erased = false;
  if (net_keys == NetKeys::Letters) {
    phone_chars(0, "QWERTZUIOP", 400, net_upper, net_push);
    phone_chars(1, "ASDFGHJKL", 410, net_upper, net_push);
    const int y = phone_y(2);
    if (ui_button(450, kPhoneX, y, 44, kKeyH, "Aa", net_upper)) {
      net_upper = !net_upper;
    }
    phone_chars_at(kPhoneX + 44 + kKeyGap, y, "YXCVBNM", 419, net_upper, net_push);
    if (ui_button(451, kPhoneX + kPhoneRowW - 44, y, 44, kKeyH, "<", false)) {
      erased = true;
    }
    if (phone_bottom(false, net_space(), false, net_push, &erased)) {
      net_keys = NetKeys::Symbols;
    }
  } else {
    phone_chars(0, "1234567890", 430, true, net_push);
    phone_symbols(net_symbols(), net_push);
    if (phone_bottom(true, net_space(), true, net_push, &erased)) {
      net_keys = NetKeys::Letters;
    }
  }
  if (erased && net_len > 0) {
    net_edit[--net_len] = '\0';
  }

  if (ui_button(UI_PAD_CANCEL, 8, 416, 148, 44, "Abbruch", false)) {
    net_field = NetField::None;
    net_keys = NetKeys::Letters;
  }
  if (ui_button(UI_PAD_OK, 164, 416, 148, 44, "OK", false)) {
    net_edit_commit();
  }
}

void field_label(const char* prefix, const char* value, const char* empty) {
  if (value[0] == '\0') {
    snprintf(line, sizeof(line), "%s: %s", prefix, empty);
    return;
  }
  const int n = static_cast<int>(strlen(value));
  if (n <= 16) {
    snprintf(line, sizeof(line), "%s: %s", prefix, value);
    return;
  }
  snprintf(line, sizeof(line), "%s: ...%s", prefix, value + (n - 12));
}

void draw_net() {
  if (pad.open) {
    draw_pad();
    return;
  }
  if (net_field != NetField::None) {
    draw_net_keys();
    return;
  }

  ui_text(8, 68, "Netzwerk", 2, COL_TEXT);
  field_label("WLAN", draft_ssid, "leer");
  if (ui_button(UI_ROW + 1, 8, 100, 304, 40, line, false)) {
    net_edit_begin(NetField::Ssid);
    return;
  }
  snprintf(line, sizeof(line), "Passwort: %s", draft_pass[0] == '\0' ? "leer" : "gesetzt");
  if (ui_button(UI_ROW + 2, 8, 146, 304, 40, line, false)) {
    net_edit_begin(NetField::Pass);
    return;
  }
  field_label("Broker", draft_host, "leer");
  if (ui_button(UI_ROW + 3, 8, 192, 304, 40, line, false)) {
    net_edit_begin(NetField::Host);
    return;
  }
  snprintf(line, sizeof(line), "Port: %d", draft_port);
  if (ui_button(UI_ROW + 4, 8, 238, 304, 40, line, false)) {
    pad_open(PadField::Port, "Port", draft_port, 1, 65535, 0);
    return;
  }
  field_label("Topic", draft_topic, "leer");
  if (ui_button(UI_ROW + 5, 8, 284, 304, 40, line, false)) {
    net_edit_begin(NetField::Topic);
    return;
  }

  if (!net_wifi_started() || wifi_ssid[0] == '\0') {
    ui_text(8, 340, "WLAN aus", 1, COL_DIM);
  } else if (net_wifi_connected()) {
    char ip[20];
    net_ip_text(ip, sizeof(ip));
    snprintf(line, sizeof(line), "WLAN %s", ip);
    ui_text(8, 340, line, 1, COL_OK);
  } else {
    ui_text(8, 340, "WLAN sucht", 1, COL_AMBER);
  }
  if (mqtt_host[0] == '\0') {
    ui_text(8, 358, "Broker aus", 1, COL_DIM);
  } else if (mqtt_topic[0] == '\0') {
    ui_text(8, 358, "Topic fehlt", 1, COL_AMBER);
  } else if (net_mqtt_connected()) {
    ui_text(8, 358, "Broker verbunden", 1, COL_OK);
  } else if (!net_wifi_connected()) {
    ui_text(8, 358, "Broker wartet", 1, COL_DIM);
  } else {
    ui_text(8, 358, "Broker sucht", 1, COL_AMBER);
  }
  ui_text(8, 384, "Hello geht an das Topic.", 1, COL_DIM);

  if (ui_button(UI_OK, 8, 416, 148, 44, "OK", false)) {
    copy_fit(wifi_ssid, sizeof(wifi_ssid), draft_ssid);
    copy_fit(wifi_pass, sizeof(wifi_pass), draft_pass);
    copy_fit(mqtt_host, sizeof(mqtt_host), draft_host);
    copy_fit(mqtt_topic, sizeof(mqtt_topic), draft_topic);
    mqtt_port = static_cast<uint16_t>(draft_port);
    net_from_settings();
    leave_setup(true);
  }
  if (ui_button(UI_BACK, 164, 416, 148, 44, "Zurueck", false)) {
    leave_setup(false);
  }
}

void name_push(char digit) {
  if (name_len >= kChargeLen) {
    return;
  }
  name_edit[name_len++] = digit;
  name_edit[name_len] = '\0';
}

bool store_closed_charge() {
  if (trip_total() == 0) {
    return true;
  }
  if (closed_count >= kChargeMax) {
    return false;
  }
  ClosedCharge& slot = closed_charges[closed_count];
  memset(&slot, 0, sizeof(slot));
  copy_charge_name(slot.name, charge_name);
  for (int i = 0; i < 5; ++i) {
    int pieces = glasses[i].trip;
    if (pieces > 32767) {
      pieces = 32767;
    }
    slot.weight[i] = static_cast<int16_t>(glasses[i].weight);
    slot.type[i] = static_cast<int16_t>(glasses[i].type);
    slot.count[i] = static_cast<int16_t>(pieces);
  }
  ++closed_count;
  return true;
}

void clear_active_charge() {
  charge_name[0] = '\0';
  clear_trips();
  charge_view = ChargeView::Main;
}

int closed_pieces(const ClosedCharge& slot) {
  int sum = 0;
  for (int i = 0; i < 5; ++i) {
    sum += slot.count[i];
  }
  return sum;
}

void remove_closed_charge(int index) {
  if (index < 0 || index >= closed_count) {
    return;
  }
  for (int i = index; i < closed_count - 1; ++i) {
    closed_charges[i] = closed_charges[i + 1];
  }
  --closed_count;
  memset(&closed_charges[closed_count], 0, sizeof(ClosedCharge));
  if (closed_pick == index) {
    closed_pick = -1;
  } else if (closed_pick > index) {
    --closed_pick;
  }
  charge_full = false;
}

void set_charge_note(const char* text) {
  copy_fit(charge_note, sizeof(charge_note), text);
}

bool charge_topic(char* dest, size_t size, const char* name) {
  if (mqtt_topic[0] == '\0' || name == nullptr || name[0] == '\0') {
    return false;
  }
  size_t len = strlen(mqtt_topic);
  while (len > 0 && mqtt_topic[len - 1] == '/') {
    --len;
  }
  const int wrote = snprintf(dest, size, "%.*s/Charge/%s", static_cast<int>(len), mqtt_topic, name);
  return wrote > 0 && static_cast<size_t>(wrote) < size;
}

bool charge_payload(char* dest, size_t size, const ClosedCharge& slot) {
  size_t used = 0;
  int wrote = snprintf(dest, size, "[");
  if (wrote < 0 || static_cast<size_t>(wrote) >= size) {
    return false;
  }
  used = static_cast<size_t>(wrote);
  for (int i = 0; i < 5; ++i) {
    const int type_index = slot.type[i];
    const char* type = type_index >= 0 && type_index <= 2 ? kTypes[type_index] : "?";
    wrote = snprintf(dest + used, size - used, "%s{\"type\":\"%s\",\"size\":%d,\"count\":%d}", i == 0 ? "" : ",", type,
                     static_cast<int>(slot.weight[i]), static_cast<int>(slot.count[i]));
    if (wrote < 0 || static_cast<size_t>(wrote) >= size - used) {
      return false;
    }
    used += static_cast<size_t>(wrote);
  }
  wrote = snprintf(dest + used, size - used, "]");
  return wrote > 0 && static_cast<size_t>(wrote) < size - used;
}

// Retain bleibt vorerst an und kann spaeter abgeschaltet werden.
constexpr bool kChargeRetain = true;

bool send_closed_charge(int index) {
  if (servo_aktiv != 0 || index < 0 || index >= closed_count) {
    return false;
  }
  char topic[96];
  char payload[320];
  const ClosedCharge& slot = closed_charges[index];
  if (!charge_topic(topic, sizeof(topic), slot.name) || !charge_payload(payload, sizeof(payload), slot)) {
    return false;
  }
  const bool ok = net_publish(topic, payload, kChargeRetain);
  Serial.printf("Charge %s %s\n", slot.name, ok ? "gesendet" : "nicht gesendet");
  return ok;
}

void send_selected_closed() {
  if (send_closed_charge(closed_pick)) {
    remove_closed_charge(closed_pick);
    set_charge_note("Gesendet");
  } else {
    set_charge_note("Nicht gesendet");
  }
}

void send_all_closed() {
  bool any = false;
  bool failed = false;
  for (int i = closed_count - 1; i >= 0; --i) {
    if (send_closed_charge(i)) {
      remove_closed_charge(i);
      any = true;
    } else {
      failed = true;
      break;
    }
  }
  if (failed) {
    set_charge_note("Nicht gesendet");
  } else if (any) {
    set_charge_note("Gesendet");
  }
}

void draw_charge_keys() {
  ui_text(8, 70, "Chargenname", 2, COL_TEXT);
  if (name_len == 0) {
    ui_text(8, 100, "_", 2, COL_DIM);
  } else {
    ui_text(8, 100, name_edit, 2, COL_AMBER);
  }

  bool erased = false;
  if (!name_digits) {
    phone_chars(0, "QWERTZUIOP", 400, true, name_push);
    phone_chars(1, "ASDFGHJKL", 410, true, name_push);
    const int y = phone_y(2);
    phone_chars_at(kPhoneX + 44 + kKeyGap, y, "YXCVBNM", 419, true, name_push);
    if (ui_button(451, kPhoneX + kPhoneRowW - 44, y, 44, kKeyH, "<", false)) {
      erased = true;
    }
    if (phone_bottom(false, false, false, name_push, &erased)) {
      name_digits = true;
    }
  } else {
    phone_chars(0, "1234567890", 430, true, name_push);
    phone_symbols("-_", name_push);
    if (phone_bottom(true, false, true, name_push, &erased)) {
      name_digits = false;
    }
  }
  if (erased && name_len > 0) {
    name_edit[--name_len] = '\0';
  }

  if (ui_button(UI_PAD_CANCEL, 8, 416, 148, 44, "Abbruch", false)) {
    charge_view = ChargeView::Main;
    name_digits = false;
  }
  if (ui_button(UI_PAD_OK, 164, 416, 148, 44, "OK", false) && name_len > 0) {
    copy_charge_name(pending_name, name_edit);
    name_digits = false;
    if (trip_total() > 0) {
      charge_view = ChargeView::Adopt;
    } else {
      copy_charge_name(charge_name, pending_name);
      charge_view = ChargeView::Main;
    }
  }
}

void draw_charge_main() {
  ui_text(8, 68, "Charge", 2, COL_TEXT);
  if (charge_name[0] == '\0') {
    ui_text(8, 96, "keine Charge", 2, COL_ALERT);
  } else {
    ui_text(8, 96, charge_name, 2, COL_AMBER);
  }
  if (charge_note[0] != '\0') {
    ui_text(170, 78, charge_note, 1, charge_note[0] == 'G' ? COL_OK : COL_ALERT);
  }
  if (charge_full) {
    ui_text(170, 100, "Liste voll", 1, COL_ALERT);
  }
  for (int i = 0; i < 5; ++i) {
    const int y = 132 + i * 36;
    snprintf(line, sizeof(line), "%4dg %s %d", glasses[i].weight, kTypes[glasses[i].type], glasses[i].trip);
    ui_text(8, y + 8, line, 2, COL_TEXT);
    if (ui_button(UI_ROW + 20 + i, 210, y, 48, 32, "-", false) && glasses[i].trip > 0) {
      --glasses[i].trip;
    }
    if (ui_button(UI_ROW + 30 + i, 264, y, 48, 32, "+", false) && glasses[i].trip < 9999) {
      ++glasses[i].trip;
    }
  }
  if (ui_button(UI_ROW + 15, 8, 316, 304, 36, "Abgeschlossen", false)) {
    closed_pick = -1;
    charge_view = ChargeView::List;
  }
  if (charge_name[0] == '\0') {
    if (ui_button(UI_ROW + 16, 8, 358, 304, 40, "Name setzen", false)) {
      name_len = 0;
      name_edit[0] = '\0';
      name_digits = false;
      charge_view = ChargeView::Name;
    }
  } else {
    if (ui_button(UI_ROW + 17, 8, 358, 148, 40, "Beenden", false)) {
      charge_view = ChargeView::CloseAsk;
    }
    if (ui_button(UI_ROW + 18, 164, 358, 148, 40, "Loeschen", false)) {
      charge_view = ChargeView::DeleteAsk;
    }
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    leave_setup(true);
  }
}

void draw_charge() {
  if (charge_view == ChargeView::Name) {
    draw_charge_keys();
  } else if (charge_view == ChargeView::Adopt) {
    ui_text(8, 80, "Charge setzen", 2, COL_TEXT);
    snprintf(line, sizeof(line), "%d Stueck gezaehlt", trip_total());
    ui_text(8, 130, line, 2, COL_TEXT);
    ui_text(8, 170, pending_name, 2, COL_AMBER);
    if (ui_button(UI_ROW + 1, 8, 230, 304, 48, "Uebernehmen", false)) {
      copy_charge_name(charge_name, pending_name);
      charge_view = ChargeView::Main;
    }
    if (ui_button(UI_ROW + 2, 8, 290, 304, 48, "Verwerfen", false)) {
      copy_charge_name(charge_name, pending_name);
      clear_trips();
      charge_view = ChargeView::Main;
    }
    if (ui_button(UI_BACK, 8, 416, 304, 44, "Abbruch", false)) {
      charge_view = ChargeView::Main;
    }
  } else if (charge_view == ChargeView::CloseAsk) {
    ui_text(8, 90, "Charge beenden?", 2, COL_TEXT);
    ui_text(8, 140, charge_name, 2, COL_AMBER);
    ui_text(8, 190, "Die Stueckzahlen werden", 1, COL_DIM);
    ui_text(8, 210, "festgehalten und geleert.", 1, COL_DIM);
    if (ui_button(UI_OK, 8, 280, 304, 48, "Abschliessen", false)) {
      const bool had_pieces = trip_total() > 0;
      if (!had_pieces) {
        clear_active_charge();
        set_charge_note("");
      } else if (store_closed_charge()) {
        const int index = closed_count - 1;
        if (send_closed_charge(index)) {
          remove_closed_charge(index);
          set_charge_note("Gesendet");
        } else {
          set_charge_note("Nicht gesendet");
        }
        clear_active_charge();
        charge_full = false;
      } else {
        charge_full = true;
        charge_view = ChargeView::Main;
      }
    }
    if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
      charge_view = ChargeView::Main;
    }
  } else if (charge_view == ChargeView::DeleteAsk) {
    ui_text(8, 90, "Charge loeschen?", 2, COL_TEXT);
    ui_text(8, 140, charge_name, 2, COL_ALERT);
    ui_text(8, 190, "Name und Stueckzahlen", 1, COL_DIM);
    ui_text(8, 210, "werden verworfen.", 1, COL_DIM);
    if (ui_button(UI_RESET, 8, 280, 304, 48, "Loeschen", true)) {
      clear_active_charge();
    }
    if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
      charge_view = ChargeView::Main;
    }
  } else if (charge_view == ChargeView::List || charge_view == ChargeView::ListDelete) {
    ui_text(8, 68, "Abgeschlossen", 2, COL_TEXT);
    if (charge_note[0] != '\0') {
      ui_text(200, 78, charge_note, 1, charge_note[0] == 'G' ? COL_OK : COL_ALERT);
    }
    if (closed_count == 0) {
      ui_text(8, 140, "Keine Eintraege", 2, COL_DIM);
    }
    for (int i = 0; i < closed_count; ++i) {
      snprintf(line, sizeof(line), "%s  %d St", closed_charges[i].name, closed_pieces(closed_charges[i]));
      if (ui_button(UI_ROW + i, 8, 108 + i * 32, 304, 30, line, i == closed_pick)) {
        closed_pick = i;
      }
    }
    if (charge_view == ChargeView::ListDelete && closed_pick >= 0 && closed_pick < closed_count) {
      ui_text(8, 372, "Eintrag loeschen?", 2, COL_ALERT);
      if (ui_button(UI_RESET, 8, 408, 148, 40, "Loeschen", true)) {
        for (int i = closed_pick; i < closed_count - 1; ++i) {
          closed_charges[i] = closed_charges[i + 1];
        }
        --closed_count;
        memset(&closed_charges[closed_count], 0, sizeof(ClosedCharge));
        closed_pick = -1;
        charge_full = false;
        charge_view = ChargeView::List;
      }
      if (ui_button(UI_BACK, 164, 408, 148, 40, "Zurueck", false)) {
        charge_view = ChargeView::List;
      }
    } else {
      int send_index = -1;
      if (closed_pick >= 0 && closed_pick < closed_count) {
        send_index = closed_pick;
      } else if (closed_count == 1) {
        send_index = 0;
      }
      const bool half = closed_count > 1 && send_index >= 0;
      if (send_index >= 0 && ui_button(UI_OK, 8, 372, half ? 148 : 304, 36, "Senden", false)) {
        closed_pick = send_index;
        send_selected_closed();
      }
      if (closed_count > 1 &&
          ui_button(UI_NEXT, half ? 164 : 8, 372, half ? 148 : 304, 36, half ? "Alle" : "Alle senden", false)) {
        send_all_closed();
      }
      if (closed_pick >= 0 && ui_button(UI_RESET, 8, 416, 148, 44, "Loeschen", false)) {
        charge_view = ChargeView::ListDelete;
      }
      if (ui_button(UI_BACK, closed_pick >= 0 ? 164 : 8, 416, closed_pick >= 0 ? 148 : 304, 44, "Zurueck", false)) {
        charge_view = ChargeView::Main;
      }
    }
  } else {
    draw_charge_main();
  }
  prefs_save();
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
  } else if (!counter_trip) {
    ui_text(8, 150, "Zaehler zuruecksetzen?", 2, COL_TEXT);
    if (ui_button(UI_RESET, 8, 220, 304, 44, "Reset", false)) {
      for (int i = 0; i < 5; ++i) {
        glasses[i].count = 0;
      }
      prefs_save();
      leave_setup(true);
      return;
    }
  }
  const int max_step = counter_trip ? 2 : 3;
  if (counter_step > max_step) {
    counter_step = max_step;
  }
  if (counter_step < max_step && ui_button(UI_NEXT, 8, 360, 304, 44, "Weiter", false)) {
    counter_step++;
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    leave_setup(true);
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
    remember_edit();
    net_from_settings();
    leave_setup(false);
    return;
  }
  if (ui_button(UI_BACK, 8, 360, 304, 48, "Zurueck", false)) {
    leave_setup(false);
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

  if (hand) {
    snprintf(line, sizeof(line), "Oeffnung %d%%", oeffnung);
    ui_text(8, 176, line, 2, COL_TEXT);
    ui_slider(UI_SLIDER, 8, 214, 304, 52, &oeffnung, 0, 100, 1);
  } else if (!servo_aktiv) {
    snprintf(line, sizeof(line), "Korrektur %+d g", korrektur);
    ui_text(8, 188, line, 2, COL_DIM);
    snprintf(line, sizeof(line), "Glas %dg %s", glasses[glass_index].weight, kTypes[glasses[glass_index].type]);
    if (ui_button(UI_ROW, 8, 224, 304, 44, line, false)) {
      glass_index = (glass_index + 1) % 5;
    }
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

  if (!hand && charge_name[0] == '\0') {
    ui_text(8, 78, "keine Charge", 2, COL_ALERT);
  } else if (!hand) {
    snprintf(line, sizeof(line), "Charge %s", charge_name);
    ui_text(8, 78, line, 2, COL_TEXT);
  }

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
    const bool hide = !hand && auto_aktiv && !servo_aktiv && rel >= -5 && (rel - tara_glas) < ziel_ohne && blink;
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
    snprintf(line, sizeof(line), "%s", auto_aktiv ? "bereit" : "gestoppt");
    ui_text(8, 142, line, 2, auto_aktiv ? COL_OK : COL_DIM);
  }
}

void show_wrap(const char* text, int y, int rows, int width, uint16_t color) {
  if (text == nullptr || text[0] == '\0' || width < 1 || width > 36) {
    return;
  }
  for (int row = 0; row < rows; ++row) {
    const char* src = text + row * width;
    if (src[0] == '\0') {
      return;
    }
    char part[40];
    snprintf(part, sizeof(part), "%.*s", width, src);
    ui_text(8, y + row * 18, part, 1, color);
  }
}

const char* offer_text() {
  const char* msg = update_message();
  return msg[0] != '\0' ? msg : "Neue Fassung.";
}

void url_push(char c) {
  const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ':' || c == '/' ||
                  c == '.' || c == '-' || c == '_';
  if (!ok || url_len >= kUrlLen) {
    return;
  }
  url_edit[url_len++] = c;
  url_edit[url_len] = '\0';
  url_bad = false;
}

void draw_url_keys() {
  ui_text(8, 70, "Adresse", 2, COL_TEXT);
  show_wrap(url_edit[0] != '\0' ? url_edit : "_", 100, 3, 32, COL_AMBER);
  if (url_bad) {
    ui_text(8, 160, "Adresse ungueltig.", 1, COL_ALERT);
  }
  bool erased = false;
  if (!url_symbols) {
    phone_chars(0, "QWERTZUIOP", 400, url_upper, url_push);
    phone_chars(1, "ASDFGHJKL", 410, url_upper, url_push);
    const int y = phone_y(2);
    if (ui_button(450, kPhoneX, y, 44, kKeyH, "Aa", url_upper)) {
      url_upper = !url_upper;
    }
    phone_chars_at(kPhoneX + 44 + kKeyGap, y, "YXCVBNM", 419, url_upper, url_push);
    if (ui_button(451, kPhoneX + kPhoneRowW - 44, y, 44, kKeyH, "<", false)) {
      erased = true;
    }
    if (phone_bottom(false, false, false, url_push, &erased)) {
      url_symbols = true;
    }
  } else {
    phone_chars(0, "1234567890", 430, true, url_push);
    phone_symbols(":/.-_", url_push);
    if (phone_bottom(true, false, true, url_push, &erased)) {
      url_symbols = false;
    }
  }
  if (erased && url_len > 0) {
    url_edit[--url_len] = '\0';
    url_bad = false;
  }
  if (ui_button(UI_PAD_CANCEL, 8, 416, 148, 44, "Abbruch", false)) {
    url_keys = false;
    url_bad = false;
  }
  if (ui_button(UI_PAD_OK, 164, 416, 148, 44, "OK", false)) {
    if (update_save_url(url_edit)) {
      prefs_save();
      url_keys = false;
      url_bad = false;
    } else {
      url_bad = true;
    }
  }
}

void draw_update_progress() {
  ui_text(16, 90, "Update", 3, COL_TEXT);
  show_wrap(offer_text(), 150, 2, 36, COL_TEXT);
  const char* status = update_note();
  if (status[0] != '\0') {
    ui_text(16, 210, status, 2, COL_AMBER);
  }
  snprintf(line, sizeof(line), "%d %%", update_percent());
  ui_text(16, 260, line, 3, COL_TEXT);
  ui_progress(8, 320, 304, 22, update_progress_px(304), 0x2945, COL_OK);
  ui_text(16, 370, "Bitte warten.", 2, COL_DIM);
  update_progress_shown();
}

void draw_update() {
  ui_text(8, 74, "Update", 2, COL_TEXT);
  snprintf(line, sizeof(line), "%s   Fassung %lu", kDevice, static_cast<unsigned long>(kFirmwareVersion));
  ui_text(8, 108, line, 1, COL_DIM);
  const char* status = update_note();
  if (status[0] != '\0') {
    ui_text(8, 132, status, 1, update_failed() ? COL_ALERT : COL_DIM);
  }
  if (update_has_offer()) {
    snprintf(line, sizeof(line), "Neu %s", update_version_name());
    ui_text(8, 156, line, 2, COL_AMBER);
    show_wrap(offer_text(), 184, 2, 36, COL_TEXT);
  }
  if (ui_button(UI_ROW, 8, 230, 304, 46, "Suchen", false) && update_view() != 1) {
    update_request_check(wifi_ssid[0] != '\0');
  }
  if (update_has_offer() &&
      ui_button(UI_ROW + 1, 8, 284, 304, 46, update_failed() ? "Erneut" : "Update starten", false)) {
    close_valve();
    update_request_install();
  }
  if (ui_button(UI_ROW + 2, 8, 338, 304, 46, "Erweitert", false)) {
    go(Page::UpdateUrl, false);
    return;
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Menu, false);
  }
}

void draw_update_prompt() {
  ui_text(8, 90, "Update", 2, COL_TEXT);
  if (!update_has_offer()) {
    if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
      go(Page::Hand, false);
    }
    return;
  }
  snprintf(line, sizeof(line), "Neu %s", update_version_name());
  ui_text(8, 124, line, 2, COL_AMBER);
  show_wrap(offer_text(), 170, 2, 36, COL_TEXT);
  const char* status = update_note();
  if (status[0] != '\0') {
    ui_text(8, 220, status, 1, update_failed() ? COL_ALERT : COL_DIM);
  }
  if (ui_button(UI_OK, 8, 300, 304, 64, update_failed() ? "Erneut" : "Jetzt updaten", false)) {
    close_valve();
    update_request_install();
  }
  if (!update_forced() && ui_button(UI_BACK, 8, 378, 304, 52, "Spaeter", false)) {
    update_dismiss();
    go(Page::Hand, false);
  }
}

void draw_update_url() {
  if (url_keys) {
    draw_url_keys();
    return;
  }
  ui_text(8, 74, "Update-Adresse", 2, COL_TEXT);
  ui_text(8, 112, update_url_is_custom() ? "Eigene Adresse" : "Standardadresse", 1, COL_DIM);
  show_wrap(update_effective_url(), 140, 3, 32, COL_TEXT);
  if (url_bad) {
    ui_text(8, 196, "Adresse ungueltig.", 1, COL_ALERT);
  }
  if (ui_button(UI_ROW, 8, 220, 304, 52, "Aendern", false)) {
    copy_fit(url_edit, sizeof(url_edit), update_effective_url());
    url_len = static_cast<int>(strlen(url_edit));
    url_keys = true;
    url_upper = false;
    url_symbols = false;
    url_bad = false;
    return;
  }
  if (ui_button(UI_RESET, 8, 286, 304, 52, "Standard", false)) {
    update_reset_url();
    prefs_save();
    url_bad = false;
  }
  if (ui_button(UI_BACK, 8, 416, 304, 44, "Zurueck", false)) {
    go(Page::Update, false);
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
  Serial.println(simulate_hw ? "HaniMandl WT32, keine Waage, Simulation an"
                             : "HaniMandl WT32, Waage erkannt, Simulation aus");
  net_from_settings();
  update_confirm();
}

void app_loop() {
  hw_poll();
  update_boot(wifi_ssid[0] != '\0');
  const bool dosing = servo_aktiv != 0;
  if (!update_busy()) {
    net_poll(!dosing);
  }
  update_mqtt_tick();
  update_tick(!dosing);
  static uint32_t next_draw = 0;
  const uint32_t now = millis();
  if (static_cast<int32_t>(now - next_draw) < 0) {
    return;
  }
  next_draw = now + 50;

  if (!update_busy() && page != Page::UpdatePrompt && page != Page::Boot && update_wants_prompt()) {
    const bool quiet = page == Page::Hand || page == Page::Auto || menu_page(page);
    if (update_forced() || quiet) {
      go(Page::UpdatePrompt, false);
    }
  }

  hw_valve_limits(winkel_min, winkel_max);
  if (page != Page::Cal) {
    absolute_g = hw_scale_grams(simulate_hw ? 1 : 2);
  }
  const uint32_t layout = (static_cast<uint32_t>(page) << 8) ^ (static_cast<uint32_t>(servo_aktiv) << 1) ^
                          (static_cast<uint32_t>(start_pending) << 2) ^ (static_cast<uint32_t>(slider_field) << 3) ^
                          (simulate_hw ? 1u << 6 : 0) ^ (static_cast<uint32_t>(auto_aktiv) << 7) ^
                          (static_cast<uint32_t>(cal_step) << 12) ^ (static_cast<uint32_t>(counter_step) << 16) ^
                          (pad.open ? 1u << 20 : 0) ^ (static_cast<uint32_t>(net_keys) << 21) ^
                          (name_digits ? 1u << 23 : 0) ^ (static_cast<uint32_t>(charge_view) << 24) ^
                          (net_upper ? 1u << 27 : 0) ^ (static_cast<uint32_t>(net_field) << 28) ^
                          (static_cast<uint32_t>(update_view()) * 0x9E3779B9u) ^ (url_keys ? 0x85EBCA6Bu : 0u) ^
                          (url_symbols ? 0xC2B2AE35u : 0u) ^ (url_upper ? 0x165667B1u : 0u);
  ui_begin_frame(layout);

  if (update_busy()) {
    draw_update_progress();
    ui_end_frame();
    return;
  }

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
    case Page::MenuFill:
      draw_menu_fill();
      break;
    case Page::MenuMachine:
      draw_menu_machine();
      break;
    case Page::MenuDevice:
      draw_menu_device();
      break;
    case Page::Update:
      draw_update();
      break;
    case Page::UpdatePrompt:
      draw_update_prompt();
      break;
    case Page::UpdateUrl:
      draw_update_url();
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
    case Page::Net:
      draw_net();
      break;
    case Page::Charge:
      draw_charge();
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
