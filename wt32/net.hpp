#pragma once

#include <Arduino.h>

// Uebernimmt WLAN, Broker und Topic. Gleiche Werte lassen die Verbindung stehen.
// Eine Aenderung trennt und verbindet neu. Ein leeres WLAN schaltet das Radio aus.
void net_apply(const char* ssid, const char* pass, const char* host, uint16_t port, const char* topic);

// Haelt die Verbindung. allow_connect false ueberspringt neue TCP-Versuche,
// damit ein blockierender Verbindungsaufbau nicht mitten in der Dosierung haengt.
// Nach jedem erfolgreichen MQTT-Connect geht ein Status-JSON an {base}/Status.
void net_poll(bool allow_connect);

bool net_wifi_started();
bool net_wifi_connected();
bool net_mqtt_connected();
// Trennt nur den Broker, das WLAN bleibt. Vor TLS, damit der Speicher frei wird.
void net_pause_mqtt();
void net_ip_text(char* dest, size_t size);

// Baut {base}/{suffix}. false bei leerem Basistopic oder zu langem Ergebnis.
bool net_base_topic(char* dest, size_t size, const char* suffix);

// Sendet eine Nachricht auf ein volles Topic. false, wenn keine Verbindung steht
// oder der Broker den Versand nicht annimmt.
bool net_publish(const char* topic, const char* payload, bool retained);

// Sendet unter {base}/{suffix} ohne Retain.
bool net_publish_path(const char* suffix, const char* payload);
