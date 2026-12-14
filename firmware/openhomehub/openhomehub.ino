// OpenHomeHub firmware: a desk voice assistant that talks to the owner's relay.
// Boards (BOARD in ../build.sh): the round 800 px orb and the 720 px cube on Waveshare ESP32-P4 boards (Wi-Fi through
// an ESP32-C6), and the 360 and 240 px minis on a Waveshare ESP32-S3-CAM. Arduino-ESP32 3.3, LVGL 9.3,
// arduinoWebSockets.
// README_BUILD.md explains the build, the partitions and the serial commands.
//
// One rule keeps the threads simple: the session state (what the device is doing) changes only in loop(). Other tasks
// (wake word, relay socket, touch) set flags or call the handlers below from the loop task.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <time.h>
#include "config.h"
#include "device_bench.h"
#include "board.h"
#include "ui.h"
#include "net.h"
#include "pairing.h"
#include "trust.h"
#include "audio.h"
#include "relay_client.h"
#include "alarms.h"
#include "faces.h"
#include "ota.h"
#include "camera.h"
#include "i18n.h"
#include "matter_accessory.h"
#include "hub.h"
#include "home.h"
#include "wake_store.h"
#include "src/airplay/airplay.h"

extern volatile uint32_t g_ui_frames;                 // ui.cpp: face frames drawn
extern uint32_t g_ws_rx_bin, g_ws_tx_bin, g_ws_rx_txt, g_ws_frag;   // relay_client.cpp: socket counters
extern bool g_ws_connected;

// ==== session state ===================================================================================================
enum class Session { SETUP, JOINING, IDLE, LISTENING, THINKING, SPEAKING, FAILED };
static volatile Session session = Session::IDLE;
static volatile bool replyClosing = false;            // the relay went idle; the reply's audio is still playing
static volatile bool wakeFlag = false;                // set by the wake-word task, handled in loop()
static volatile bool stopFlag = false;                // the stop word was heard (wake task), handled in loop()
static esp_reset_reason_t resetCause;                 // shown in the status line (1 power-on, 3 software, 4 panic, 5-7 watchdog)
static bool pairingMode = false;                      // no token yet: pairing.cpp runs instead of everything else

static bool time_reached(uint32_t at) { return (int32_t)(millis() - at) >= 0; }   // safe across the millis() wrap

static void enter(Session s) {
  session = s;
  if (s == Session::IDLE) ui_set_state(UI_IDLE);
  else if (s == Session::LISTENING) ui_set_state(UI_LISTENING);
  else if (s == Session::THINKING) ui_set_state(UI_THINKING);
  else if (s == Session::SPEAKING) ui_set_state(UI_SPEAKING);
  else if (s == Session::SETUP) ui_set_state(UI_PORTAL);
}

static bool talking() {
  return session == Session::LISTENING || session == Session::THINKING || session == Session::SPEAKING;
}

static void back_to_idle() {
  replyClosing = false;
  enter(Session::IDLE);
  wake_resume();
}

// Opens a turn when the device is free; otherwise just keeps the wake word listening. wakeBot: a wake word's turn
// (relay_begin_turn sends its pre-roll), nullptr for a tap.
static void start_turn(const char* wakeBot = nullptr) {
  if (session != Session::IDLE) {
    wake_resume();
    return;
  }
  enter(Session::LISTENING);
  relay_begin_turn(wakeBot);
}

// relay_client.cpp calls this for every {"state": ...} the relay sends.
void onRelayState(const char* state) {
  if (!strcmp(state, "listening")) {
    enter(Session::LISTENING);
  } else if (!strcmp(state, "thinking")) {            // the owner stopped talking: the mic goes off
    relay_end_turn();
    audio_stream_end();
    enter(Session::THINKING);
  } else if (!strcmp(state, "speaking")) {            // one wake word, one answer
    relay_end_turn();
    audio_stream_begin();
    enter(Session::SPEAKING);
#if AUDIO_ECHO_REF
    wake_resume();                                    // the echo canceller takes the device's own voice out: listen on
#endif
  } else if (!strcmp(state, "idle")) {                // idle once the queued reply has played (see finish_reply)
    audio_stream_end();
    replyClosing = true;
  }
}

