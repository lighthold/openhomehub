#pragma once
// Smart-home control through the owner's Home Assistant, on the local network (docs/home_assistant.md).
// The relay's voice tool home_control sends {"home":{"id":7,"text":"turn off the desk lamp","lang":"en"}}; the device
// posts the sentence to Home Assistant's conversation API (POST <url>/api/conversation/process with a long-lived
// token) and answers {"t":"home","id":7,"ok":true,"type":"action_done","speech":"Turned off the light"}.
// Home Assistant stays on the LAN: the relay never needs a way in, and the token never leaves the device.
// URL and token: HA_URL / HA_TOKEN in secrets.h (make_secrets.sh), or over USB with the serial command HA (stored in NVS).
// The installer's generic image has neither: there the relay asks Home Assistant itself (config.json homeAssistant,
// relay/src/homeassistant.ts), so the token stays on the Mac, and nothing here runs.
#include <Arduino.h>

void home_begin();                                                   // setup(): reads the NVS settings, starts the worker
bool home_available();                                               // URL and token set: hello says "home":true
void home_request(uint32_t id, const char* text, const char* lang);  // from the relay message handler (loop task)
bool home_take_result(String& json);                                 // relay_loop(): next finished answer to send
void home_serial_command(const String& line);                        // HA? | HA <url> <token> | HA default | HA off
