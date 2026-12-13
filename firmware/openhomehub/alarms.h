#pragma once
#include <Arduino.h>
// Alarms set by voice ("wake me at 6:30"): each rings once at a local HH:MM and is then gone. They are stored in NVS
// (namespace "alarms", key "list") so a reboot keeps them.
void   alarms_init();
// What the relay asks for: op "set" (time "HH:MM", label) or "cancel" (time "HH:MM" or "all").
const char* alarms_apply(const char* op, const char* time, const char* label);
String alarms_json();                     // the set alarms for the relay: [{"time":"06:30","label":"..."}, ...]
bool   alarms_due(String& label);         // true once when a set alarm's minute begins; the alarm is then removed
