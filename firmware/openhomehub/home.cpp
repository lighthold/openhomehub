// Smart-home control through Home Assistant's conversation API, on the local network. See home.h and
// docs/home_assistant.md. Home Assistant decides what a sentence means and which devices it may touch: only the
// entities exposed to Assist (Settings > Voice assistants > Expose) can be switched.
#include "home.h"
#include "relay_client.h"   // relay_ca_bundle(): an https:// Home Assistant URL is checked against the same CA bundle
#include "secrets.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#ifndef HA_URL
#define HA_URL ""       // secrets.h from before make_secrets.sh knew about Home Assistant
#endif
#ifndef HA_TOKEN
#define HA_TOKEN ""
#endif

static const uint32_t HTTP_TIMEOUT_MS = 8000;   // the relay waits HOME_TIMEOUT_MS (12 s) per request
static const size_t MAX_TEXT = 240;
static const size_t MAX_SPEECH = 300;

struct Req { uint32_t id; char text[MAX_TEXT + 1]; char lang[3]; };
struct Res { char json[MAX_SPEECH + 160]; };
static QueueHandle_t reqQ = nullptr, resQ = nullptr;
static String gUrl, gToken;
static bool gOff = false;

static void load() {
  Preferences p; p.begin("home", true);
  gOff = p.getBool("off", false);
  gUrl = p.getString("url", HA_URL);
  gToken = p.getString("token", HA_TOKEN);
  p.end();
  gUrl.trim(); while (gUrl.endsWith("/")) gUrl.remove(gUrl.length() - 1);
  gToken.trim();
}
bool home_available() { return !gOff && gUrl.startsWith("http") && gToken.length() > 20; }

// One sentence to Home Assistant. Fills the answer for the relay; never logs the sentence, the answer or the token.
static void handle(const Req& r, Res& out) {
  JsonDocument res; res["t"] = "home"; res["id"] = r.id; res["ok"] = false;
  if (WiFi.status() != WL_CONNECTED) res["err"] = "offline";
  else {
    String url = gUrl + "/api/conversation/process";
    WiFiClient plain; WiFiClientSecure tls;
    HTTPClient http; http.setTimeout(HTTP_TIMEOUT_MS); http.setConnectTimeout(4000);
    bool begun;
    if (url.startsWith("https://")) { size_t n; const uint8_t* ca = relay_ca_bundle(n); tls.setCACertBundle(ca, n); begun = http.begin(tls, url); }
    else begun = http.begin(plain, url);
    if (!begun) res["err"] = "bad url";
    else {
      http.addHeader("Authorization", "Bearer " + gToken);
      http.addHeader("Content-Type", "application/json");
      JsonDocument body; body["text"] = r.text; if (r.lang[0]) body["language"] = r.lang;
      String b; serializeJson(body, b);
      uint32_t t0 = millis();
      int code = http.POST(b);
      if (code == 200) {
        // https://contributors.home-assistant.io/core/internals/conversation-api/: response.response_type is action_done,
        // query_answer or error (then data.code: no_intent_match, no_valid_targets, failed_to_handle, unknown);
        // the spoken answer is response.speech.plain.speech.
        JsonDocument filter;
        filter["response"]["response_type"] = true;
        filter["response"]["speech"]["plain"]["speech"] = true;
        filter["response"]["data"]["code"] = true;
        JsonDocument d;
        String payload = http.getString();
        if (deserializeJson(d, payload, DeserializationOption::Filter(filter))) res["err"] = "bad answer";
        else {
          const char* type = d["response"]["response_type"] | "";
          String speech = d["response"]["speech"]["plain"]["speech"] | "";
          if (speech.length() > MAX_SPEECH) {             // cut on a UTF-8 character boundary
            size_t n = MAX_SPEECH; while (n > 0 && (speech[n] & 0xC0) == 0x80) n--;
            speech = speech.substring(0, n);
          }
          res["ok"] = strcmp(type, "error") != 0;
          res["type"] = type;
          res["speech"] = speech;
          if (d["response"]["data"]["code"].is<const char*>()) res["code"] = d["response"]["data"]["code"];
        }
      } else if (code == 401 || code == 403) res["err"] = "unauthorized";
      else if (code > 0) res["err"] = "http " + String(code);
      else res["err"] = "unreachable";
      Serial.printf("[home] %lu -> %d in %lu ms\n", (unsigned long)r.id, code, (unsigned long)(millis() - t0));
      http.end();
    }
  }
  size_t n = serializeJson(res, out.json, sizeof out.json);
  if (n == 0 || n >= sizeof out.json - 1) {             // escaping made it too long: keep the result, drop the words
    res.remove("speech"); serializeJson(res, out.json, sizeof out.json);
  }
}

