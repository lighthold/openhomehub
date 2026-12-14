#pragma once
// The bots' wake-word models in the "model" flash partition (wake_store.cpp), and keeping them in step with what the
// relay asks for ({"ww":{"models":[...]}}, relay/src/bots.ts).
#include <Arduino.h>
#include <ArduinoJson.h>
bool wake_store_begin(void (*onWake)());     // loads every stored model into the engine; false: no engine (tap still works)
const char* wake_store_last_bot();           // the bot whose wake word fired last ("" for none)
void wake_store_want(JsonArrayConst models); // the relay's list: kept until wake_store_sync() runs
bool wake_store_pending();
uint32_t wake_store_fingerprint();
// A replacement takes over only after verification, engine load and a durable directory write.
// flashLock(true/false) brackets each flash write (the P4's display must not flush meanwhile).
void wake_store_sync(const String& relayWsUrl, const String& token, void (*flashLock)(bool));
void wake_store_hello(JsonObject ww);        // {"slots":n,"loaded":[ids]} in hello
void wake_store_result(JsonDocument& d);     // {"t":"ww","loaded":[...],"failed":[{"id","err"}]} after a sync
void wake_store_pause();
void wake_store_resume();
void wake_store_debug(const String& c);      // WAKE?, WAKETEST ON|OFF, CUTOFF <slot> <0..1>
