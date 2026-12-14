// The device's link to the relay (relay/, a Node service on a Mac): one WebSocket that carries the microphone up, the
// voice down and every command in between. RELAY_URL is ws://host[:port]/ws on the LAN (a Bonjour name such as
// my-mac.local works) or wss://host[:port]/ws behind TLS. The device token travels in the upgrade request's
// Authorization header; the relay also accepts ?token= from firmware 0.6 and older.
//
// Frames (the relay's side is relay/src/device.ts):
//   up, binary    the microphone: PCM16 LE mono 16 kHz, 20 ms (640 bytes) per frame; or one picture:
//                 "SNAP" + the request id (uint32 LE) + the JPEG
//   up, text      {"t":"hello","proto","fw","board","cam","matter","home","touch","ww":{"slots","loaded"}}, {"t":"cancel","seq"},
//                 {"t":"greet","reason":"alarm","label"}, {"t":"alarms","list"}, {"t":"timer","left"},
//                 {"t":"control_result","id","result","level" (volume only)},
//                 {"t":"snap_error","id","err"}, {"t":"home",...} (Home Assistant's answer, home.cpp),
//                 {"t":"approve","id","allow"}, {"t":"notify_seen","id"}, {"t":"meeting_stop"},
//                 {"t":"wake","bot","pre","det","rise"} (right before a wake word's mic stream),
//                 {"t":"ww","loaded","failed"}, {"t":"screen_button","id","b"}
//   down, binary  the assistant's voice: PCM16 LE mono 24 kHz
//   down, text    one JSON object; each key present is one command: state, chime, volume, alarm, timer, ww, ota,
//                 snap, home, usage, card, matter, wx (+f), status, notify, notify_seen, approve, approve_done,
//                 listen, meeting, look, busy, proto, cancelled, screen, screen_rm. The handlers below say what each
//                 does.
// A wake word's turn: when the relay said {"proto":3} or more, the mic stream starts with the PREROLL_MS before the
// detection ("pre": its bytes, the first ones of the stream; "det": how many ms of it came after the detection; "rise":
// how long before the detection the model's score rose, absent when the engine cannot say). The relay starts the command
// where the name ended (relay/src/preroll.ts). An older relay gets no pre-roll, and the wake message only for a bot.
// A cancel (a tap, the wake word over a reply, an alarm) carries a sequence number, and the relay answers it with
// {"cancelled":seq}. Until that answer arrives, speech and the turn messages (state, listen) still belong to the turn
// that was stopped and are dropped (cancel_gate.h says why and how an older relay is handled).
// While the relay records a meeting the mic streams whenever no turn runs, and the REC mark stays up (ui_agent.cpp)
// until {"meeting":{"on":false}} or the connection drops. A picture is taken only when asked for, shown on the
// screen while it is taken (ui_camera_mark), sent once and freed.
// Relay screens (protocol 4): hello announces "screens":{"max","items","buttons"} (config.h SCREENS_MAX ...), and only
// then does the relay send {"screen":{"id","title","items":[...],"buttons":["label",...]}} (set or replace) and
// {"screen_rm":"<id>"}. Items: {"t":"value","l","v","u"}, {"t":"text","x"}, {"t":"row","x","v","d":"on"|"warn"|"off"},
// {"t":"bar","l","p","v"}; an unknown "t" is left out. A button press goes up as {"t":"screen_button","id","b":index};
// the relay keeps the question it stands for. They are forgotten when the connection drops and sent again after
// hello. ui_screens.cpp draws them, screens.h keeps them; relay/src/screens.ts is the relay's side.
// Protocol 5: a device paired with the relay (no token built in, trust.h) checks the relay's identity before every
// connection that would carry its token. The library then never reconnects by itself: relay_loop() asks trust.cpp,
// and lets one connection attempt through when the relay proved itself (to the address it proved it on).
// Protocol 6: an alarm, timer or volume command with an id gets a result after the change and any state update.
#include "relay_client.h"
#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <esp_heap_caps.h>
#include <math.h>
#include "alarms.h"
#include "audio.h"
#include "camera.h"
#include "cancel_gate.h"
#include "config.h"
#include "device_bench.h"
#include "faces.h"
#include "home.h"
#include "hub.h"
#include "matter_accessory.h"
#include "net.h"
#include "ota.h"
#include "trust.h"
#include "ui.h"
#include "ui_screens.h"
#include "wake_store.h"

