#include "ota.h"
#include "config.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <Preferences.h>
#include <time.h>
#include "relay_client.h"
#include "ota_sig.h"
#include "ota_pubkey.h"     // written by build.sh from the owner's signing key (git-ignored, like secrets.h)

// Every image names its board; the relay and ota_push.sh read this string from an uploaded image and refuse one built
// for another board. ota_offer() prints it, which keeps it in the image.
extern "C" const char OPENHOMEHUB_BOARD_TAG[] = "OPENHOMEHUB-BOARD:" BOARD_NAME ";";

// The bootloader keeps an updated image on probation until ota_mark_good_if_due() accepts it; a crash before that
// rolls back to the previous slot.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

struct Offer {
  String version, md5;
  uint32_t size = 0;
};
Offer offer;
volatile bool haveOffer = false;
String failedThisBoot;                    // a version that failed since boot: not tried again before a restart

// --- versions that failed -------------------------------------------------------------------------------------------
// NVS "ota": "failed" (the version) and "failedAt" (Unix time, 0 when no clock was known; the minis' updater writes
// it without one). Such a version is skipped for a day, so an image that cannot install does not restart the device
// into a download after every hello.
constexpr uint32_t kSkipSeconds = 24 * 3600;

uint32_t unix_now() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;          // 0 until NTP has set the clock
}

void remember_failure(const String& version) {
  failedThisBoot = version;
  Preferences nvs;
  if (!nvs.begin("ota", false)) return;
  nvs.putString("failed", version);
  nvs.putULong("failedAt", unix_now());
  nvs.end();
}

bool skip_version(const char* version) {
  if (failedThisBoot == version) return true;
  Preferences nvs;
  if (!nvs.begin("ota", false)) return false;
  bool skip = false;
  if (nvs.isKey("failed") && nvs.getString("failed", "") == version) {
    uint32_t now = unix_now(), when = nvs.getULong("failedAt", 0);
    if (now == 0) skip = true;                      // no clock: skip until one is known
    else if (when == 0) { nvs.putULong("failedAt", now); skip = true; }   // the updater's mark: start the day now
    else if (now - when < kSkipSeconds) skip = true;
    else { nvs.remove("failed"); nvs.remove("failedAt"); }
  }
  nvs.end();
  if (skip) Serial.printf("[ota] %s failed before: skipped for 24 h\n", version);
  return skip;
}

// --- the minis' single app slot -------------------------------------------------------------------------------------
// With Matter the S3 minis have one app slot (partitions_s3.csv), so the running image cannot replace itself: it
// leaves the offer in NVS for the updater in the factory slot (firmware/updater) and restarts into it.
bool one_app_slot() { return esp_ota_get_next_update_partition(nullptr) == esp_ota_get_running_partition(); }

void restart_into_updater(const String& url) {
  const esp_partition_t* updater =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
  if (!updater) {
    Serial.println("[ota] ERR one app slot and no updater");
    remember_failure(offer.version);
    return;
  }
  Preferences nvs;
  nvs.begin("ota", false);
  nvs.putString("url", url);
  nvs.putULong("size", offer.size);
  nvs.putString("md5", offer.md5);
  nvs.putString("ver", offer.version);
  nvs.end();
  Serial.printf("[ota] %s: restarting into the updater\n", offer.version.c_str());
  if (esp_ota_set_boot_partition(updater) == ESP_OK) {
    delay(300);
    ESP.restart();
  }
  Serial.println("[ota] ERR cannot boot the updater");
  remember_failure(offer.version);
}

// --- download -------------------------------------------------------------------------------------------------------
// Streams the body into the next app slot while hashing it for the signature; true when every byte arrived, the
// owner's signature matches and the MD5 check in Update.end() passes. Update.end() is what makes the slot bootable,
// so the signature is checked before it.
bool write_image(WiFiClient& body, const String& signature, const String& version) {
  static uint8_t chunk[4096];
  ota_sig_ctx sig;
  ota_sig_begin(&sig);
  uint32_t done = 0, lastByteAt = millis(), nextReport = 10;
  while (done < offer.size) {
    if (millis() - lastByteAt >= 20000) break;      // the relay stopped sending
    size_t ready = body.available();
    if (!ready) { delay(2); continue; }
    size_t n = body.readBytes(chunk, min(ready, sizeof chunk));
    ota_sig_update(&sig, chunk, n);
    if (Update.write(chunk, n) != n) break;
    done += n;
    lastByteAt = millis();
    if (done * 100 / offer.size >= nextReport) {
      Serial.printf("[ota] %lu%%\n", (unsigned long)(done * 100 / offer.size));
      nextReport = done * 100 / offer.size / 10 * 10 + 10;
    }
  }
  if (done != offer.size) {
    Serial.printf("[ota] failed after %u bytes: %s\n", (unsigned)done, Update.errorString());
    return false;
  }
  int verdict = ota_sig_finish(&sig, signature.c_str(), OTA_PUBKEY, BOARD_NAME, version.c_str());
  if (verdict != OTA_SIG_OK) {
    Serial.printf("[ota] refused: %s\n", ota_sig_error(verdict));
    return false;
  }
  if (!Update.end()) {
    Serial.printf("[ota] failed after %u bytes: %s\n", (unsigned)done, Update.errorString());
    return false;
  }
  return true;
}