static void on_wake_word() { wakeFlag = true; }
static void on_stop_word() { stopFlag = true; }

// ==== alarms and the countdown ========================================================================================
// A due alarm or a finished timer rings until a tap (or the stop word on the minis), with the alarm chime every 2.2 s,
// and stops by itself after ten minutes. It is heard even when muted, and it ends any turn in progress.
struct Ringing {
  bool on = false;
  uint32_t since = 0, nextChime = 0;
  String label;                                       // the alarm's label, "timer", or "test" (serial RING)
} ringing;

static void ring_start(const String& label) {
  ringing.on = true;
  ringing.since = ringing.nextChime = millis();
  ringing.label = label;
  ui_alarm(true, label.c_str());
  audio_mute_bypass(true);
}

static void ring_stop(bool sayGoodMorning) {
  ringing.on = false;
  ui_alarm(false, "");
  audio_mute_bypass(false);
  audio_flush_playback();
  if (sayGoodMorning) relay_greet(ringing.label);
}

static void ring_service() {
  String label;
  bool timerDone = faces_timer_running() && faces_timer_left_ms() <= 0;
  if (!ringing.on && timerDone) {
    faces_timer_cancel();
    label = "timer";
    relay_send_timer();
  }
  if (!ringing.on && (timerDone || alarms_due(label))) {
    if (session != Session::IDLE) {
      relay_cancel();
      audio_flush_playback();
      replyClosing = false;
      enter(Session::IDLE);
    }
    ring_start(label);
    relay_send_alarms();
  }
  if (!ringing.on) return;
  if (time_reached(ringing.nextChime)) {
    audio_chime(1);
    ringing.nextChime = millis() + 2200;
  }
  if (millis() - ringing.since > 10UL * 60 * 1000) ring_stop(false);
}

// ==== touch ===========================================================================================================
// A tap stops a ringing alarm (and a real alarm, not a timer, gets a good morning), interrupts the device while it
// listens, thinks or speaks, and otherwise starts a turn. During a meeting recording only the REC mark ends it.
static void on_tap() {
  if (ringing.on) {
    ring_stop(ringing.label != "timer" && ringing.label != "test");
    return;
  }
  bool busy = talking() || audio_playing();
  if (relay_meeting() && !busy) return;
  if (busy) {
    Serial.println("[tap] interrupt");
    relay_cancel();
    audio_flush_playback();
    back_to_idle();
    return;
  }
  start_turn();
}

// ==== serial console ==================================================================================================
// One command per line. Every module sees every line and acts on its own commands (net, audio, AirPlay, Matter,
// Home Assistant); the ones below drive the session.
static void run_command(const String& cmd) {
  if (bench::command(cmd)) return;
#if HUB_ENABLED
  if (cmd.startsWith("THREAD ") || cmd.startsWith("HUB ")) {
    hub_serial(cmd.c_str());
    return;
  }
#endif
  net_serial_command(cmd);
  audio_debug_command(cmd);
  airplay_serial_command(cmd);
  matter_serial_command(cmd);
  home_serial_command(cmd);
  trust_serial_command(cmd);
  if (cmd == "TALK") {
    Serial.println("[talk] simulated wake");
    start_turn();
  } else if (cmd == "TAP") {
    on_tap();
  } else if (cmd.startsWith("TIMER ")) {
    faces_timer_set(cmd.substring(6).toInt());
    ui_show_face(FACE_TIMER);
    relay_send_timer();
  } else if (cmd.startsWith("FACE ")) {
    ui_show_face(cmd.substring(5).toInt());
  } else if (cmd == "SHOT") {
    faces_dump();
  } else if (cmd.startsWith("TALKLEFT ")) {
    ui_set_talk_left(cmd.substring(9).toFloat(), 30);
  } else if (cmd == "RING") {
    ring_start("test");
  }
}