extern void onRelayState(const char*);

uint32_t g_ws_rx_bin = 0, g_ws_tx_bin = 0, g_ws_rx_txt = 0, g_ws_frag = 0;   // for the status line
bool g_ws_connected = false;

namespace {

WebSocketsClient sock;

// Reconnects: every 3 s; when the relay answers {"busy":...} (another live connection uses this token) the wait
// doubles up to 30 s, and it is 3 s again as soon as the relay accepts the device.
constexpr uint32_t kRetryMs = 3000, kRetryBusyMaxMs = 30000;
uint32_t busyWait = 0;
constexpr unsigned long kNever = 0xFFFFFFFFUL;   // a paired device: no reconnect without relay_loop()'s check
bool checked = false;                     // trust_paired() at relay_init
String dialled;                           // the URL the socket was begun with
String token;

void set_retry() { sock.setReconnectInterval(checked ? kNever : busyWait ? busyWait : kRetryMs); }

volatile bool micUp = false;              // a turn runs: the mic goes to the relay
volatile bool meeting = false;            // the relay records a meeting
volatile bool askListen = false;          // {"listen":true}: open the mic once the question has been spoken
volatile uint32_t pictureId = 0;          // a picture the relay asked for, taken in relay_loop()

// What still counts after a cancel. Used only from the loop task (the socket's callbacks run inside sock.loop()).
CancelGate gate;

bool send_text(String text) { return sock.isConnected() && sock.sendTXT(text); }

bool send_json(JsonDocument& doc) {
  if (!sock.isConnected()) return false;
  String text;
  serializeJson(doc, text);
  return sock.sendTXT(text);
}

uint32_t hex_colour(const char* s, uint32_t fallback) {
  return s && s[0] == '#' && strlen(s) == 7 ? (uint32_t)strtoul(s + 1, nullptr, 16) : fallback;
}

#if HUB_ENABLED
void put_switches(JsonArray out) {
  for (const auto& target : hub_targets().slots) if (*target.name) out.add(target.name);
}
#endif

void send_hello() {
  JsonDocument hello;
  hello["t"] = "hello";
  hello["proto"] = 6;
  hello["fw"] = FW_VERSION;
  hello["board"] = BOARD_NAME;
#if HAS_CAMERA
  hello["cam"] = camera_ready();
#else
  hello["cam"] = false;
#endif
#if HUB_ENABLED
  put_switches(hello["switches"].to<JsonArray>());
#endif
  hello["matter"] = matter_available();
  hello["home"] = home_available();
  hello["touch"] = (bool)APPROVE_BUTTONS;   // whether the approval card has Allow/Deny buttons
  ui_screens_hello(hello["screens"].to<JsonObject>());
#if !WAKE_ESPSR
  wake_store_hello(hello["ww"].to<JsonObject>());
#endif
  send_json(hello);
  relay_send_alarms();
  relay_send_timer();
}

// ---- commands from the relay -----------------------------------------------------------------------------------------
// A relay message is one JSON object; each known top-level key is a command. The table below runs them in its order
// ("state" first), each checking the type it expects. The message is passed along for commands that read a sibling
// key ("wx" takes "f").
using CommandFn = void (*)(JsonVariantConst value, JsonObjectConst message);
struct Command { const char* key; CommandFn run; };

void cmd_state(JsonVariantConst v, JsonObjectConst) {      // listening | thinking | speaking | idle
  const char* state = v.as<const char*>();
  if (!state || !gate.turn_message(!strcmp(state, "idle"), millis())) return;
  bench::record([&](BenchCounters& c) { c.state(state, millis()); });
  onRelayState(state);
}

void cmd_proto(JsonVariantConst v, JsonObjectConst) {      // the relay's protocol version, after hello
  if (v.is<int>()) gate.relay_protocol(v.as<int>());
}

void cmd_cancelled(JsonVariantConst v, JsonObjectConst) {  // the answer to {"t":"cancel","seq"}
  if (v.is<uint32_t>()) gate.answered(v.as<uint32_t>());
}

void cmd_chime(JsonVariantConst v, JsonObjectConst) {
  if (v.is<const char*>()) audio_chime(0);
}

// A missing id is a legacy command. A malformed id cannot be matched to a request, so skip the command.
int control_id(JsonVariantConst v) {
  if (!v.is<JsonObjectConst>()) return -1;
  if (v["id"].isUnbound()) return 0;
  int id = v["id"] | 0;
  return id > 0 ? id : -1;
}

void control_result(int id, const char* result, int level = 0) {
  if (!id) return;
  JsonDocument doc;
  doc["t"] = "control_result";
  doc["id"] = id;
  doc["result"] = result;
  if (level) doc["level"] = level;
  send_json(doc);
}

#if HUB_ENABLED
void cmd_matter_switch(JsonVariantConst v, JsonObjectConst) {
  int id = control_id(v);
  if (id <= 0 || !v["id"].is<int>()) return;
  auto name = v["name"].as<JsonString>();
  if (!name || name.size() != strlen(name.c_str()) || !v["on"].is<bool>() ||
      !hub_switch(name.c_str(), v["on"].as<bool>(), id)) control_result(id, "invalid");
}
#endif

// {"op":"up"|"down"} steps one level; {"op":"set","level":1..10} jumps (the relay counts from 1).
void cmd_volume(JsonVariantConst v, JsonObjectConst) {
  int id = control_id(v);
  if (id < 0) return;
  String op = v["op"] | "";
  int target = audio_volume_level();
  if (op == "up") target++;
  else if (op == "down") target--;
  else if (op == "set") {
    int level = v["level"] | 0;
    if (level < 1 || level > audio_volume_levels()) return control_result(id, "invalid");
    target = level - 1;
  } else return control_result(id, "invalid");
  audio_set_volume_level(target, false);
  control_result(id, "ok", audio_volume_level() + 1);
}

void cmd_alarm(JsonVariantConst v, JsonObjectConst) {
  int id = control_id(v);
  if (id < 0) return;
  const char* result = "invalid";
  if (v["label"].isUnbound() || v["label"].is<const char*>())
    result = alarms_apply(v["op"] | "", v["time"] | "", v["label"] | "");
  relay_send_alarms();
  control_result(id, result);
}

// {"op":"set","secs":720} starts the countdown and shows its screen; {"op":"cancel"} stops it. Either way the relay
// hears back how much is left.
void cmd_timer(JsonVariantConst v, JsonObjectConst) {
  int id = control_id(v);
  if (id < 0) return;
  String op = v["op"] | "";
  int secs = v["secs"] | 0;
  const char* result = "ok";
  if (op == "cancel") faces_timer_cancel();
  else if (op == "set" && secs >= 1 && secs <= 86400) {
    faces_timer_set(secs);
    ui_show_face(FACE_TIMER);
  } else result = "invalid";
  relay_send_timer();
  control_result(id, result);
}

#if !WAKE_ESPSR
void cmd_wake_models(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) wake_store_want(v["models"].as<JsonArrayConst>());
}
#endif

