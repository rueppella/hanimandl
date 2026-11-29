#include "update.hpp"

#include "net.hpp"
#include "trust.hpp"

#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <ctype.h>
#include <esp_ota_ops.h>
#include <mbedtls/pk.h>
#include <psa/crypto.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace {

constexpr char kDefaultUrl[] = "https://192.168.1.238/hanimandl";
constexpr size_t kUrlCap = 96;
constexpr size_t kManifestMax = 1536;
constexpr size_t kSigMax = 128;
// Stammzertifikat gilt ab 2026-11-28 19:12:16 UTC.
constexpr time_t kCertNotBefore = 1793560336;
constexpr uint32_t kSearchBudgetMs = 30000;
constexpr uint32_t kStallMs = 20000;

enum class Step : uint8_t {
  Idle,
  WaitNet,
  Ntp,
  Status,
  Manifest,
  Signature,
  Ready,
  Connect,
  Download,
  Failed
};

struct Offer {
  uint32_t version;
  uint32_t size;
  bool allow_later;
  char version_name[17];
  char file[49];
  char sha[65];
  char message[81];
};

struct Hold {
  WiFiClientSecure client;
  HTTPClient http;
};

char saved_url[kUrlCap + 1] = {};
char note[48] = {};
Offer offer = {};
Step step = Step::Idle;
bool booted = false;
bool settled = false;
bool has_offer = false;
bool boot_offer = false;
bool dismissed = false;
bool connect_visible = false;
bool ntp_on = false;
bool hash_on = false;
bool http_on = false;
bool pending_complete = false;
bool pending_error = false;
char pending_error_text[48] = {};
uint32_t deadline = 0;
uint32_t got = 0;
uint32_t last_data_ms = 0;
uint8_t manifest[kManifestMax + 1];
size_t manifest_len = 0;
psa_hash_operation_t hasher = PSA_HASH_OPERATION_INIT;

Hold& hold() {
  static Hold storage;
  return storage;
}

void set_note(const char* text) {
  size_t i = 0;
  if (text != nullptr) {
    while (text[i] != '\0' && i + 1 < sizeof(note)) {
      note[i] = text[i];
      ++i;
    }
  }
  note[i] = '\0';
}

bool valid_base(const char* url) {
  if (url == nullptr) {
    return false;
  }
  const size_t n = strlen(url);
  if (n < 12 || n > kUrlCap) {
    return false;
  }
  if (strncmp(url, "https://", 8) != 0) {
    return false;
  }
  if (strstr(url, "..") != nullptr) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const char c = url[i];
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ':' ||
                    c == '/' || c == '.' || c == '-' || c == '_';
    if (!ok) {
      return false;
    }
  }
  return true;
}

bool searching() {
  return step == Step::WaitNet || step == Step::Ntp || step == Step::Status || step == Step::Manifest ||
         step == Step::Signature;
}

bool base_name(const char* name) {
  if (name == nullptr || name[0] == '\0' || strcmp(name, ".") == 0 || strstr(name, "..") != nullptr) {
    return false;
  }
  for (const char* p = name; *p != '\0'; ++p) {
    const char c = *p;
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' ||
                    c == '-' || c == '_';
    if (!ok) {
      return false;
    }
  }
  return true;
}

bool make_url(char* dest, size_t cap, const char* suffix) {
  const char* base = saved_url[0] != '\0' ? saved_url : kDefaultUrl;
  size_t len = strlen(base);
  while (len > 0 && base[len - 1] == '/') {
    --len;
  }
  const int wrote = snprintf(dest, cap, "%.*s/%s", static_cast<int>(len), base, suffix);
  return wrote > 0 && static_cast<size_t>(wrote) < cap && strncmp(dest, "https://", 8) == 0 &&
         strstr(dest, "..") == nullptr;
}

void start_ntp() {
  if (ntp_on) {
    return;
  }
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  ntp_on = true;
}

bool time_ok() { return time(nullptr) >= kCertNotBefore; }

void publish_update_path(const char* suffix, const char* payload) {
  if (!net_publish_path(suffix, payload)) {
    Serial.printf("Update MQTT %s fehlgeschlagen\n", suffix);
  }
}