bool download(const String& url, const String& token) {
  bool https = url.startsWith("https://");
  WiFiClientSecure tls;                             // authenticity comes from the signature, not from TLS
#if RELAY_TLS_VERIFY
  size_t caLen;
  const uint8_t* ca = relay_ca_bundle(caLen);
  tls.setCACertBundle(ca, caLen);
#else
  tls.setInsecure();
#endif
  WiFiClient plain;                                 // a ws:// relay on the LAN serves plain HTTP
  HTTPClient http;
  http.setTimeout(20000);
  if (!http.begin(https ? (WiFiClient&)tls : plain, url)) return false;
  http.addHeader("Authorization", "Bearer " + token);
  const char* keep[] = {"x-fw-sig", "x-fw-version"};
  http.collectHeaders(keep, 2);
  int status = http.GET();
  int length = http.getSize();
  String signature = http.header("x-fw-sig"), version = http.header("x-fw-version");
  bool ok = false;
  if (status != 200 || (length >= 0 && length != (int)offer.size))
    Serial.printf("[ota] http %d size %d (want %lu)\n", status, length, (unsigned long)offer.size);
  else if (signature.isEmpty())
    Serial.println("[ota] refused: the relay sent an unsigned image (sign it with ota_push.sh)");
  else if (version != offer.version)
    Serial.printf("[ota] refused: offered %s, the download is %s\n", offer.version.c_str(), version.c_str());
  else if (!Update.begin(offer.size) || !Update.setMD5(offer.md5.c_str()))
    Serial.printf("[ota] cannot start: %s\n", Update.errorString());
  else {
    ok = write_image(*http.getStreamPtr(), signature, version);
    if (!ok) Update.abort();
  }
  http.end();
  return ok;
}

}  // namespace

void ota_offer(const char* version, uint32_t size, const char* md5, const char* board) {
  if (board && *board && strcmp(board, BOARD_NAME) != 0) {   // an image for another board would not boot here
    Serial.printf("[ota] ignored an offer for board %s (%s)\n", board, OPENHOMEHUB_BOARD_TAG);
    return;
  }
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  bool sane = version && *version && md5 && strlen(md5) == 32 && size && target && size <= target->size;
  if (!sane || skip_version(version)) return;
  offer.version = version;
  offer.md5 = md5;
  offer.size = size;
  haveOffer = true;
  Serial.printf("[ota] offered %s (%lu bytes), running %s\n", version, (unsigned long)size, FW_VERSION);
}

bool ota_pending() { return haveOffer; }

void ota_mark_good_if_due(bool relayConnected) {
  static bool settled = false;
  if (settled || !(relayConnected || millis() > 120000)) return;
  settled = true;
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.printf("[ota] %s on %s marked good\n", FW_VERSION, running->label);
  }
  Preferences nvs;                                  // the updater's back-off counter is done with
  if (nvs.begin("ota", false)) {
    if (nvs.isKey("rb")) nvs.remove("rb");
    nvs.end();
  }
}

void ota_run(const String& relayWsUrl, const String& token) {
  haveOffer = false;
  String url = relay_http_base(relayWsUrl) + "/fw/bin?board=" BOARD_NAME;   // the token travels in a header
  if (one_app_slot()) {
    restart_into_updater(url);
    return;
  }
  Serial.printf("[ota] downloading %s (internal free %u)\n", offer.version.c_str(),
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  if (download(url, token)) {
    Serial.printf("[ota] %s written, signature and image verified, restarting\n", offer.version.c_str());
    delay(300);
    ESP.restart();
  }
  remember_failure(offer.version);
}
