// Host test of cancel_gate.h. A small model of the device's session (the parts of openhomehub.ino's onRelayState,
// handle_wake_word and finish_reply, and relay_client.cpp's handling of speech, that decide whether a turn survives)
// is fed the message orders the relay produces when the owner says the wake word over a reply. The same scenario runs
// once with the gate and once with what the firmware did before it (OldMute: speech muted from the cancel until an
// "idle", unmuted again when a turn opens, every state acted on), and the test checks that the old way really loses
// the new turn, so the scenario is the bug and not a case that never failed.
#include <cstdio>
#include <cstring>
#include "cancel_gate.h"

static int failures = 0;
#define CHECK(cond)                                                                    \
  do {                                                                                 \
    if (!(cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); failures++; } \
  } while (0)

// The firmware before the gate (relay_client.cpp's muteIncoming).
struct OldMute {
  bool mute = false;
  uint32_t at = 0;
  void relay_protocol(int) {}
  void reset() { mute = false; }
  uint32_t cancel(uint32_t now) { mute = true; at = now; return 0; }
  void answered(uint32_t) {}
  void turn_opened() { mute = false; }           // relay_begin_turn() cleared it
  bool speech(uint32_t now) { if (mute && now - at > 3000) mute = false; return !mute; }
  bool turn_message(bool idle, uint32_t) { if (idle) mute = false; return true; }
};
struct Gate : CancelGate {
  void turn_opened() {}
};

enum Session { IDLE, LISTENING, THINKING, SPEAKING };

template <typename G>
struct Device {
  G gate;
  Session session = IDLE;
  bool mic = false, replyClosing = false;
  int played = 0, staleHeard = 0;
  uint32_t now = 0;

  // openhomehub.ino onRelayState(), reached through relay_client.cpp cmd_state() and the gate.
  void state(const char* s) {
    if (!gate.turn_message(!strcmp(s, "idle"), now)) return;
    if (!strcmp(s, "listening")) session = LISTENING;
    else if (!strcmp(s, "thinking")) { mic = false; session = THINKING; }
    else if (!strcmp(s, "speaking")) { mic = false; session = SPEAKING; }
    else if (!strcmp(s, "idle")) replyClosing = true;
  }
  void listen() {                                  // {"listen":true}: the mic would open for a yes or no
    if (gate.turn_message(false, now)) session = LISTENING;
  }
  void speech(bool stale) {
    if (!gate.speech(now)) return;
    played++;
    if (stale) staleHeard++;
  }
  // handle_wake_word() over a reply: cancel, flush, back to idle, open the new turn (relay_begin_turn()).
  void wake_over_reply() {
    gate.cancel(now);
    replyClosing = false;
    session = LISTENING;
    mic = true;
    gate.turn_opened();
  }
  // finish_reply(): the flushed reply has nothing left to play, so a closing reply ends at once.
  void loop() {
    if (!replyClosing) return;
    replyClosing = false;
    mic = false;
    session = IDLE;
  }
};

// The relay with {"proto":2}: before the cancel reaches it, the old turn's speech, an approval's {"listen"} and its
// "idle" (the reply had just been sent completely) are on their way; then {"cancelled":1}; then the new turn.
template <typename G>
void wake_over_reply_new_relay(Device<G>& d, bool& keptTurn, bool& clean) {
  d.gate.relay_protocol(2);
  d.state("speaking");
  d.speech(false);
  d.wake_over_reply();
  d.now += 5; d.speech(true); d.loop();
  d.now += 5; d.speech(true); d.loop();
  d.now += 5; d.listen(); d.loop();
  d.now += 5; d.state("idle"); d.loop();
  keptTurn = d.mic && d.session == LISTENING;     // still listening to the owner after everything stale
  d.now += 5; d.gate.answered(1); d.loop();
  d.now += 400; d.state("listening"); d.loop();
  d.now += 900; d.state("thinking"); d.loop();
  clean = d.staleHeard == 0 && d.session == THINKING && !d.mic;
}