void cmd_ota(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) ota_offer(v["version"] | "", v["size"] | 0u, v["md5"] | "", v["board"] | "");
}

void cmd_snap(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) pictureId = v["id"] | 0u;
}

void cmd_home(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) home_request(v["id"] | 0u, v["text"] | "", v["lang"] | "");
}

void cmd_usage(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) ui_set_talk_left(v["left"] | -1.0f, v["limit"] | 30.0f);
}

void cmd_card(JsonVariantConst v, JsonObjectConst) {
  if (v.is<const char*>()) ui_show_card(6000);
}

void cmd_matter(JsonVariantConst v, JsonObjectConst) {    // the voice tool show_matter_code
  if (v.is<JsonObjectConst>()) matter_request_card();
}

void cmd_weather(JsonVariantConst v, JsonObjectConst message) {
  if (v.is<const char*>()) ui_set_weather(v.as<const char*>(), message["f"] | 0);
}

void cmd_status(JsonVariantConst v, JsonObjectConst) {
  if (v.is<const char*>()) ui_set_status(v.as<const char*>());
}

// A notification card goes up at once (with a chime) only when it is neither quiet nor low priority and nothing else
// holds the screen or the speaker; otherwise it waits behind the badge. The relay reads a high one out itself.
void cmd_notify(JsonVariantConst v, JsonObjectConst) {
  if (!v.is<JsonObjectConst>()) return;
  bool lowPriority = String(v["prio"] | "normal") == "low";
  bool free = !relay_meeting() && !audio_playing() && ui_idle();
  bool popUp = free && !lowPriority && !(v["quiet"] | false);
  ui_notify(v["id"] | 0u, v["title"] | "", v["body"] | "", popUp);
  if (popUp) audio_chime(0);
}

