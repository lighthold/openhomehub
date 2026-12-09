#pragma once
// Which of the relay's messages still count after the device cancelled a turn (a tap, the wake word over a reply, an
// alarm). Plain C++ with no Arduino calls, so cancel_gate_host/ tests it on the Mac; relay_client.cpp owns the one
// instance and asks it about every relay message.
//
// Why: the relay keeps sending the turn it is about to stop until the cancel reaches it. Those messages arrive after
// the device has already gone idle and possibly opened a new turn: a late {"state":"speaking"} or {"state":"idle"}
// would end the new turn's microphone, and late speech would play over the owner's question (and go into the mic).
// The socket keeps the order in both directions, so the relay's answer to cancel n, {"cancelled":n}, splits the stream:
// everything before it was sent before the relay saw the cancel, everything after it belongs to what comes next.
// Between the cancel and that answer the gate drops speech and the turn messages ({"state"}, {"listen"}); other
// commands (volume, alarms, cards) still apply.
//
// A relay that says {"proto":2} after hello answers every cancel that way (relay/src/device.ts). An older relay answers
// a cancel with {"state":"idle"} when something ran and with nothing otherwise: then that idle ends the window (and is
// not passed on), or kLegacyMs does, and the other states are passed on as before.
#include <stdint.h>

class CancelGate {
 public:
  static constexpr uint32_t kLegacyMs = 3000;     // an old relay that ran nothing never answers
  static constexpr uint32_t kAnswerMaxMs = 10000; // a relay with proto 2 answers within a round trip; this is a safety net

  // {"proto":n} from the relay, after hello (3 and up: it takes a wake word's pre-roll, relay_client.cpp).
  void relay_protocol(int proto) { proto_ = proto; }
  int protocol() const { return proto_; }
  // The connection dropped: nothing is in flight any more, and the next relay may be an older one.
  void reset() { waiting_ = 0; proto_ = 0; }
  // A cancel goes out now; returns its sequence number for {"t":"cancel","seq":n}.
  uint32_t cancel(uint32_t nowMs) {
    if (++seq_ == 0) seq_ = 1;                    // 0 means "nothing outstanding"
    waiting_ = seq_;
    since_ = nowMs;
    return seq_;
  }
  // {"cancelled":n}: only the answer to the latest cancel ends the window (an earlier one is still followed by stale
  // messages of the turn the later cancel stopped).
  void answered(uint32_t seq) {
    if (proto_ < 2) proto_ = 2;                   // only such a relay answers this way
    if (waiting_ && seq == waiting_) waiting_ = 0;
  }
  // One binary frame of speech: true to play it.
  bool speech(uint32_t nowMs) { return !waiting(nowMs); }
  // {"state":...} (idle: whether it is "idle") or {"listen":...}: true to act on it.
  bool turn_message(bool idle, uint32_t nowMs) {
    if (!waiting(nowMs)) return true;
    if (proto_ >= 2) return false;                // sent before the relay saw the cancel
    if (idle) waiting_ = 0;                       // an old relay's answer to the cancel: ends the window, not the next turn
    return !idle;
  }
  bool waiting(uint32_t nowMs) {
    if (waiting_ && nowMs - since_ > (proto_ >= 2 ? kAnswerMaxMs : kLegacyMs)) waiting_ = 0;
    return waiting_ != 0;
  }

 private:
  uint32_t seq_ = 0, waiting_ = 0, since_ = 0;
  int proto_ = 0;
};
