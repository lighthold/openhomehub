// One-shot local alarms. A relay change only becomes visible once its complete list has reached storage.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct AlarmList {
  static constexpr int kSlots = 8;
  static constexpr size_t kLabelMax = 40;
  struct Entry {
    int16_t minute;                       // minute of the day, 0..1439
    char label[kLabelMax + 1];
  };
  Entry entries[kSlots] = {};
  int used = 0;

  static int parse_hhmm(const char* s) {
    if (!s || strlen(s) != 5 || s[2] != ':') return -1;
    for (int i = 0; i < 5; i++) if (i != 2 && (s[i] < '0' || s[i] > '9')) return -1;
    int h = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[3] - '0') * 10 + (s[4] - '0');
    return h < 24 && m < 60 ? h * 60 + m : -1;
  }

  int find(int minute) const {
    for (int i = 0; i < used; i++) if (entries[i].minute == minute) return i;
    return -1;
  }

  void remove_at(int i) {
    for (int k = i + 1; k < used; k++) entries[k - 1] = entries[k];
    used--;
  }

  // Older relays count characters, but the label fits 40 bytes. Never cut inside a UTF-8 character.
  static void copy_label(Entry& entry, const char* label, size_t length) {
    if (length > kLabelMax) {
      length = kLabelMax;
      while (length && (label[length] & 0xC0) == 0x80) length--;
    }
    memcpy(entry.label, label, length);
    entry.label[length] = 0;
  }

  // The format earlier firmware wrote, so alarms survive an update.
  void load(const char* text) {
    used = 0;
    while (*text && used < kSlots) {
      const char* line = text;
      size_t n = strcspn(line, "\n");
      text += n + (line[n] == '\n');
      if (n < 6 || line[5] != '|') continue;
      char time[6] = {};
      memcpy(time, line, 5);
      int minute = parse_hhmm(time);
      if (minute < 0 || find(minute) >= 0) continue;
      entries[used].minute = minute;
      copy_label(entries[used++], line + 6, n - 6);
    }
  }

  using Write = bool (*)(const char* text);
  bool store(Write write) const {
    // putString returns zero on failure and for an empty string. A blank line clears the list unambiguously.
    if (!used) return write("\n");
    char text[kSlots * (6 + kLabelMax + 1) + 1];
    size_t at = 0;
    for (int i = 0; i < used; i++) {
      int m = entries[i].minute;
      int n = snprintf(text + at, sizeof text - at, "%02d:%02d|%s\n", m / 60, m % 60, entries[i].label);
      if (n < 0 || (size_t)n >= sizeof text - at) return false;
      at += n;
    }
    return write(text);
  }

  const char* apply(const char* op, const char* time, const char* label, Write write) {
    AlarmList next = *this;
    int minute = parse_hhmm(time);
    int i = find(minute);
    if (!strcmp(op, "set")) {
      if (!label) label = "";
      if (minute < 0 || strpbrk(label, "\r\n")) return "invalid";
      if (i < 0) {
        if (used == kSlots) return "full";
        i = next.used++;
        next.entries[i].minute = minute;
      }
      copy_label(next.entries[i], label, strlen(label));
    } else if (!strcmp(op, "cancel")) {
      if (time && !strcmp(time, "all")) next.used = 0;
      else if (minute < 0) return "invalid";
      else if (i >= 0) next.remove_at(i);
    } else return "invalid";
    if (!next.store(write)) return "failed";
    *this = next;
    return "ok";
  }
};