void send_or_queue_error(const char* text) {
  if (text == nullptr || text[0] == '\0' || strcmp(text, "Kein WLAN.") == 0) {
    return;
  }
  char payload[64];
  const int wrote = snprintf(payload, sizeof(payload), "{\"text\":\"%s\"}", text);
  if (wrote <= 0 || static_cast<size_t>(wrote) >= sizeof(payload)) {
    return;
  }
  if (net_mqtt_connected() && net_publish_path("Status/Update/Error", payload)) {
    pending_error = false;
    pending_error_text[0] = '\0';
    return;
  }
  size_t i = 0;
  while (text[i] != '\0' && i + 1 < sizeof(pending_error_text)) {
    pending_error_text[i] = text[i];
    ++i;
  }
  pending_error_text[i] = '\0';
  pending_error = true;
}

void publish_start() {
  char payload[96];
  const int wrote =
      snprintf(payload, sizeof(payload), "{\"version\":%lu,\"file\":\"%s\"}",
               static_cast<unsigned long>(offer.version), offer.file);
  if (wrote <= 0 || static_cast<size_t>(wrote) >= sizeof(payload)) {
    return;
  }
  publish_update_path("Status/Update/Start", payload);
}

void publish_complete() {
  char payload[64];
  const int wrote = snprintf(payload, sizeof(payload), "{\"version\":%lu,\"device\":\"%s\"}",
                             static_cast<unsigned long>(kFirmwareVersion), kDevice);
  if (wrote <= 0 || static_cast<size_t>(wrote) >= sizeof(payload)) {
    return;
  }
  if (net_publish_path("Status/Update/Complete", payload)) {
    pending_complete = false;
  } else {
    Serial.println("Update MQTT Status/Update/Complete fehlgeschlagen");
  }
}

void flush_pending_mqtt() {
  if (!net_mqtt_connected()) {
    return;
  }
  if (pending_error) {
    char payload[64];
    const int wrote = snprintf(payload, sizeof(payload), "{\"text\":\"%s\"}", pending_error_text);
    if (wrote > 0 && static_cast<size_t>(wrote) < sizeof(payload) &&
        net_publish_path("Status/Update/Error", payload)) {
      pending_error = false;
      pending_error_text[0] = '\0';
    }
  }
  if (pending_complete) {
    publish_complete();
  }
}

void stop_transfer() {
  if (hash_on) {
    psa_hash_abort(&hasher);
    hasher = psa_hash_operation_init();
    hash_on = false;
  }
  if (http_on) {
    hold().http.end();
    hold().client.stop();
    http_on = false;
  }
  if (Update.isRunning()) {
    Update.abort();
  }
}

void fail(const char* text, bool keep) {
  stop_transfer();
  if (!keep) {
    has_offer = false;
    boot_offer = false;
    offer.message[0] = '\0';
  }
  set_note(text);
  step = Step::Failed;
  settled = true;
  Serial.println(text);
  send_or_queue_error(text);
}

bool http_read(const char* url, uint8_t* dest, size_t cap, size_t* out) {
  Hold& link = hold();
  link.client.stop();
  link.http.end();
  link.client.setCACert(kRootPem);
  link.client.setHandshakeTimeout(8000);
  link.client.setTimeout(8000);
  link.http.setConnectTimeout(5000);
  link.http.setTimeout(8000);
  link.http.setReuse(false);
  link.http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!link.http.begin(link.client, url)) {
    return false;
  }
  http_on = true;
  const int code = link.http.GET();
  if (code != 200) {
    Serial.printf("Update HTTP %d\n", code);
    link.http.end();
    link.client.stop();
    http_on = false;
    return false;
  }
  const int len = link.http.getSize();
  if (len < 0 || static_cast<size_t>(len) > cap) {
    link.http.end();
    link.client.stop();
    http_on = false;
    return false;
  }
  NetworkClient* stream = link.http.getStreamPtr();
  size_t have = 0;
  const uint32_t start = millis();
  while (have < static_cast<size_t>(len) && static_cast<uint32_t>(millis() - start) < 8000) {
    const int n = stream->read(dest + have, static_cast<size_t>(len) - have);
    if (n > 0) {
      have += static_cast<size_t>(n);
    } else {
      delay(10);
    }
  }
  link.http.end();
  link.client.stop();
  http_on = false;
  if (have != static_cast<size_t>(len)) {
    return false;
  }
  *out = have;
  return true;
}

const char* skip_space(const char* p) {
  while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') {
    ++p;
  }
  return p;
}

