// Wi-Fi, the setup hotspot, and the settings kept in NVS (the network, the relay's address and token, the time zone).
// The setup page also takes the relay's address (for a LAN where mDNS does not reach the device) and can forget the
// pairing with the relay (trust.cpp): both need someone at the device, who reads the hotspot's password off its screen.
//
// On the P4 boards Wi-Fi is an ESP32-C6 module that ESP-Hosted (esp_wifi_remote) drives over SDIO. The WiFi API is the
// same, with two differences that matter here:
// - The C6 stores a station config of its own and rejoins it unasked (Waveshare's factory C6 image has a test network
//   in it), which spoils scans. So the network is kept only in this chip's NVS (WiFi.persistent(false)), and the C6's
//   stored config is erased when the setup hotspot opens.
// - Modem sleep on the C6 costs 200-800 ms per packet. The device runs on mains power, so sleep is off.
#include "net.h"
#include <sdkconfig.h>
#include <algorithm>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_timer.h>
#include "bootloader_random.h"
#include "config.h"
#include "i18n.h"
#include "baked.h"          // RELAY_URL, DEVICE_TOKEN when the image was built with secrets.h (make_secrets.sh), else ""
#include "pair_proto.h"
#include "relay_client.h"   // relay_ca_bundle(), which also checks the C6 firmware server
#include "trust.h"
#if CONFIG_ESP_HOSTED_ENABLED
#include "esp32-hal-hosted.h"
#endif

namespace {

// The NVS namespace all earlier firmware used for the network and the token; renaming it would strand both.
constexpr const char* kNvs = "sphere";
Preferences store;

String stored(const char* key, const char* fallback = "") { return store.getString(key, fallback); }

// A WPA2 key: a passphrase of 8 to 63 characters, or the 64-hex-digit key itself.
bool usable_password(const String& p) {
  if (p.length() >= 8 && p.length() <= 63) return true;
  if (p.length() != 64) return false;
  for (char ch : p) if (!isxdigit((unsigned char)ch)) return false;
  return true;
}
bool usable_network(const String& ssid, const String& pass) {
  return !ssid.isEmpty() && ssid.length() <= 32 && (pass.isEmpty() || usable_password(pass));
}

String html_escape(String s) {
  s.replace("&", "&amp;");
  s.replace("\"", "&quot;");
  s.replace("<", "&lt;");
  return s;
}

void log_hosted_versions();

// ---- the setup hotspot -----------------------------------------------------------------------------------------------
// WPA2, with a password made fresh on every boot and shown only on the device's screen: an open hotspot would let
// anyone nearby (say, after a power cut while the router is still starting) send the device to their own network.
WebServer page(80);
DNSServer anyName;
bool hotspotUp = false;
String hotspotPassword, choices, lastNetwork;
uint32_t lastRejoinAt = 0;

const char kForm[] PROGMEM = R"(<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>%NAME%</title><body style="background:#100e0c;color:#f4efe8;font:17px system-ui;max-width:26em;margin:2em auto;padding:0 1em">
<h1 style="color:#ffc56b;font-weight:600">)" TXT_WEB_TITLE R"(</h1>%NOTE%
<form method=post action=/save>
<p><label>)" TXT_WEB_SSID R"(<br><input name=ssid list=found maxlength=32 autocomplete=off style="width:100%;font-size:1.1em"></label>
<datalist id=found>%NETS%</datalist>
<p><label>)" TXT_WEB_PASS R"(<br><input name=pass id=key type=password maxlength=64 style="width:100%;font-size:1.1em"></label>
<p><label><input type=checkbox onchange="key.type=this.checked?'text':'password'"> )" TXT_WEB_SHOW R"(</label>
<p><label>)" TXT_WEB_RELAY R"(<br><input name=relay value="%RELAY%" maxlength=120 autocomplete=off placeholder=")" TXT_WEB_RELAY_HINT R"(" style="width:100%;font-size:1.1em"></label>
<p><label><input type=checkbox name=forget value=1> )" TXT_WEB_FORGET R"(</label>
<p><button style="font-size:1.2em;padding:.5em 1.4em;background:#ffc56b;color:#100e0c;border:0;border-radius:1.5em">)" TXT_WEB_BUTTON R"(</button>
</form><p style="color:#9a948c">)" TXT_WEB_TIP R"(</p>)";

