#pragma once

#include <Arduino.h>

// Laufende Fassung. Gezaehlt ab 1. Nur eine groessere Zahl auf dem Server wird angeboten.
constexpr uint32_t kFirmwareVersion = 3;
constexpr char kDevice[] = "wt32-sc01";

// Leerer Text bedeutet die eingebaute Basisadresse.
void update_set_saved_url(const char* url);
const char* update_saved_url();
const char* update_effective_url();
bool update_url_is_custom();
bool update_save_url(const char* url);
void update_reset_url();

// Nach dem Start: mit WLAN suchen, ohne WLAN still bleiben.
void update_boot(bool have_wifi);
// allow_net false, solange die Klappe offen ist. Ein laufender Download laeuft weiter.
void update_tick(bool allow_net);
void update_request_check(bool have_wifi);
void update_request_install();
void update_dismiss();
// Erst nach dem gezeichneten Wartebild den TLS-Aufbau starten.
void update_progress_shown();
// Neue Fassung behalten, nachdem Anzeige und geschlossene Klappe durch sind.
// true, wenn diese Boot-Fassung aus PENDING_VERIFY bestaetigt wurde.
bool update_confirm();
// Offene Status-Meldungen senden, sobald MQTT verbunden ist.
void update_mqtt_tick();
bool update_clock_ok();

bool update_busy();
bool update_settled();
bool update_has_offer();
bool update_forced();
bool update_failed();
bool update_wants_prompt();
int update_view();
int update_percent();
int update_progress_px(int width);
const char* update_note();
const char* update_message();
const char* update_version_name();