const char* find_key(const char* json, const char* key) {
  char pattern[40];
  const int n = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(pattern)) {
    return nullptr;
  }
  const size_t len = strlen(json);
  for (size_t i = 0; i + static_cast<size_t>(n) <= len; ++i) {
    if (memcmp(json + i, pattern, static_cast<size_t>(n)) != 0) {
      continue;
    }
    const char* p = skip_space(json + i + n);
    if (*p == ':') {
      return p + 1;
    }
  }
  return nullptr;
}

bool parse_string(const char* p, char* dest, size_t cap, bool truncate) {
  p = skip_space(p);
  if (*p != '"') {
    return false;
  }
  ++p;
  size_t n = 0;
  while (*p != '\0' && *p != '"') {
    if (n + 1 >= cap) {
      if (!truncate) {
        return false;
      }
      break;
    }
    dest[n++] = *p++;
  }
  if (!truncate) {
    if (*p != '"') {
      return false;
    }
  } else {
    while (*p != '\0' && *p != '"') {
      ++p;
    }
    if (*p != '"') {
      return false;
    }
  }
  dest[n] = '\0';
  return true;
}

bool parse_u32(const char* p, uint32_t* out) {
  p = skip_space(p);
  if (*p < '0' || *p > '9') {
    return false;
  }
  char* end = nullptr;
  const unsigned long value = strtoul(p, &end, 10);
  if (end == p || value > 4294967295ul) {
    return false;
  }
  *out = static_cast<uint32_t>(value);
  return true;
}

bool parse_bool(const char* p, bool* out) {
  p = skip_space(p);
  if (strncmp(p, "true", 4) == 0) {
    *out = true;
    return true;
  }
  if (strncmp(p, "false", 5) == 0) {
    *out = false;
    return true;
  }
  return false;
}

bool hex_key(const char* text) {
  if (strlen(text) != 64) {
    return false;
  }
  for (int i = 0; i < 64; ++i) {
    if (isxdigit(static_cast<unsigned char>(text[i])) == 0) {
      return false;
    }
  }
  return true;
}

void lower_hex(char* text) {
  for (char* p = text; *p != '\0'; ++p) {
    if (*p >= 'A' && *p <= 'F') {
      *p = static_cast<char>(*p - 'A' + 'a');
    }
  }
}

bool sha_matches(const char* hex, const uint8_t hash[32]) {
  if (strlen(hex) != 64) {
    return false;
  }
  for (int i = 0; i < 32; ++i) {
    char pair[3] = {hex[i * 2], hex[i * 2 + 1], '\0'};
    char* end = nullptr;
    const unsigned long value = strtoul(pair, &end, 16);
    if (end != pair + 2 || value != hash[i]) {
      return false;
    }
  }
  return true;
}

bool signature_ok(const uint8_t* msg, size_t msg_len, const uint8_t* sig, size_t sig_len) {
  if (psa_crypto_init() != PSA_SUCCESS) {
    return false;
  }
  uint8_t hash[32];
  size_t hash_len = 0;
  if (psa_hash_compute(PSA_ALG_SHA_256, msg, msg_len, hash, sizeof(hash), &hash_len) != PSA_SUCCESS ||
      hash_len != sizeof(hash)) {
    return false;
  }
  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  const int parsed = mbedtls_pk_parse_public_key(&pk, reinterpret_cast<const unsigned char*>(kSignPub),
                                                  strlen(kSignPub) + 1);
  if (parsed != 0) {
    Serial.printf("Schluessel %d\n", parsed);
    mbedtls_pk_free(&pk);
    return false;
  }
  const int verified = mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof(hash), sig, sig_len);
  mbedtls_pk_free(&pk);
  if (verified != 0) {
    Serial.printf("Signatur %d\n", verified);
  }
  return verified == 0;
}