// Requests run one after another in their own task, so the loop keeps the relay socket and the mic moving.
static void worker(void*) {
  static Req r; static Res out;
  for (;;) {
    if (xQueueReceive(reqQ, &r, portMAX_DELAY) != pdTRUE) continue;
    handle(r, out);
    xQueueSend(resQ, &out, pdMS_TO_TICKS(1000));
  }
}

void home_begin() {
  load();
  Serial.printf("[home] %s\n", home_available() ? "Home Assistant set up" : gOff ? "off" : "not set up (HA_URL/HA_TOKEN)");
  if (!resQ) resQ = xQueueCreate(4, sizeof(Res));   // also carries the "not set up" answers
  if (!home_available() || reqQ) return;
  reqQ = xQueueCreate(4, sizeof(Req));
  if (!reqQ || !resQ || xTaskCreatePinnedToCore(worker, "home", 8192, nullptr, 2, nullptr, 1) != pdPASS) {
    Serial.println("[home] could not start"); gOff = true;
  }
}

void home_request(uint32_t id, const char* text, const char* lang) {
  static Req r; r = {}; r.id = id;
  strlcpy(r.text, text ? text : "", sizeof r.text);
  if (lang && (!strcmp(lang, "de") || !strcmp(lang, "en"))) strlcpy(r.lang, lang, sizeof r.lang);
  if (home_available() && reqQ && r.text[0] && xQueueSend(reqQ, &r, 0) == pdTRUE) return;
  static Res out;   // not set up, empty, or four already waiting: answer now so the relay does not wait for its timeout
  snprintf(out.json, sizeof out.json, "{\"t\":\"home\",\"id\":%lu,\"ok\":false,\"err\":\"%s\"}", (unsigned long)id,
           !home_available() ? "not set up" : !r.text[0] ? "empty" : "busy");
  if (resQ) xQueueSend(resQ, &out, 0);
}

bool home_take_result(String& json) {
  static Res out;
  if (!resQ || xQueueReceive(resQ, &out, 0) != pdTRUE) return false;
  json = out.json;
  return true;
}

// USB setup (the token is never printed): HA? | HA <url> <token> | HA default (back to secrets.h) | HA off
void home_serial_command(const String& line) {
  if (line == "HA?") { Serial.printf("[home] %s url=%s token=%s\n", home_available() ? "on" : "off", gUrl.c_str(), gToken.length() ? "set" : "none"); return; }
  if (!line.startsWith("HA ")) return;
  String a = line.substring(3); a.trim();
  Preferences p; p.begin("home", false);
  if (a == "default") { p.remove("url"); p.remove("token"); p.remove("off"); }
  else if (a == "off") p.putBool("off", true);
  else {
    int sp = a.indexOf(' ');
    String url = sp > 0 ? a.substring(0, sp) : "", tok = sp > 0 ? a.substring(sp + 1) : "";
    tok.trim();
    if (!url.startsWith("http://") && !url.startsWith("https://")) { Serial.println("[home] ERR url must start with http:// or https://"); p.end(); return; }
    if (tok.length() < 20) { Serial.println("[home] ERR token missing"); p.end(); return; }
    p.putString("url", url); p.putString("token", tok); p.putBool("off", false);
  }
  p.end();
  Serial.println("[home] OK saved, restarting"); delay(300); ESP.restart();   // hello and the worker pick it up on boot
}
