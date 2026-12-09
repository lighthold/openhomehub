#pragma once
// The relay's extra screens as the device keeps them: up to MAX pages of a fixed shape (a title, up to ITEMS items, up
// to BUTTONS button labels), replaced or removed by id. The relay defines them (relay/src/screens.ts) and the device
// only draws them (ui_screens.cpp); nothing here runs anything. A button press goes back as its page id and index, and the
// relay turns it into a question to the agent.
// Plain C++ with no Arduino or LVGL calls, so screens_host/ tests it on the Mac: the limits hold whatever arrives (a
// newer relay with longer texts, broken UTF-8, more items than fit), texts are cut at a character boundary, and a full
// store refuses a new id instead of dropping one it shows.
//
// Limits are characters, as the relay counts them; a buffer holds three bytes per character, enough for everything the
// fonts draw (Latin-1 takes two, the dashes, quotes, ellipsis and euro sign three).
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace screens {

// The relay's LIMITS (relay/src/screens.ts), in characters.
constexpr int kIdChars = 32, kTitleChars = 24, kLabelChars = 24, kTextChars = 48;
constexpr int kValueChars = 10, kUnitChars = 6, kButtonChars = 16;
constexpr size_t bytes_for(int chars) { return (size_t)chars * 3 + 1; }

enum Kind : uint8_t { KIND_NONE, KIND_VALUE, KIND_TEXT, KIND_ROW, KIND_BAR };
enum Dot : uint8_t { DOT_NONE, DOT_ON, DOT_WARN, DOT_OFF };

// One item. value: text is the label, value and unit. text: text. row: dot, text and value. bar: text is the label,
// percent and value.
struct Item {
  Kind kind;
  Dot dot;
  uint8_t percent;
  char text[bytes_for(kTextChars)];
  char value[bytes_for(kValueChars)];
  char unit[bytes_for(kUnitChars)];
};

// Copies at most maxChars characters of UTF-8 into out (always terminated, never more than cap bytes). Control
// characters and malformed sequences are dropped, so a broken message can neither split a character nor reach the font.
// Returns the bytes written.
inline size_t copy_text(char* out, size_t cap, const char* in, int maxChars) {
  if (!out || !cap) return 0;
  size_t n = 0;
  int chars = 0;
  const unsigned char* s = (const unsigned char*)(in ? in : "");
  while (*s && chars < maxChars) {
    unsigned char c = *s;
    size_t len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    bool ok = len > 0 && !(len == 2 && c < 0xC2);         // no overlong two-byte forms
    for (size_t i = 1; ok && i < len; i++) ok = (s[i] & 0xC0) == 0x80;
    if (!ok) { s++; continue; }                            // a stray byte: skip it and resync on the next one
    if (len == 1 && (c < 0x20 || c == 0x7F)) { s++; continue; }
    if (len == 2 && c == 0xC2 && s[1] < 0xA0) { s += 2; continue; }   // C1 controls
    if (n + len > cap - 1) break;
    memcpy(out + n, s, len);
    n += len;
    s += len;
    chars++;
  }
  out[n] = 0;
  return n;
}

inline Kind kind_of(const char* t) {
  if (!t) return KIND_NONE;
  if (!strcmp(t, "value")) return KIND_VALUE;
  if (!strcmp(t, "text")) return KIND_TEXT;
  if (!strcmp(t, "row")) return KIND_ROW;
  if (!strcmp(t, "bar")) return KIND_BAR;
  return KIND_NONE;                                        // a newer relay's item: left out
}

inline Dot dot_of(const char* d) {
  if (!d) return DOT_NONE;
  if (!strcmp(d, "on")) return DOT_ON;
  if (!strcmp(d, "warn")) return DOT_WARN;
  if (!strcmp(d, "off")) return DOT_OFF;
  return DOT_NONE;
}

// 1 to 32 characters a-z, 0-9, '_' and '-', starting with a letter or digit (the relay's rule).
inline bool valid_id(const char* id) {
  if (!id || !*id) return false;
  size_t n = 0;
  for (const char* p = id; *p; p++, n++) {
    char c = *p;
    bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (n == 0 ? !alnum : !(alnum || c == '_' || c == '-')) return false;
  }
  return n <= (size_t)kIdChars;
}

// Fills an item from a message's fields (any may be null); percent is clamped to 0..100.
inline bool set_item(Item& it, Kind kind, const char* text, const char* value, const char* unit, const char* dot, long percent) {
  if (kind == KIND_NONE) return false;
  memset(&it, 0, sizeof it);
  it.kind = kind;
  copy_text(it.text, sizeof it.text, text, kind == KIND_VALUE || kind == KIND_BAR ? kLabelChars : kTextChars);
  copy_text(it.value, sizeof it.value, value, kValueChars);
  if (kind == KIND_VALUE) copy_text(it.unit, sizeof it.unit, unit, kUnitChars);
  if (kind == KIND_ROW) it.dot = dot_of(dot);
  if (kind == KIND_BAR) it.percent = (uint8_t)(percent < 0 ? 0 : percent > 100 ? 100 : percent);
  return true;
}

// All-zero is an empty store, so it can live in zeroed memory (PSRAM on the boards).
template <int MAX, int ITEMS, int BUTTONS>
struct Store {
  struct Page {
    char id[kIdChars + 1];
    char title[bytes_for(kTitleChars)];
    uint8_t items, buttons;
    Item item[ITEMS];
    char button[BUTTONS > 0 ? BUTTONS : 1][bytes_for(kButtonChars)];
  };
  Page page[MAX];
  int count;
  uint32_t version;                                        // counts every change, so the screen knows to redraw

  int find(const char* id) const {
    for (int i = 0; i < count; i++)
      if (!strcmp(page[i].id, id)) return i;
    return -1;
  }
  // The page for `id`, emptied: the one with that id (replaced where it is) or a new one at the end. nullptr for a bad
  // id or a new id when the store is full.
  Page* begin(const char* id, const char* title) {
    if (!valid_id(id)) return nullptr;
    int i = find(id);
    if (i < 0) {
      if (count >= MAX) return nullptr;
      i = count++;
    }
    Page& p = page[i];
    memset(&p, 0, sizeof p);
    strncpy(p.id, id, kIdChars);
    copy_text(p.title, sizeof p.title, title, kTitleChars);
    version++;
    return &p;
  }
  // The next item slot of a page, or nullptr once it holds ITEMS (the rest of a longer message is left out).
  static Item* next_item(Page* p) { return p && p->items < ITEMS ? &p->item[p->items] : nullptr; }
  static bool add_item(Page* p, Kind kind, const char* text, const char* value, const char* unit, const char* dot, long percent) {
    Item* it = next_item(p);
    if (!it || !set_item(*it, kind, text, value, unit, dot, percent)) return false;
    p->items++;
    return true;
  }
  static bool add_button(Page* p, const char* label) {
    if (!p || p->buttons >= BUTTONS || !label || !*label) return false;
    copy_text(p->button[p->buttons++], sizeof p->button[0], label, kButtonChars);
    return true;
  }
  bool remove(const char* id) {
    int i = find(id);
    if (i < 0) return false;
    for (int k = i; k < count - 1; k++) memcpy(&page[k], &page[k + 1], sizeof(Page));
    count--;
    memset(&page[count], 0, sizeof(Page));
    version++;
    return true;
  }
  void clear() {
    if (!count) return;
    memset(page, 0, sizeof page);
    count = 0;
    version++;
  }
};

}  // namespace screens