bool parse_offer() {
  manifest[manifest_len] = '\0';
  const char* json = reinterpret_cast<const char*>(manifest);
  Offer next = {};
  next.allow_later = true;
  const char* device = find_key(json, "device");
  const char* version = find_key(json, "version");
  const char* file = find_key(json, "file");
  const char* size = find_key(json, "size");
  const char* sha = find_key(json, "sha256");
  if (device == nullptr || version == nullptr || file == nullptr || size == nullptr || sha == nullptr) {
    return false;
  }
  char device_name[32];
  if (!parse_string(device, device_name, sizeof(device_name), false) || strcmp(device_name, kDevice) != 0) {
    set_note("Falsches Geraet.");
    return false;
  }
  if (!parse_u32(version, &next.version) || next.version == 0) {
    return false;
  }
  if (!parse_string(file, next.file, sizeof(next.file), false) || !base_name(next.file)) {
    return false;
  }
  if (!parse_u32(size, &next.size) || next.size == 0) {
    return false;
  }
  if (!parse_string(sha, next.sha, sizeof(next.sha), false) || !hex_key(next.sha)) {
    return false;
  }
  lower_hex(next.sha);
  const char* name = find_key(json, "version_name");
  if (name != nullptr && !parse_string(name, next.version_name, sizeof(next.version_name), true)) {
    return false;
  }
  const char* message = find_key(json, "message");
  if (message != nullptr && !parse_string(message, next.message, sizeof(next.message), true)) {
    return false;
  }
  const char* later = find_key(json, "allow_later");
  if (later != nullptr && !parse_bool(later, &next.allow_later)) {
    return false;
  }
  if (next.version_name[0] == '\0') {
    snprintf(next.version_name, sizeof(next.version_name), "%lu", static_cast<unsigned long>(next.version));
  }
  offer = next;
  return true;
}

void begin_check(bool from_boot) {
  if (step == Step::Download || step == Step::Connect) {
    return;
  }
  stop_transfer();
  has_offer = false;
  dismissed = false;
  boot_offer = from_boot;
  settled = false;
  connect_visible = false;
  offer = {};
  manifest_len = 0;
  got = 0;
  set_note("Suche...");
  deadline = millis() + kSearchBudgetMs;
  step = Step::WaitNet;
  Serial.println("Update-Suche");
}

void mark_current() {
  has_offer = false;
  boot_offer = false;
  settled = true;
  step = Step::Idle;
  set_note("Aktuell.");
  Serial.println("Update aktuell");
}

void mark_ready() {
  has_offer = true;
  dismissed = false;
  settled = true;
  step = Step::Ready;
  set_note("");
  Serial.printf("Update %lu %s\n", static_cast<unsigned long>(offer.version), offer.version_name);
}

bool status_ok(const uint8_t* body, size_t len) {
  size_t i = 0;
  while (i < len && (body[i] == ' ' || body[i] == '\n' || body[i] == '\r' || body[i] == '\t')) {
    ++i;
  }
  if (i + 2 > len || body[i] != 'o' || body[i + 1] != 'k') {
    return false;
  }
  i += 2;
  while (i < len && (body[i] == ' ' || body[i] == '\n' || body[i] == '\r' || body[i] == '\t')) {
    ++i;
  }
  return i == len;
}

void fetch_status() {
  char url[192];
  uint8_t body[16];
  size_t len = 0;
  net_pause_mqtt();
  if (!make_url(url, sizeof(url), "status") || !http_read(url, body, sizeof(body), &len) || !status_ok(body, len)) {
    fail("Server nicht erreichbar.", false);
    return;
  }
  step = Step::Manifest;
}

void fetch_manifest() {
  char url[192];
  char path[40];
  snprintf(path, sizeof(path), "%s/manifest.json", kDevice);
  net_pause_mqtt();
  if (!make_url(url, sizeof(url), path) || !http_read(url, manifest, kManifestMax, &manifest_len)) {
    fail("Keine Fassung.", false);
    return;
  }
  step = Step::Signature;
}

void fetch_signature() {
  char url[192];
  char path[48];
  uint8_t sig[kSigMax];
  size_t sig_len = 0;
  snprintf(path, sizeof(path), "%s/manifest.json.sig", kDevice);
  net_pause_mqtt();
  if (!make_url(url, sizeof(url), path) || !http_read(url, sig, sizeof(sig), &sig_len) || sig_len == 0) {
    fail("Signatur ungueltig.", false);
    return;
  }
  if (!signature_ok(manifest, manifest_len, sig, sig_len)) {
    fail("Signatur ungueltig.", false);
    return;
  }
  note[0] = '\0';
  if (!parse_offer()) {
    char why[48];
    snprintf(why, sizeof(why), "%s", note[0] != '\0' ? note : "Manifest ungueltig.");
    fail(why, false);
    return;
  }
  if (offer.version <= kFirmwareVersion) {
    mark_current();
    return;
  }
  const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
  if (part == nullptr) {
    fail("Kein Update-Slot.", false);
    return;
  }
  if (offer.size > part->size) {
    fail("Zu gross.", false);
    return;
  }
  mark_ready();
}

