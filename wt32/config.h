#pragma once

// WT32-SC01, Platine mit ESP32 und fest verdrahtetem 3,5"-Display.
// Die Display- und Touch-Pins sind auf der Platine belegt.
// GPIO 16 und 17 gehoeren dem PSRAM des WROVER und bleiben frei.

constexpr int PIN_LCD_SCLK = 14;
constexpr int PIN_LCD_MOSI = 13;
constexpr int PIN_LCD_MISO = 12;
constexpr int PIN_LCD_DC = 21;
constexpr int PIN_LCD_CS = 15;
constexpr int PIN_LCD_RST = 22;
constexpr int PIN_LCD_BL = 23;

constexpr int PIN_TOUCH_SDA = 18;
constexpr int PIN_TOUCH_SCL = 19;
constexpr int PIN_TOUCH_INT = 39;

// Reserviert fuer die spaeter angeschlossene Abfuell-Hardware.
constexpr int PIN_SERVO = 32;
constexpr int PIN_BUZZER = 25;
constexpr int PIN_HX711_SCK = 26;
constexpr int PIN_HX711_DT = 27;

// Servo-Pulse wie im bisherigen SERVO_ERWEITERT-Pfad.
constexpr int SERVO_PULSE_MIN = 750;
constexpr int SERVO_PULSE_MAX = 2500;

// true: Quetschhahn oeffnet von links, der Servo wird invertiert angesteuert.
constexpr bool QUETSCHHAHN_LINKS = false;

constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 480;

// Gramm pro Sekunde bei voll geoeffnetem Hahn. Der Fluss skaliert mit dem Winkel.
constexpr float SIM_FLOW_GPS = 60.0f;
constexpr int SIM_DEFAULT_JAR_G = 200;
constexpr int SIM_WEIGHT_MAX_G = 5000;
