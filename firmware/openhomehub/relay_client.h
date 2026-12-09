#pragma once
#include <Arduino.h>
// The WebSocket to the relay (relay_client.cpp has the frames both ways).
void relay_init(const String& url, const String& token);
void relay_loop();
// The mic goes to the relay (the wake word pauses). wakeBot: a wake word started the turn (the bot whose model fired,
// "" for the default): its {"t":"wake"} goes first, with the pre-roll when the relay takes one. nullptr: a tap, a
// spoken yes or no, a meeting.
void relay_begin_turn(const char* wakeBot = nullptr);
void relay_end_turn();                    // the mic stops
void relay_cancel();                      // a tap while it talks: stop now and drop speech still on its way
void relay_send_alarms();                 // the set alarms, for the relay's answers
void relay_send_timer();                  // the countdown's seconds left
void relay_greet(const String& label);    // an alarm was dismissed: the relay says good morning
void relay_send_wake_models();            // the wake-word models changed (wake_store_sync)
void relay_send_approval(uint32_t id, bool allow);   // Allow or Deny on the approval card
void relay_meeting_stop();                // the REC mark was tapped
void relay_disconnect();                  // before an OTA download (frees the TLS session); it reconnects by itself
bool relay_meeting();                     // the relay records a meeting
bool relay_streaming();                   // the mic goes to the relay right now
bool relay_take_listen();                 // the relay wants a spoken yes or no and its question has finished
String relay_http_base(const String& wsUrl);       // ws(s)://host[:port]/ws -> http(s)://host[:port]
const uint8_t* relay_ca_bundle(size_t& size);      // the CA bundle for TLS (the relay, the C6 firmware download)