const char* kReply = "<meta charset=utf-8><body style='background:#100e0c;color:#f4efe8;font:17px system-ui'>";

// The network list for the form: each name once, the strongest first, hidden networks left out.
void scan_for_choices() {
  int found = WiFi.scanNetworks();
  int order[64];
  int n = 0;
  for (int i = 0; i < found && n < 64; i++) {
    if (WiFi.SSID(i).isEmpty()) continue;
    bool dup = false;
    for (int k = 0; k < n && !dup; k++) {
      if (WiFi.SSID(order[k]) != WiFi.SSID(i)) continue;
      dup = true;
      if (WiFi.RSSI(i) > WiFi.RSSI(order[k])) order[k] = i;
    }
    if (!dup) order[n++] = i;
  }
  for (int a = 1; a < n; a++)             // strongest first
    for (int b = a; b > 0 && WiFi.RSSI(order[b]) > WiFi.RSSI(order[b - 1]); b--) std::swap(order[b], order[b - 1]);
  choices = "";
  for (int k = 0; k < n && k < 40; k++) choices += "<option value=\"" + html_escape(WiFi.SSID(order[k])) + "\">";
  WiFi.scanDelete();
  Serial.printf("[portal] scan: %d networks\n", found);
}

void serve_form() {
  // The device token is never part of the page: anyone who joins the hotspot could read it.
  Serial.printf("[portal] http %s %s\n", page.hostHeader().c_str(), page.uri().c_str());
  String html = FPSTR(kForm);
  // The relay's address as typed in or found (never the token), first: the network names below could hold "%RELAY%".
  String relay = stored("relay");
  if (relay.startsWith("ws://") && relay.endsWith(":8787/ws")) relay = relay.substring(5, relay.length() - 8);
  html.replace("%RELAY%", html_escape(relay));
  String note;
  if (!lastNetwork.isEmpty()) {
    note = String("<p style=\"color:#ffb000\">") + TXT_WEB_NOREACH + "</p>";
    String name = lastNetwork;
    name.replace("&", "&amp;");
    name.replace("<", "&lt;");
    note.replace("%SSID%", name);
  }
  html.replace("%NOTE%", note);
  html.replace("%NETS%", choices);
  html.replace("%NAME%", ASSISTANT_NAME);
  page.send(200, "text/html; charset=utf-8", html);
}

void save_from_form() {
  String ssid = page.arg("ssid"), pass = page.arg("pass");
  if (!usable_network(ssid, pass)) {      // WiFi.begin() would never get on with these
    page.send(400, "text/html; charset=utf-8", String(kReply) + TXT_WEB_BAD);
    return;
  }
  char relay[140] = "";
  if (!page.arg("relay").isEmpty() && !pair_relay_url(page.arg("relay").c_str(), relay, sizeof relay)) {
    page.send(400, "text/html; charset=utf-8", String(kReply) + TXT_WEB_BADRELAY);
    return;
  }
  store.putString("ssid", ssid);
  store.putString("pass", pass);
  if (page.arg("forget") == "1") trust_forget();   // the token, the address and the pinned keys: pair again
  if (relay[0]) store.putString("relay", relay);
  if (!page.arg("token").isEmpty()) store.putString("token", page.arg("token"));   // for scripted setups
  page.send(200, "text/html; charset=utf-8", String(kReply) + TXT_WEB_SAVED);
  delay(800);
  ESP.restart();
}

