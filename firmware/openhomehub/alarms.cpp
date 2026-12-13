// The loop owns the alarm list. A voice command gets its result after the NVS write completes.
#include "alarms.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <time.h>
#include "alarm_list.h"

namespace {

AlarmList alarms;

bool write_list(const char* text) {
  Preferences p;
  if (!p.begin("alarms", false)) return false;
  size_t written = p.putString("list", text);
  p.end();
  return written == strlen(text);
}

}  // namespace

void alarms_init() {
  Preferences p;
  p.begin("alarms", true);
  String s = p.getString("list", "");
  p.end();
  alarms.load(s.c_str());
  Serial.printf("[alarms] %d stored\n", alarms.used);
}

const char* alarms_apply(const char* op, const char* time, const char* label) {
  return alarms.apply(op, time, label, write_list);
}

String alarms_json() {
  JsonDocument doc;
  JsonArray list = doc.to<JsonArray>();
  char hhmm[6];
  for (int i = 0; i < alarms.used; i++) {
    int minute = alarms.entries[i].minute;
    snprintf(hhmm, sizeof hhmm, "%02d:%02d", minute / 60, minute % 60);
    JsonObject a = list.add<JsonObject>();
    a["time"] = hhmm;
    a["label"] = alarms.entries[i].label;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

bool alarms_due(String& label) {
  static int checked = -1;                // the minute already looked at
  struct tm now;
  if (!getLocalTime(&now, 0)) return false;   // the clock is not set yet (no NTP)
  int minute = now.tm_hour * 60 + now.tm_min;
  if (minute == checked) return false;
  checked = minute;
  int i = alarms.find(minute);
  if (i < 0) return false;
  label = alarms.entries[i].label;
  alarms.remove_at(i);                    // ring even if NVS is unavailable
  if (!alarms.store(write_list)) Serial.println("[alarms] could not persist removal");
  Serial.printf("[alarms] %02d:%02d rings\n", minute / 60, minute % 60);
  return true;
}