static void test_wake_over_reply() {
  Device<OldMute> old;
  bool keptOld = true, cleanOld = true;
  wake_over_reply_new_relay(old, keptOld, cleanOld);
  CHECK(!keptOld);                                 // the bug: the stale idle ended the new turn's microphone
  CHECK(old.staleHeard == 2);                      // and the old reply played over the question

  Device<Gate> dev;
  bool kept = false, clean = false;
  wake_over_reply_new_relay(dev, kept, clean);
  CHECK(kept);
  CHECK(clean);
  CHECK(dev.played == 1);                          // only the reply's speech before the wake word
  dev.now += 2000; dev.state("speaking"); dev.speech(false); dev.speech(false);
  CHECK(dev.played == 3);                          // the new answer plays
  CHECK(dev.session == SPEAKING);
}

// An older relay (no {"proto"}): it answers the cancel with "idle" when something ran. That idle must not end the new
// turn, speech before it stays muted, and the new turn's states are acted on as before.
static void test_old_relay() {
  Device<Gate> d;
  d.state("speaking");
  d.wake_over_reply();
  d.now += 5; d.speech(true); d.loop();
  d.now += 5; d.state("idle"); d.loop();          // the old relay's answer to the cancel
  CHECK(d.mic && d.session == LISTENING);
  CHECK(d.staleHeard == 0);
  d.now += 5; d.speech(false);
  CHECK(d.played == 1);                            // the window ended with that idle
  d.now += 300; d.state("thinking");
  CHECK(d.session == THINKING);

  Device<Gate> quiet;                              // nothing ran: no answer at all; the window ends after 3 s
  quiet.wake_over_reply();
  quiet.now += 100; quiet.speech(true);
  CHECK(quiet.played == 0);
  quiet.now += 200; quiet.state("listening");      // an old relay's new-turn state is still acted on
  CHECK(quiet.session == LISTENING);
  quiet.now += CancelGate::kLegacyMs; quiet.speech(false);
  CHECK(quiet.played == 1);
}

// Two cancels before the first answer: the first answer does not end the window.
static void test_two_cancels() {
  CancelGate g;
  g.relay_protocol(2);
  uint32_t a = g.cancel(0), b = g.cancel(10);
  CHECK(a != b && a && b);
  g.answered(a);
  CHECK(!g.speech(20));
  CHECK(!g.turn_message(true, 20));
  g.answered(b);
  CHECK(g.speech(30));
  CHECK(g.turn_message(false, 30));
}

// The answer is what ends the window, and an {"cancelled"} also tells the gate the relay is a new one.
static void test_answer_without_proto_and_limits() {
  CancelGate g;
  uint32_t s = g.cancel(0);
  CHECK(g.turn_message(false, 10));                // an old relay assumed: non-idle states pass
  g.answered(s);
  CHECK(g.speech(11));
  uint32_t t = g.cancel(100);
  CHECK(!g.turn_message(false, 110));              // now known as proto 2: states wait for the answer
  CHECK(!g.speech(100 + CancelGate::kAnswerMaxMs)); // still waiting at the limit
  CHECK(g.speech(101 + CancelGate::kAnswerMaxMs));  // the safety net
  (void)t;
  g.cancel(200000);
  g.reset();                                       // the connection dropped
  CHECK(g.speech(200001));
  CHECK(g.turn_message(true, 200001));
  CancelGate w;                                    // millis() wraps after 49 days
  w.relay_protocol(2);
  uint32_t u = w.cancel(0xFFFFFFF0u);
  CHECK(!w.speech(0x10));
  w.answered(u);
  CHECK(w.speech(0x20));
}

int main() {
  test_wake_over_reply();
  test_old_relay();
  test_two_cancels();
  test_answer_without_proto_and_limits();
  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("cancel gate: all checks passed\n");
  return 0;
}