static void read_console() {
  static String line;
  static bool overflow = false;
  constexpr size_t limit = sizeof("THREAD JOIN ") - 1 + 254 * 2 + 1;   // full dataset and optional CR
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch != '\n') {
      if (line.length() >= limit || !ch || !line.concat(ch)) overflow = true;
      continue;
    }
    line.trim();
    if (!overflow && line.length()) run_command(line);
    if (line.startsWith("THREAD ")) memset(line.begin(), 0, line.length());
    line = "";
    overflow = false;
  }
}

// Every 5 s, because the boot log is gone by the time USB reconnects.
static void status_line() {
  static uint32_t last = 0, framesThen = 0;
  if (millis() - last <= 5000) return;
  last = millis();
  uint32_t frames = g_ui_frames;
  Serial.printf("[status] eyes %lu/5s boot %d up %lus mode %d wifi %d relay %d tx %lu rx %lu txt %lu frag %lu heap %u psram %u\n",
                (unsigned long)(frames - framesThen), (int)resetCause, millis() / 1000, (int)session, (int)WiFi.status(),
                (int)g_ws_connected, (unsigned long)g_ws_tx_bin, (unsigned long)g_ws_rx_bin, (unsigned long)g_ws_rx_txt,
                (unsigned long)g_ws_frag, ESP.getFreeHeap(), ESP.getFreePsram());
  framesThen = frames;
}

// ==== loop helpers ====================================================================================================
static void handle_wake_word() {
  if (!wakeFlag) return;
  wakeFlag = false;
  const char* bot = wake_last_bot();                  // that bot's conversation answers
  Serial.printf("[wake] heard (%s)\n", *bot ? bot : "default");
#if AUDIO_ECHO_REF
  // Heard over its own voice: stop the reply, as a tap does, and open a new turn.
  if (session == Session::SPEAKING || (session == Session::IDLE && replyClosing)) {
    Serial.println("[wake] interrupt");
    relay_cancel();
    audio_flush_playback();
    back_to_idle();
  }
#endif
  start_turn(bot);
}

// The stop word (STOP_WORD builds, the minis): heard only while the device speaks or an alarm rings, and then does what
// a tap would. A real alarm gets its good morning, as after a tap.
static void handle_stop_word() {
  bool speaking = session == Session::SPEAKING || (replyClosing && audio_playing());
  wake_stop_listen(ringing.on || speaking);
  if (!stopFlag) return;
  stopFlag = false;
  Serial.println("[wake] stop word");
  if (ringing.on) {
    ring_stop(ringing.label != "timer" && ringing.label != "test");
    if (session == Session::IDLE) wake_resume();      // the detection paused the engine
  } else if (speaking) {
    relay_cancel();
    audio_flush_playback();
    back_to_idle();
  } else {
    wake_resume();
  }
}

// Meeting recording: the mic streams whenever nothing else needs it; an alarm takes it back.
static void meeting_mic() {
  if (!relay_meeting()) return;
  bool free = session == Session::IDLE && !replyClosing && !audio_playing() && !ringing.on;
  if (free && !relay_streaming()) relay_begin_turn();
  else if (ringing.on && relay_streaming()) relay_end_turn();
}

// A turn cannot end without the relay: after 6 s offline while listening or thinking, give it up.
static void abandon_offline_turn() {
  static uint32_t lostAt = 0;
  bool stuck = (session == Session::LISTENING || session == Session::THINKING) && !g_ws_connected;
  if (!stuck) {
    lostAt = 0;
    return;
  }
  if (!lostAt) {
    lostAt = millis() | 1;
    return;
  }
  if (millis() - lostAt <= 6000) return;
  Serial.println("[relay] not connected: turn abandoned");
  lostAt = 0;
  relay_end_turn();
  back_to_idle();
}

