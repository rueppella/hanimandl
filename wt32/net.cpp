#include "net.hpp"

#include "update.hpp"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <PubSubClient.h>
#include <WiFi.h>

namespace {

constexpr int kSsidLen = 32;
constexpr int kPassLen = 63;
constexpr int kHostLen = 63;
constexpr int kTopicLen = 63;

WiFiClient wifi_client;
PubSubClient mqtt(wifi_client);

char ssid[kSsidLen + 1] = {};
char pass[kPassLen + 1] = {};
char host[kHostLen + 1] = {};
char topic[kTopicLen + 1] = {};
uint16_t port = 1883;
bool wifi_started = false;
bool logged_wifi = false;
uint32_t next_mqtt_ms = 0;
char client_id[16] = {};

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

void make_client_id() {
  if (client_id[0] != '\0') {
    return;
  }
  uint8_t mac[6] = {};
  WiFi.macAddress(mac);
  snprintf(client_id, sizeof(client_id), "hm-%02x%02x%02x", mac[3], mac[4], mac[5]);
}

bool build_base_topic(char* dest, size_t size, const char* suffix) {
  if (dest == nullptr || size == 0 || topic[0] == '\0' || suffix == nullptr || suffix[0] == '\0') {
    return false;
  }
  size_t len = strlen(topic);
  while (len > 0 && topic[len - 1] == '/') {
    --len;
  }
  const int wrote = snprintf(dest, size, "%.*s/%s", static_cast<int>(len), topic, suffix);
  return wrote > 0 && static_cast<size_t>(wrote) < size;
}

bool publish_status_hello() {
  char path[96];
  char payload[96];
  if (!build_base_topic(path, sizeof(path), "Status")) {
    return false;
  }
  int wrote;
  if (update_clock_ok()) {
    wrote = snprintf(payload, sizeof(payload), "{\"device\":\"%s\",\"version\":%lu,\"time\":%ld}", kDevice,
                     static_cast<unsigned long>(kFirmwareVersion), static_cast<long>(time(nullptr)));
  } else {
    wrote = snprintf(payload, sizeof(payload), "{\"device\":\"%s\",\"version\":%lu}", kDevice,
                     static_cast<unsigned long>(kFirmwareVersion));
  }
  if (wrote <= 0 || static_cast<size_t>(wrote) >= sizeof(payload)) {
    return false;
  }
  if (!mqtt.setBufferSize(512)) {
    return false;
  }
  return mqtt.publish(path, payload, false);
}

void start_wifi() {
  make_client_id();
  wifi_client.setConnectionTimeout(3000);
  mqtt.setSocketTimeout(3);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(15);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, true);
  WiFi.begin(ssid, pass);
  wifi_started = true;
  logged_wifi = false;
  next_mqtt_ms = millis();
}

void stop_wifi() {
  mqtt.disconnect();
  wifi_started = false;
  logged_wifi = false;
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
}

}  // namespace

void net_apply(const char* new_ssid, const char* new_pass, const char* new_host, uint16_t new_port, const char* new_topic) {
  char nssid[kSsidLen + 1];
  char npass[kPassLen + 1];
  char nhost[kHostLen + 1];
  char ntopic[kTopicLen + 1];
  copy_fit(nssid, sizeof(nssid), new_ssid);
  copy_fit(npass, sizeof(npass), new_pass);
  copy_fit(nhost, sizeof(nhost), new_host);
  copy_fit(ntopic, sizeof(ntopic), new_topic);
  if (new_port == 0) {
    new_port = 1883;
  }

  const bool same_wifi = strcmp(ssid, nssid) == 0 && strcmp(pass, npass) == 0;
  const bool same_mqtt = strcmp(host, nhost) == 0 && strcmp(topic, ntopic) == 0 && port == new_port;
  if (same_wifi && same_mqtt) {
    return;
  }

  copy_fit(ssid, sizeof(ssid), nssid);
  copy_fit(pass, sizeof(pass), npass);
  copy_fit(host, sizeof(host), nhost);
  copy_fit(topic, sizeof(topic), ntopic);
  port = new_port;
  mqtt.disconnect();
  next_mqtt_ms = millis();

  if (same_wifi) {
    return;
  }
  if (ssid[0] == '\0') {
    stop_wifi();
    Serial.println("WLAN aus");
    return;
  }
  start_wifi();
  Serial.println("WLAN startet");
}

void net_poll(bool allow_connect) {
  if (!wifi_started) {
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    logged_wifi = false;
    return;
  }
  if (!logged_wifi) {
    logged_wifi = true;
    Serial.printf("WLAN %s\n", WiFi.localIP().toString().c_str());
  }
  if (host[0] == '\0' || topic[0] == '\0') {
    if (mqtt.connected()) {
      mqtt.disconnect();
    }
    return;
  }
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  if (!allow_connect) {
    return;
  }
  const uint32_t now = millis();
  if (next_mqtt_ms != 0 && static_cast<int32_t>(now - next_mqtt_ms) < 0) {
    return;
  }
  next_mqtt_ms = now + 10000;
  mqtt.setServer(host, port);
  if (!mqtt.connect(client_id)) {
    Serial.println("Broker nicht erreichbar");
    return;
  }
  if (publish_status_hello()) {
    Serial.println("MQTT Status");
  }
}

bool net_wifi_started() { return wifi_started; }

bool net_wifi_connected() { return wifi_started && WiFi.status() == WL_CONNECTED; }

bool net_mqtt_connected() { return mqtt.connected(); }

void net_pause_mqtt() {
  if (mqtt.connected()) {
    mqtt.disconnect();
  }
}

bool net_base_topic(char* dest, size_t size, const char* suffix) {
  return build_base_topic(dest, size, suffix);
}

bool net_publish(const char* full_topic, const char* payload, bool retained) {
  if (!mqtt.connected() || full_topic == nullptr || full_topic[0] == '\0' || payload == nullptr) {
    return false;
  }
  if (!mqtt.setBufferSize(512)) {
    return false;
  }
  return mqtt.publish(full_topic, payload, retained);
}

bool net_publish_path(const char* suffix, const char* payload) {
  char path[96];
  if (!build_base_topic(path, sizeof(path), suffix)) {
    return false;
  }
  return net_publish(path, payload, false);
}

void net_ip_text(char* dest, size_t size) {
  if (!net_wifi_connected() || size == 0) {
    if (size > 0) {
      dest[0] = '\0';
    }
    return;
  }
  snprintf(dest, size, "%s", WiFi.localIP().toString().c_str());
}