// ---- the C6's ESP-Hosted firmware -------------------------------------------------------------------------------------
// The C6 must run the ESP-Hosted major.minor that the core was built with (2.13.1 in 3.3.13). C6-UPDATE downloads
// Espressif's matching C6 image from the URL the core names (espressif.github.io), checks that server against the CA
// bundle and writes the image into the C6's spare OTA slot over SDIO. A C6 too old to answer cannot be updated this
// way; README_BUILD.md has the route over its UART.
void log_hosted_versions() {
#if CONFIG_ESP_HOSTED_ENABLED
  static bool logged = false;
  if (logged || !hostedIsInitialized()) return;
  logged = true;
  uint32_t h[3], c[3];
  hostedGetHostVersion(&h[0], &h[1], &h[2]);
  hostedGetSlaveVersion(&c[0], &c[1], &c[2]);
  Serial.printf("[c6] ESP-Hosted host %lu.%lu.%lu, %s firmware %lu.%lu.%lu%s\n", (unsigned long)h[0], (unsigned long)h[1],
                (unsigned long)h[2], hostedGetSlaveTargetName(), (unsigned long)c[0], (unsigned long)c[1], (unsigned long)c[2],
                hostedHasUpdate() ? " - older than the host: send C6-UPDATE once Wi-Fi is up" : "");
#endif
}

void update_c6() {
#if CONFIG_ESP_HOSTED_ENABLED
  if (!hostedIsInitialized() || WiFi.status() != WL_CONNECTED) { Serial.println("[c6] ERR needs Wi-Fi connected"); return; }
  if (!hostedHasUpdate()) { Serial.println("[c6] OK already current"); return; }
  const char* url = hostedGetUpdateURL();
  Serial.printf("[c6] downloading %s\n", url);
  WiFiClientSecure tls;
  size_t caLen;
  const uint8_t* ca = relay_ca_bundle(caLen);
  tls.setCACertBundle(ca, caLen);
  HTTPClient http;
  http.setTimeout(20000);
  if (!http.begin(tls, url)) { Serial.println("[c6] ERR http begin"); return; }
  int status = http.GET(), total = http.getSize();
  if (status != 200 || total <= 0) {
    Serial.printf("[c6] ERR http %d size %d\n", status, total);
    http.end();
    return;
  }
  if (!hostedBeginUpdate()) { Serial.println("[c6] ERR update start"); http.end(); return; }
  WiFiClient& body = *http.getStreamPtr();
  static uint8_t chunk[2048];
  int written = 0;
  bool good = true;
  for (uint32_t lastByteAt = millis(); written < total && millis() - lastByteAt < 20000;) {
    size_t ready = body.available();
    if (!ready) { delay(2); continue; }
    size_t n = body.readBytes(chunk, std::min({ready, sizeof chunk, (size_t)(total - written)}));
    if (!hostedWriteUpdate(chunk, n)) { good = false; break; }
    written += n;
    lastByteAt = millis();
  }
  http.end();
  good = good && written == total && hostedEndUpdate() && hostedActivateUpdate();
  Serial.printf("[c6] %s (%d of %d bytes)\n", good ? "OK updated, restarting" : "ERR update failed", written, total);
  if (good) { delay(500); ESP.restart(); }
#else
  Serial.println("[c6] ERR no ESP-Hosted in this build");
#endif
}

void reset_boot_count(void*) {
  Preferences p;
  p.begin(kNvs, false);
  p.putUChar("boots", 0);
  p.end();
}

}  // namespace

// Three quick power cycles in a row (each shorter than BOOT_COUNT_WINDOW_MS) forget the network and open the hotspot.
// Only a real power-on counts: crashes, the watchdog and software restarts (flashing, saving Wi-Fi) reset the count.
bool net_boot_counter_check() {
  store.begin(kNvs, false);
  if (esp_reset_reason() != ESP_RST_POWERON) {
    store.putUChar("boots", 0);
    return false;
  }
  uint8_t boots = store.getUChar("boots", 0) + 1;
  store.putUChar("boots", boots);
  return boots >= BOOT_COUNT_RESET;
}