// After the relay goes idle, wait until the reply has played; 35 s at most (the speech ring holds about 21 s).
static void finish_reply() {
  static uint32_t closingSince = 0;
  if (!replyClosing) {
    closingSince = 0;                                 // a tap may have ended the reply early
    return;
  }
  if (!closingSince) closingSince = millis();
  if (audio_playing() && millis() - closingSince <= 35000) return;
  closingSince = 0;
  relay_end_turn();
  back_to_idle();
}

// The BOOT key: a short press is one level louder (wrapping to the lowest), a press over 600 ms one level quieter.
// In the case the key is covered; swipes on the screen do the same.
static void boot_key() {
  static bool held = false;
  static uint32_t pressedAt = 0, lastChange = 0;
  bool down = digitalRead(PIN_BOOT) == LOW;
  if (down == held || millis() - lastChange <= 30) return;   // 30 ms debounce
  lastChange = millis();
  held = down;
  if (down) {
    pressedAt = millis();
    return;
  }
  int level = audio_volume_level();
  level = millis() - pressedAt > 600 ? max(0, level - 1) : (level + 1) % audio_volume_levels();
  audio_set_volume_level(level, true);
}

static bool quiet_moment() {
  return session == Session::IDLE && !ringing.on && !relay_meeting();
}

// New wake-word models from the relay are fetched only while nobody talks; detection pauses for the download.
static void sync_wake_models() {
#if !WAKE_ESPSR
  if (!wake_store_pending() || !g_ws_connected || !quiet_moment() || audio_playing()) return;
  wake_pause();
  wake_store_sync(net_relay_url(), net_device_token(), [](bool begin) {
    if (begin) {
      lvgl_port_lock(0);
      delay(20);
    } else {
      lvgl_port_unlock();
    }
  });
  relay_send_wake_models();
  wake_resume();
#endif
}

// A firmware update runs only when the device is unused. The screen says so first; then LVGL is held so no panel
// flush runs while flash writes switch the cache off (the panel keeps showing its last frame).
static void install_update() {
  if (!ota_pending() || !quiet_moment() || faces_timer_running()) return;
  ui_set_state(UI_THINKING);
  ui_banner(TXT_UPDATING);
  wake_pause();
  relay_disconnect();
  delay(200);
  lvgl_port_lock(0);
  delay(60);
  ota_run(net_relay_url(), net_device_token());       // restarts when it succeeds
  lvgl_port_unlock();
  ui_banner("");
  back_to_idle();
}

// AirPlay shares the speaker: an alarm silences music within 50 ms, a reply within 100 ms, and while the mic listens
// (a turn or a meeting) it plays at -25 dB. Otherwise it returns to full over 300 ms. The receiver keeps decoding
// throughout, so the music stays in sync.
static void duck_music() {
  if (ringing.on) airplay_duck(0.0f, 50);
  else if (session == Session::SPEAKING || replyClosing) airplay_duck(0.0f, 100);
  else if (session == Session::LISTENING || session == Session::THINKING || relay_meeting()) airplay_duck(0.0562f, 100);
  else airplay_duck(1.0f, 300);
}

static void touch_input() {
  if (ui_tapped()) on_tap();
  if (int hold = ui_hold_event()) {                   // hold: the Matter button; without Matter it acts as a tap
    if (matter_available() && !ringing.on && session == Session::IDLE) matter_hold(hold);
    else if (hold == HOLD_PRESS) on_tap();
  }
}