void cmd_notices_seen(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) ui_notices_seen_all();
}

void cmd_approve(JsonVariantConst v, JsonObjectConst) {
  if (!v.is<JsonObjectConst>()) return;
  bool buttons = APPROVE_BUTTONS && (v["touch"] | false);   // the minis have no buttons and answer by voice
  ui_approval(v["id"] | 0u, v["title"] | "", buttons, v["voice"] | false, v["secs"] | 60);
}

void cmd_approve_done(JsonVariantConst v, JsonObjectConst) {
  if (!v.is<JsonObjectConst>()) return;
  ui_approval_done(v["id"] | 0u);
  askListen = false;
}

void cmd_listen(JsonVariantConst v, JsonObjectConst) {      // the relay asked a yes/no question
  if (!v.is<bool>() || !v.as<bool>() || !gate.turn_message(false, millis())) return;
  audio_stream_end();
  askListen = true;
}

void cmd_meeting(JsonVariantConst v, JsonObjectConst) {
  if (!v.is<JsonObjectConst>()) return;
  meeting = v["on"] | false;
  ui_meeting(meeting, v["secs"] | 0u);
  if (!meeting) relay_end_turn();
}

void cmd_screen(JsonVariantConst v, JsonObjectConst) {
  if (v.is<JsonObjectConst>()) ui_screen_set(v.as<JsonObjectConst>());
}

void cmd_screen_rm(JsonVariantConst v, JsonObjectConst) {
  if (v.is<const char*>()) ui_screen_remove(v.as<const char*>());
}

void cmd_look(JsonVariantConst v, JsonObjectConst) {
  if (!v.is<JsonObjectConst>()) return;
  ui_set_look(v["name"] | "", hex_colour(v["eye"] | "", FACE_RGB_DEFAULT), hex_colour(v["accent"] | "", ACCENT_RGB_DEFAULT));
}

const Command kCommands[] = {
  {"proto", cmd_proto},     {"cancelled", cmd_cancelled},   // before "state": they decide what still counts
  {"state", cmd_state},     {"chime", cmd_chime},         {"volume", cmd_volume},       {"alarm", cmd_alarm},
  {"timer", cmd_timer},
#if HUB_ENABLED
  {"matter_switch", cmd_matter_switch},
#endif
#if !WAKE_ESPSR
  {"ww", cmd_wake_models},
#endif
  {"ota", cmd_ota},         {"snap", cmd_snap},           {"home", cmd_home},           {"usage", cmd_usage},
  {"card", cmd_card},       {"matter", cmd_matter},       {"wx", cmd_weather},          {"status", cmd_status},
  {"notify", cmd_notify},   {"notify_seen", cmd_notices_seen}, {"approve", cmd_approve}, {"approve_done", cmd_approve_done},
  {"listen", cmd_listen},   {"meeting", cmd_meeting},     {"look", cmd_look},
  {"screen", cmd_screen},   {"screen_rm", cmd_screen_rm},
};

// {"busy":{"reason":...}}: the relay is serving another connection with this token. Retry later, doubling the wait up
// to kRetryBusyMaxMs. Any other message means this connection is the one being served.
bool refused_as_busy(JsonObjectConst message) {
  JsonVariantConst busy = message["busy"];
  if (busy.is<JsonObjectConst>()) {
    busyWait = busyWait ? min<uint32_t>(busyWait * 2, kRetryBusyMaxMs) : 2 * kRetryMs;
    Serial.printf("[relay] busy (%s): next try in %lu s\n", (const char*)(busy["reason"] | "?"), (unsigned long)(busyWait / 1000));
    return true;
  }
  if (busyWait) {
    busyWait = 0;
    set_retry();
  }
  return false;
}