bool start_download() {
  char url[192];
  char path[80];
  const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
  if (part == nullptr) {
    fail("Kein Update-Slot.", true);
    return false;
  }
  if (offer.size == 0 || offer.size > part->size) {
    fail("Zu gross.", true);
    return false;
  }
  snprintf(path, sizeof(path), "%s/%s", kDevice, offer.file);
  if (!make_url(url, sizeof(url), path)) {
    fail("Adresse ungueltig.", true);
    return false;
  }
  stop_transfer();
  if (psa_crypto_init() != PSA_SUCCESS) {
    fail("Uebertragung fehlgeschlagen.", true);
    return false;
  }
  hasher = psa_hash_operation_init();
  if (psa_hash_setup(&hasher, PSA_ALG_SHA_256) != PSA_SUCCESS) {
    fail("Uebertragung fehlgeschlagen.", true);
    return false;
  }
  hash_on = true;
  if (!Update.begin(offer.size, U_FLASH)) {
    fail("Zu gross.", true);
    return false;
  }
  Hold& link = hold();
  link.client.setCACert(kRootPem);
  link.client.setHandshakeTimeout(12000);
  link.client.setTimeout(8000);
  link.http.setConnectTimeout(8000);
  link.http.setTimeout(8000);
  link.http.setReuse(false);
  link.http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  publish_start();
  net_pause_mqtt();
  if (!link.http.begin(link.client, url)) {
    fail("Uebertragung fehlgeschlagen.", true);
    return false;
  }
  http_on = true;
  const int code = link.http.GET();
  if (code != 200 || link.http.getSize() != static_cast<int>(offer.size)) {
    Serial.printf("Update HTTP %d\n", code);
    fail("Uebertragung fehlgeschlagen.", true);
    return false;
  }
  link.client.setTimeout(80);
  got = 0;
  last_data_ms = millis();
  step = Step::Download;
  set_note("");
  return true;
}

void finish_download() {
  uint8_t hash[32];
  size_t hash_len = 0;
  const psa_status_t hashed = psa_hash_finish(&hasher, hash, sizeof(hash), &hash_len);
  hasher = psa_hash_operation_init();
  hash_on = false;
  if (http_on) {
    hold().http.end();
    hold().client.stop();
    http_on = false;
  }
  if (hashed != PSA_SUCCESS || hash_len != sizeof(hash) || !sha_matches(offer.sha, hash)) {
    fail("Pruefsumme falsch.", true);
    return;
  }
  if (!Update.end(false)) {
    fail("Image ungueltig.", true);
    return;
  }
  Serial.println("Update startet neu");
  ESP.restart();
  while (true) {
    delay(1000);
  }
}

void pump_download() {
  if (!http_on) {
    fail("Uebertragung fehlgeschlagen.", true);
    return;
  }
  NetworkClient* stream = hold().http.getStreamPtr();
  uint8_t buf[1024];
  const uint32_t slice = millis();
  while (got < offer.size && static_cast<uint32_t>(millis() - slice) < 40) {
    if (stream->available() <= 0) {
      break;
    }
    size_t want = sizeof(buf);
    if (want > offer.size - got) {
      want = offer.size - got;
    }
    const int n = stream->read(buf, want);
    if (n <= 0) {
      break;
    }
    if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n) ||
        psa_hash_update(&hasher, buf, static_cast<size_t>(n)) != PSA_SUCCESS) {
      fail("Image ungueltig.", true);
      return;
    }
    got += static_cast<uint32_t>(n);
    last_data_ms = millis();
    yield();
  }
  if (got >= offer.size) {
    finish_download();
    return;
  }
  if (!stream->connected() && stream->available() <= 0) {
    fail("Uebertragung fehlgeschlagen.", true);
    return;
  }
  if (static_cast<uint32_t>(millis() - last_data_ms) > kStallMs) {
    fail("Uebertragung fehlgeschlagen.", true);
  }
}

}  // namespace

// Der Kern wuerde die neue Fassung sonst bestaetigen, bevor die Anwendung steht.
extern "C" bool verifyRollbackLater() { return true; }

void update_set_saved_url(const char* url) {
  saved_url[0] = '\0';
  if (url != nullptr && url[0] != '\0' && valid_base(url)) {
    snprintf(saved_url, sizeof(saved_url), "%s", url);
  }
}