static void log_memory(const char* step) {
  Serial.printf("[boot] %s (internal free %u, largest %u)\n", step, heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

static void open_setup() {
  net_start_portal();                                 // hotspot, DNS and the form; it restarts after saving
  enter(Session::SETUP);                              // after the portal exists, so the screen can show its password
}

// ==== Arduino entry points ============================================================================================
void setup() {
#if HUB_ENABLED
  Serial.setRxBufferSize(640);   // a full hex dataset can arrive in one USB write
#endif
  Serial.begin(115200);
  resetCause = esp_reset_reason();
  // Internal RAM is scarce (Wi-Fi buffers, TLS, the wake engine): ordinary allocations above 256 bytes go to PSRAM.
  // Drivers that need internal or DMA memory ask for it with heap_caps.
  heap_caps_malloc_extmem_enable(256);
  net_entropy_on();                                   // true random numbers for keys and the hotspot password
  board_init();                                       // I2C, panel, touch, backlight, LVGL
#if HAS_CAMERA
  camera_init();                                      // reports "cam":false in hello when no sensor answers
#endif
  ui_init();
  if (net_boot_counter_check()) net_wipe_wifi();      // three quick power cycles forget the Wi-Fi
  audio_init();
  alarms_init();
  pinMode(PIN_BOOT, INPUT_PULLUP);
  if (!net_has_credentials()) {
    open_setup();
    return;                                           // loop() serves the portal
  }
  log_memory("connecting wifi");
  net_connect_blocking(20000);
  if (!net_connected()) {                             // moved house or changed password: setup, and keep retrying
    Serial.println("[boot] saved Wi-Fi unreachable, opening setup hotspot");
    open_setup();
    net_boot_counter_clear_later();
    return;
  }
  configTzTime(net_tz().c_str(), "pool.ntp.org", "time.google.com");
  if (net_device_token().isEmpty()) {                 // the installer's image, or a forgotten pairing: pair first
    pairingMode = true;
    pairing_begin();                                  // restarts into normal use once paired
    net_boot_counter_clear_later();
    return;
  }
  log_memory("relay_init");
  home_begin();                                       // first: hello reports whether Home Assistant is set up
  relay_init(net_relay_url(), net_device_token());
  log_memory("wake_begin");
#if WAKE_WORD_ENABLED
  if (!wake_begin(on_wake_word)) Serial.println("[boot] wake word unavailable, tap to talk");
  else if (wake_stop_begin(on_stop_word)) Serial.println("[boot] stop word ready while it speaks or rings");
#endif
  log_memory("setup done");
  net_boot_counter_clear_later();
  enter(Session::IDLE);
  // Matter starts its own task and mDNS, so it comes after the relay, the wake word and the codec have their memory;
  // anything else using mDNS starts after it (docs/matter.md). AirPlay shares Matter's mDNS and comes last.
  log_memory("matter");
  matter_begin();
#if HUB_ENABLED
  hub_begin();
#endif
  airplay_begin();
}

void loop() {
  if (pairingMode) {                                  // no relay, no wake word, no Matter yet: only pairing
    read_console();
    net_loop();
    pairing_loop();
    boot_key();
    ui_loop();
    delay(5);
    return;
  }
  read_console();
  const bool measure = bench::active;
  const uint32_t start = measure ? micros() : 0;
  status_line();
  net_loop();
  for (int pass = 0; pass < 4; pass++) relay_loop();  // several pumps per loop so incoming speech never backs up
  handle_wake_word();
  handle_stop_word();
  if (relay_take_listen() && session != Session::IDLE) {   // the relay asked a yes/no question
    enter(Session::LISTENING);
    relay_begin_turn();
  }
  uint32_t approvalId;
  if (int answer = ui_approval_answer(&approvalId)) relay_send_approval(approvalId, answer > 0);
  if (ui_meeting_stop_tapped()) relay_meeting_stop();
  meeting_mic();
  abandon_offline_turn();
  finish_reply();
  boot_key();
  ota_mark_good_if_due(g_ws_connected);
  sync_wake_models();
  install_update();
  duck_music();
  audio_loop();
  const uint32_t display = measure ? micros() : 0;
  ui_loop();
  const uint32_t displayUs = measure ? micros() - display : 0;
  touch_input();
  matter_loop();
  if (int steps = ui_swipe()) audio_set_volume_level(audio_volume_level() + steps, true);   // swipe up or down
  ring_service();
  if (measure) {
    uint32_t elapsed = micros() - start;
    bench::record([&](BenchCounters& c) {
      c.peak(c.loopMax, elapsed);
      c.peak(c.displayMax, displayUs);
    });
  }
  delay(2);
}