void on_text(const uint8_t* text, size_t len) {
  if (len > 9 && !memcmp(text, "{\"screen", 8)) Serial.println("[relay] screen");   // its texts stay off the log
  else Serial.printf("[relay] %.*s\n", (int)min<size_t>(len, 120), (const char*)text);
  JsonDocument doc;
  if (deserializeJson(doc, text, len) != DeserializationError::Ok) return;
  JsonObjectConst message = doc.as<JsonObjectConst>();
  if (refused_as_busy(message)) return;
  for (const Command& command : kCommands) {
    JsonVariantConst value = message[command.key];
    if (!value.isNull()) command.run(value, message);
  }
}

void on_lost() {
#if HUB_ENABLED
  hub_disconnected();
#endif
  set_retry();
  if (g_ws_connected) {
    Serial.println("[relay] disconnected");
    onRelayState("idle");                  // a turn cannot go on without the relay
  }
  g_ws_connected = false;
  bench::record([](BenchCounters& c) { c.state("idle", 0); });
  gate.reset();                            // nothing of the old connection is still on its way
  ui_screens_clear();                      // the relay sends them again after hello
  micUp = false;
  askListen = false;
  if (meeting) {                           // the recording is the relay's; hello brings the mark back
    meeting = false;
    audio_mic_stream(false);
    ui_meeting(false, 0);
    wake_resume();
  }
}

void on_socket(WStype_t type, uint8_t* payload, size_t len) {
  switch (type) {
    case WStype_CONNECTED:
      g_ws_connected = true;
      Serial.println("[relay] connected");
      send_hello();
      break;
    case WStype_BIN:
      g_ws_rx_bin += len;
      if (len >= 2 && gate.speech(millis())) {
        bench::record([](BenchCounters& c) { c.audio(millis()); });
        audio_play((const int16_t*)payload, len / 2);
      }
      break;
    case WStype_FRAGMENT_BIN_START:
    case WStype_FRAGMENT:
    case WStype_FRAGMENT_FIN:
      g_ws_frag++;
      break;
    case WStype_TEXT:
      g_ws_rx_txt++;
      on_text(payload, len);
      break;
    case WStype_DISCONNECTED:
      on_lost();
      break;
    default:
      break;
  }
}

// ws[s]://host[:port]/path -> its parts; true for TLS (wss://, or a URL without a scheme).
bool parse_ws_url(const String& url, String& host, uint16_t& port, String& path) {
  bool plain = url.startsWith("ws://");
  int skip = plain ? 5 : url.startsWith("wss://") ? 6 : 0;
  String rest = url.substring(skip);
  int slash = rest.indexOf('/');
  String authority = slash < 0 ? rest : rest.substring(0, slash);
  path = slash < 0 ? String("/") : rest.substring(slash);
  int colon = authority.lastIndexOf(':');
  long p = colon > 0 ? authority.substring(colon + 1).toInt() : 0;
  host = colon > 0 ? authority.substring(0, colon) : authority;
  port = (p > 0 && p < 65536) ? (uint16_t)p : (plain ? 80 : 443);
  return !plain;
}

// The relay asked for a picture (its "look" tool): take it, send it, free it. Blocks the loop task for about a
// second; LVGL draws in its own task, so the camera mark shows the whole time.
void send_picture(uint32_t id) {
  const char* problem = "no camera";
#if HAS_CAMERA
  if (camera_ready()) {
    ui_camera_mark(true);
    uint32_t began = millis();
    uint8_t* jpeg = nullptr;
    size_t size = 0;
    bool delivered = false;
    if (camera_capture_jpeg(&jpeg, &size)) {
      // One binary frame: "SNAP", the id (uint32 LE), the JPEG.
      auto* frame = (uint8_t*)heap_caps_malloc(size + 8, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (frame) {
        memcpy(frame, "SNAP", 4);
        for (int b = 0; b < 4; b++) frame[4 + b] = (uint8_t)(id >> (8 * b));
        memcpy(frame + 8, jpeg, size);
        delivered = sock.isConnected() && sock.sendBIN(frame, size + 8);
        heap_caps_free(frame);
        if (!delivered) problem = "send failed";
        Serial.printf("[cam] picture %lu sent=%d (%u bytes)\n", (unsigned long)id, delivered, (unsigned)size);
      } else problem = "out of memory";
      camera_release(jpeg);
    } else problem = "capture failed";
    while (millis() - began < 600) delay(10);   // keep the mark up long enough to be noticed
    ui_camera_mark(false);
    if (delivered) return;
  }
#endif
  JsonDocument err;
  err["t"] = "snap_error";
  err["id"] = id;
  err["err"] = problem;
  send_json(err);
}

// The mic's loudness for the face while listening: -50..-10 dBFS -> 0..255.
uint8_t mic_level(const int16_t* pcm, size_t n) {
  double energy = 0;
  for (size_t i = 0; i < n; i++) energy += (double)pcm[i] * pcm[i];
  float dbfs = 10.f * log10f((float)(energy / n) / (32768.f * 32768.f) + 1e-9f);
  return (uint8_t)constrain((dbfs + 50.f) * 255.f / 40.f, 0.f, 255.f);
}

}  // namespace