void net_boot_counter_clear_later() {
  static esp_timer_handle_t timer;
  esp_timer_create_args_t args = {};
  args.callback = reset_boot_count;
  args.name = "bootclr";
  esp_timer_create(&args, &timer);
  esp_timer_start_once(timer, (uint64_t)BOOT_COUNT_WINDOW_MS * 1000);
}

void net_wipe_wifi() {
  store.putString("ssid", "");
  store.putString("pass", "");
  store.putUChar("boots", 0);
}

bool net_has_credentials() { return !stored("ssid").isEmpty(); }
String net_relay_url() { return stored("relay", baked_relay_url()); }
String net_device_token() { return stored("token", baked_device_token()); }
String net_tz() { return stored("tz", DEFAULT_TZ); }

// The P4 has no radio of its own, so esp_random() draws real entropy only while the SAR ADC source is on (ESP-IDF,
// "Random Number Generation", ESP32-P4). It is switched on before the first draw and stays on: nothing else uses that
// ADC, and turning it off could cut another caller's draw short. On the S3 the radio feeds the RNG, and
// bootloader_random_enable() must not run while RF is in use (bootloader_random.h), so nothing happens there.
void net_entropy_on() {
#if CHIP_P4
  static bool done = false;
  if (!done) {
    bootloader_random_enable();
    done = true;
  }
#endif
}

String net_portal_ssid() {
  String chip = String((uint32_t)(ESP.getEfuseMac() >> 24), HEX);
  chip.toUpperCase();
  return String(PORTAL_SSID_PREFIX) + chip.substring(0, 4);
}
String net_portal_password() { return hotspotPassword; }

void net_start_portal() {
  lastNetwork = stored("ssid");
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);                 // the station side scans and keeps trying the saved network
  WiFi.disconnect(false, true);           // and the C6 forgets any station config of its own
  log_hosted_versions();
  scan_for_choices();
  if (hotspotPassword.isEmpty()) {
    // Eight characters without 0/o/1/l/i, which are hard to tell apart on a small round screen.
    const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789";
    net_entropy_on();
    for (int i = 0; i < 8; i++) hotspotPassword += letters[esp_random() % (sizeof letters - 1)];
  }
  String ssid = net_portal_ssid();
  bool up = WiFi.softAP(ssid.c_str(), hotspotPassword.c_str());
  Serial.printf("[portal] softAP %s (password on the screen) ok=%d ip=%s ch=%d\n", ssid.c_str(), up,
                WiFi.softAPIP().toString().c_str(), WiFi.channel());
  anyName.start(53, "*", WiFi.softAPIP());   // every name resolves to the form (captive portal)
  page.on("/save", HTTP_POST, save_from_form);
  page.on("/rescan", [] {
    scan_for_choices();
    page.sendHeader("Location", "/");
    page.send(302);
  });
  page.onNotFound(serve_form);
  page.begin();
  hotspotUp = true;
}

void net_connect_blocking(uint32_t ms) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  log_hosted_versions();
#ifdef CONFIG_ESP_MATTER_ENABLE_DATA_MODEL
  WiFi.enableIPv6();                      // Matter needs IPv6; link-local is enough (docs/matter.md)