const char* update_saved_url() { return saved_url; }

const char* update_effective_url() { return saved_url[0] != '\0' ? saved_url : kDefaultUrl; }

bool update_url_is_custom() { return saved_url[0] != '\0'; }

bool update_save_url(const char* url) {
  if (!valid_base(url)) {
    return false;
  }
  snprintf(saved_url, sizeof(saved_url), "%s", url);
  return true;
}

void update_reset_url() { saved_url[0] = '\0'; }

void update_boot(bool have_wifi) {
  if (booted) {
    return;
  }
  booted = true;
  if (!have_wifi) {
    settled = true;
    step = Step::Idle;
    return;
  }
  begin_check(true);
}

void update_tick(bool allow_net) {
  if (step != Step::Download && step != Step::Connect && step != Step::Idle && step != Step::Ready &&
      step != Step::Failed && !allow_net) {
    deadline = millis() + kSearchBudgetMs;
    return;
  }
  switch (step) {
    case Step::Idle:
    case Step::Ready:
    case Step::Failed:
      return;
    case Step::WaitNet:
      if (!net_wifi_connected()) {
        if (static_cast<int32_t>(millis() - deadline) >= 0) {
          fail("Server nicht erreichbar.", false);
        }
        return;
      }
      start_ntp();
      step = Step::Ntp;
      return;
    case Step::Ntp:
      if (time_ok()) {
        step = Step::Status;
        return;
      }
      if (static_cast<int32_t>(millis() - deadline) >= 0) {
        fail("Keine Zeit.", false);
      }
      return;
    case Step::Status:
      fetch_status();
      return;
    case Step::Manifest:
      fetch_manifest();
      return;
    case Step::Signature:
      fetch_signature();
      return;
    case Step::Connect:
      if (!connect_visible) {
        return;
      }
      connect_visible = false;
      start_download();
      return;
    case Step::Download:
      pump_download();
      return;
  }
}

void update_request_check(bool have_wifi) {
  if (update_busy() || searching()) {
    return;
  }
  if (!have_wifi) {
    has_offer = false;
    boot_offer = false;
    settled = true;
    step = Step::Failed;
    set_note("Kein WLAN.");
    return;
  }
  begin_check(false);
}

void update_request_install() {
  if (!has_offer || update_busy() || searching()) {
    return;
  }
  got = 0;
  connect_visible = false;
  step = Step::Connect;
  set_note("Verbinde...");
}

void update_progress_shown() {
  if (step == Step::Connect) {
    connect_visible = true;
  }
}

void update_dismiss() {
  if (!has_offer || !offer.allow_later) {
    return;
  }
  dismissed = true;
  boot_offer = false;
}

bool update_confirm() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (running == nullptr) {
    return false;
  }
  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_PENDING_VERIFY) {
    return false;
  }
  const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
  const bool ok = err == ESP_OK;
  Serial.println(ok ? "Fassung bestaetigt" : "Fassung nicht bestaetigt");
  if (ok) {
    pending_complete = true;
  }
  return ok;
}

void update_mqtt_tick() { flush_pending_mqtt(); }

bool update_clock_ok() { return time_ok(); }

bool update_busy() { return step == Step::Connect || step == Step::Download; }

bool update_settled() { return settled; }

bool update_has_offer() { return has_offer; }

bool update_forced() { return has_offer && !offer.allow_later; }

bool update_failed() { return step == Step::Failed; }

bool update_wants_prompt() {
  return has_offer && !dismissed && (boot_offer || !offer.allow_later);
}

int update_view() {
  if (step == Step::Connect || step == Step::Download) {
    return 3;
  }
  if (searching()) {
    return 1;
  }
  if (step == Step::Failed) {
    return 4;
  }
  if (has_offer) {
    return 2;
  }
  return 0;
}

int update_percent() {
  if (offer.size == 0 || got == 0) {
    return 0;
  }
  return static_cast<int>((static_cast<uint64_t>(got) * 100ull) / offer.size);
}

int update_progress_px(int width) {
  if (width <= 0 || offer.size == 0 || got == 0) {
    return 0;
  }
  const int filled = static_cast<int>((static_cast<uint64_t>(got) * static_cast<uint64_t>(width)) / offer.size);
  return filled > width ? width : filled;
}

const char* update_note() { return note; }

const char* update_message() { return offer.message; }

const char* update_version_name() { return offer.version_name; }