// The relay's HTTP address for the firmware download: wss://h/ws -> https://h, ws://h:8787/ws -> http://h:8787.
String relay_http_base(const String& wsUrl) {
  String base;
  if (wsUrl.startsWith("wss://")) base = "https://" + wsUrl.substring(6);
  else if (wsUrl.startsWith("ws://")) base = "http://" + wsUrl.substring(5);
  else base = "https://" + wsUrl;
  if (base.endsWith("/ws")) base.remove(base.length() - 3);   // the path only, never a host like ws.example.com
  return base;
}

// The CA bundle (Mozilla's roots) that the esp32 core already links into every image. Defined even when
// RELAY_TLS_VERIFY is 0: the C6 radio firmware download (net.cpp) always checks its server.
extern const uint8_t crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t crt_bundle_end[] asm("_binary_x509_crt_bundle_end");
const uint8_t* relay_ca_bundle(size_t& size) {
  size = crt_bundle_end - crt_bundle_start;
  return crt_bundle_start;
}

namespace {

void begin_socket(const String& url) {
  dialled = url;
  String host, path;
  uint16_t port;
  if (!parse_ws_url(url, host, port, path)) sock.begin(host.c_str(), port, path.c_str());
  else {
#if RELAY_TLS_VERIFY
    size_t caLen;
    const uint8_t* ca = relay_ca_bundle(caLen);
    sock.beginSslWithBundle(host.c_str(), port, path.c_str(), ca, caLen);
#else
    sock.beginSSL(host.c_str(), port, path.c_str());   // RELAY_TLS_VERIFY 0: no certificate check
#endif
  }
  // The token is a header, never part of the URL. "Origin: file://" is what the library sends by default.
  sock.setExtraHeaders(("Origin: file://\r\nAuthorization: Bearer " + token).c_str());
  sock.onEvent(on_socket);
  set_retry();
  sock.enableHeartbeat(15000, 3000, 2);
}

// A paired device's way in: the relay proves itself (trust_check_relay, which also finds it at a new address), then
// one connection attempt. Every kRetryMs (or the busy wait) while not connected.
void checked_connect() {
  static uint32_t lastTry = 0;
  static bool tried = false;
  if (sock.isConnected() || !net_connected()) return;
  if (tried && millis() - lastTry < (busyWait ? busyWait : kRetryMs)) return;
  tried = true;
  String url = net_relay_url();
  bool ok = trust_check_relay(url);
  lastTry = millis();                     // after the check, which can take a few seconds
  if (!ok) return;
  if (url != dialled) begin_socket(url);
  sock.setReconnectInterval(0);
  sock.loop();                            // the one attempt: TCP, then the upgrade request with the token
  sock.setReconnectInterval(kNever);
}

}  // namespace

void relay_init(const String& url, const String& tok) {
  token = tok;
  checked = trust_paired();
  if (checked) dialled = "";              // begun in checked_connect(), with the address the relay proved
  else begin_socket(url);
}

// Speech still muted after a cancel stays muted: the turn opening now is not what it belongs to.
void relay_begin_turn(const char* wakeBot) {
  wake_pause();
  bool pre = wakeBot && sock.isConnected() && gate.protocol() >= 3;
  int64_t endUs = 0;
  size_t samples = audio_mic_stream(true, pre, &endUs);
  if (wakeBot && (*wakeBot || samples)) {
    JsonDocument w;
    w["t"] = "wake";
    w["bot"] = wakeBot;
    int64_t atUs;
    uint32_t riseMs;
    if (samples) {
      w["pre"] = samples * 2;
      if (wake_last_detection(&atUs, &riseMs)) {
        w["det"] = (uint32_t)constrain((endUs - atUs) / 1000, (int64_t)0, (int64_t)1000);
        if (riseMs != UINT32_MAX) w["rise"] = min<uint32_t>(riseMs, 2000);
      }
    }
    send_json(w);
  }
  micUp = true;
}