#endif
  String ssid = stored("ssid");
  WiFi.begin(ssid.c_str(), stored("pass").c_str());
  for (uint32_t start = millis(); WiFi.status() != WL_CONNECTED && millis() - start < ms;) delay(200);
  bool joined = WiFi.status() == WL_CONNECTED;
  if (joined) WiFi.setSleep(false);
  Serial.printf("[wifi] %s \"%s\" status=%d ip=%s rssi=%d\n", joined ? "connected to" : "FAILED to join", ssid.c_str(),
                (int)WiFi.status(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
}

bool net_connected() { return WiFi.status() == WL_CONNECTED; }

void net_loop() {
  if (!hotspotUp) {
    static uint32_t lastTry = 0;
    if (WiFi.status() != WL_CONNECTED && millis() - lastTry > 10000) {
      lastTry = millis();
      WiFi.reconnect();
    }
    return;
  }
  anyName.processNextRequest();
  page.handleClient();
  if (lastNetwork.isEmpty()) return;
  // The saved network may come back (a router still starting after a power cut): try it every 30 s while nobody is
  // on the hotspot, and restart into normal use once it answers.
  if (WiFi.softAPgetStationNum() == 0 && millis() - lastRejoinAt > 30000) {
    lastRejoinAt = millis();
    WiFi.begin(lastNetwork.c_str(), stored("pass").c_str());
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("[portal] saved Wi-Fi is back, restarting");
    delay(300);
    ESP.restart();
  }
}

// Setup over USB (tools/wifi-setup.sh): the network arrives over the cable and goes to NVS; it is never echoed.
//   WIFI {"ssid":"..","pass":".."} | WIFI? | WIFI-FORGET | TZ <POSIX TZ> | TZ default | TZ? | C6? | C6-UPDATE | PORTAL-TEST
void net_serial_command(const String& line) {
  if (line.startsWith("WIFI ")) {
    JsonDocument cmd;
    if (deserializeJson(cmd, line.substring(5)) || !cmd["ssid"].is<const char*>()) {
      Serial.println("[wifi] ERR bad command");
      return;
    }
    String ssid = cmd["ssid"].as<String>(), pass = cmd["pass"] | "";
    if (!usable_network(ssid, pass)) {
      Serial.println("[wifi] ERR ssid/password length");
      return;
    }
    store.putString("ssid", ssid);
    store.putString("pass", pass);
    Serial.printf("[wifi] OK saved \"%s\", restarting to connect\n", ssid.c_str());
    delay(300);
    ESP.restart();
  } else if (line == "WIFI?") {
    Serial.printf("[wifi] ssid=\"%s\" status=%d ip=%s rssi=%d\n", stored("ssid").c_str(), (int)WiFi.status(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else if (line == "WIFI-FORGET") {
    net_wipe_wifi();
    Serial.println("[wifi] OK forgotten, restarting into setup mode");
    delay(300);
    ESP.restart();
  } else if (line == "TZ?") {
    Serial.printf("[tz] %s\n", net_tz().c_str());
  } else if (line.startsWith("TZ ")) {    // e.g. TZ CET-1CEST,M3.5.0,M10.5.0/3
    String tz = line.substring(3);
    tz.trim();
    if (tz == "default") store.remove("tz");
    else if (tz.length() >= 3 && tz.length() <= 63) store.putString("tz", tz);
    else {
      Serial.println("[tz] ERR length");
      return;
    }
    setenv("TZ", net_tz().c_str(), 1);
    tzset();
    Serial.printf("[tz] OK %s\n", net_tz().c_str());
  } else if (line == "C6?") {
#if CONFIG_ESP_HOSTED_ENABLED
    uint32_t h[3], c[3];
    hostedGetHostVersion(&h[0], &h[1], &h[2]);
    hostedGetSlaveVersion(&c[0], &c[1], &c[2]);
    Serial.printf("[c6] host %lu.%lu.%lu c6 %lu.%lu.%lu init %d update %d\n", (unsigned long)h[0], (unsigned long)h[1],
                  (unsigned long)h[2], (unsigned long)c[0], (unsigned long)c[1], (unsigned long)c[2],
                  (int)hostedIsInitialized(), (int)(hostedIsInitialized() && hostedHasUpdate()));
#endif
  } else if (line == "C6-UPDATE") {
    update_c6();
  } else if (line == "PORTAL-TEST") {     // opens the hotspot without forgetting the network (it rejoins and restarts)
    Serial.println("[wifi] opening setup hotspot (test)");
    net_start_portal();
  }
}
