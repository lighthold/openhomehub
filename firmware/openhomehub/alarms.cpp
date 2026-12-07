#include "alarms.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <time.h>

namespace {

constexpr int kSlots = 8;                 // more than anyone sets; a ninth "set" is ignored
constexpr size_t kLabelMax = 40;

struct Entry {
  int16_t minute;                         // minute of the day, 0..1439
  char label[kLabelMax + 1];
};
Entry entries[kSlots];
int used = 0;

// "HH:MM" -> minute of the day, or -1.
int parse_hhmm(const char* s) {
  if (!s || strlen(s) != 5 || s[2] != ':') return -1;
  for (int i : {0, 1, 3, 4}) if (!isdigit((unsigned char)s[i])) return -1;
  int h = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[3] - '0') * 10 + (s[4] - '0');
  return h < 24 && m < 60 ? h * 60 + m : -1;
}
void format_hhmm(int minute, char out[6]) { snprintf(out, 6, "%02d:%02d", minute / 60, minute % 60); }

int find(int minute) {
  for (int i = 0; i < used; i++) if (entries[i].minute == minute) return i;
  return -1;
}
void remove_at(int i) {
  for (int k = i + 1; k < used; k++) entries[k - 1] = entries[k];
  used--;
}

// Stored as one string, a line "HH:MM|label" per alarm, the format earlier firmware wrote, so set alarms survive an
// update.
void store() {
  String s;
  char hhmm[6];
  for (int i = 0; i < used; i++) {
    format_hhmm(entries[i].minute, hhmm);
    s += hhmm; s += '|'; s += entries[i].label; s += '\n';
  }
  Preferences p;
  p.begin("alarms", false);
  p.putString("list", s);
  p.end();
}

}  // namespace

void alarms_init() {
  Preferences p;
  p.begin("alarms", true);
  String s = p.getString("list", "");
  p.end();
  used = 0;
  for (int from = 0; from < (int)s.length() && used < kSlots;) {
    int to = s.indexOf('\n', from);
    if (to < 0) to = s.length();
    String line = s.substring(from, to);
    from = to + 1;
    int minute = parse_hhmm(line.substring(0, 5).c_str());
    if (minute < 0 || line.length() < 6 || line[5] != '|' || find(minute) >= 0) continue;
    entries[used].minute = minute;
    strlcpy(entries[used].label, line.c_str() + 6, sizeof entries[used].label);
    used++;
  }
  Serial.printf("[alarms] %d stored\n", used);
}

void alarms_apply(const char* op, const char* time, const char* label) {
  int minute = parse_hhmm(time);
  if (!strcmp(op, "set")) {
    if (minute < 0) return;
    int i = find(minute);
    if (i < 0) {
      if (used == kSlots) return;
      i = used++;
      entries[i].minute = minute;
    }
    strlcpy(entries[i].label, label ? label : "", sizeof entries[i].label);   // the same time again: a new label
  } else if (!strcmp(op, "cancel")) {
    if (time && !strcmp(time, "all")) used = 0;
    else if (minute >= 0 && find(minute) >= 0) remove_at(find(minute));
  } else return;
  store();
  Serial.printf("[alarms] %s %s: %d set\n", op, time ? time : "", used);
}

String alarms_json() {
  JsonDocument doc;
  JsonArray list = doc.to<JsonArray>();
  char hhmm[6];
  for (int i = 0; i < used; i++) {
    format_hhmm(entries[i].minute, hhmm);
    JsonObject a = list.add<JsonObject>();
    a["time"] = hhmm;
    a["label"] = entries[i].label;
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
  int i = find(minute);
  if (i < 0) return false;
  label = entries[i].label;
  remove_at(i);                           // an alarm rings once
  store();
  Serial.printf("[alarms] %02d:%02d rings (%s)\n", minute / 60, minute % 60, label.c_str());
  return true;
}