void relay_end_turn() {
  micUp = false;
  audio_mic_stream(false);
}

void relay_cancel() {
  bench::record([](BenchCounters& c) { c.state("idle", 0); });
  relay_end_turn();
  if (!sock.isConnected()) {
    Serial.println("[relay] cancel: not connected");
    return;
  }
  uint32_t seq = gate.cancel(millis());
  bool sent = send_text("{\"t\":\"cancel\",\"seq\":" + String(seq) + "}");
  if (!sent) gate.reset();                 // no answer will come
  Serial.printf("[relay] cancel %lu sent=%d\n", (unsigned long)seq, sent);
}

void relay_send_alarms() {
  send_text("{\"t\":\"alarms\",\"list\":" + alarms_json() + "}");
}

void relay_send_timer() {                 // seconds left on the countdown, 0 when none runs ("how long is left?")
  if (!sock.isConnected()) return;
  // Round up so a one-second timer still reports as running after drawing its screen.
  long left = (max<long>(0, faces_timer_left_ms()) + 999) / 1000;
  send_text("{\"t\":\"timer\",\"left\":" + String(left) + "}");
}

void relay_greet(const String& label) {
  if (!sock.isConnected()) return;
  // The greeting comes after the answer to any earlier cancel (the relay handles messages in order), so the gate lets
  // it through by itself.
  JsonDocument g;
  g["t"] = "greet";
  g["reason"] = "alarm";
  g["label"] = label;
  send_json(g);
}

void relay_send_wake_models() {
#if !WAKE_ESPSR
  if (!sock.isConnected()) return;
  JsonDocument r;
  wake_store_result(r);
  send_json(r);
#endif
}

void relay_send_approval(uint32_t id, bool allow) {
  send_text("{\"t\":\"approve\",\"id\":" + String(id) + ",\"allow\":" + (allow ? "true" : "false") + "}");
}

void relay_meeting_stop() {
  send_text("{\"t\":\"meeting_stop\"}");
}

void relay_disconnect() {
  sock.disconnect();
  g_ws_connected = false;
}

bool relay_meeting() { return meeting; }
bool relay_streaming() { return micUp; }

bool relay_take_listen() {
  if (!askListen || audio_playing()) return false;
  askListen = false;
  return true;
}

void relay_loop() {
  if (checked) checked_connect();
  sock.loop();
#if HUB_ENABLED
  int request;
  bool accepted;
  if (hub_result(request, accepted)) control_result(request, accepted ? "ok" : "failed");
  if (hub_targets_changed() && g_ws_connected) {
    JsonDocument message;
    message["t"] = "switches";
    put_switches(message["list"].to<JsonArray>());
    send_json(message);
  }
#endif
  if (uint32_t id = pictureId) {
    pictureId = 0;
    send_picture(id);
  }
  String homeAnswer;
  while (home_take_result(homeAnswer)) send_text(homeAnswer);
  uint32_t seen;
  while (ui_notice_take_seen(&seen)) send_text("{\"t\":\"notify_seen\",\"id\":" + String(seen) + "}");
  char screenId[33];
  int button;
  if (ui_screen_take_button(screenId, sizeof screenId, &button)) {   // the id is [a-z0-9_-] only (screens.h valid_id)
    send_text("{\"t\":\"screen_button\",\"id\":\"" + String(screenId) + "\",\"b\":" + String(button) + "}");
  }
  if (micUp && sock.isConnected()) {
    static int16_t frame[320];             // 20 ms
    size_t n = audio_read_mic(frame, 320, 5);
    if (n) {
      if (sock.sendBIN((uint8_t*)frame, n * 2)) g_ws_tx_bin += n * 2;
      ui_set_mic_level(mic_level(frame, n));
    }
  }
  ui_set_speaking_level(audio_out_level());
}
