// Host test of screens.h: what the device keeps of the relay's screens. Texts are cut at a character boundary and never
// overflow their buffer, broken UTF-8 and control characters are dropped, unknown item kinds are left out, and a full
// store refuses a new id but still replaces one it has.
#include <stdio.h>
#include <string.h>
#include <string>
#include "screens.h"

using namespace screens;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static std::string cut(const char* in, int chars, size_t cap = 64) {
  char out[256];
  memset(out, 'x', sizeof out);
  size_t n = copy_text(out, cap, in, chars);
  if (strlen(out) != n || n >= cap) return "<overflow>";
  return out;
}

int main() {
  // copy_text
  CHECK(cut("Hallo", 10) == "Hallo");
  CHECK(cut("Hallo Welt", 5) == "Hallo");
  CHECK(cut("Grüße", 3) == "Grü");                      // three characters, four bytes
  CHECK(cut("€€€€", 2) == "€€");
  CHECK(cut("a\nb\tc\x7f" "d", 10) == "abcd");           // control characters go
  CHECK(cut("a\xc2\x85" "b", 10) == "ab");               // so does a C1 control (NEL)
  CHECK(cut("a\xff\xfe" "b", 10) == "ab");               // stray bytes go, the rest stays
  CHECK(cut("a\xc3", 10) == "a");                        // a sequence cut off by the end of the string
  CHECK(cut("a\xc0\xaf" "b", 10) == "ab");               // an overlong '/'
  CHECK(cut("ab\xe2\x82", 10) == "ab");                  // half a euro sign
  CHECK(cut(nullptr, 10) == "");
  CHECK(cut("ääää", 10, 6) == "ää");                     // a full buffer stops before a character, not inside it
  CHECK(cut("abcdef", 10, 4) == "abc");
  {
    char one[1] = {'x'};
    CHECK(copy_text(one, 1, "abc", 10) == 0 && one[0] == 0);
  }
  // a text at the relay's limit fits its buffer, even when every character takes three bytes
  {
    std::string longest;
    for (int i = 0; i < kTextChars; i++) longest += "…";
    Item it;
    CHECK(set_item(it, KIND_TEXT, longest.c_str(), nullptr, nullptr, nullptr, 0));
    CHECK(std::string(it.text) == longest);
    std::string more = longest + "x";
    set_item(it, KIND_TEXT, more.c_str(), nullptr, nullptr, nullptr, 0);
    CHECK(std::string(it.text) == longest);
  }

  // kinds, dots, ids
  CHECK(kind_of("value") == KIND_VALUE && kind_of("text") == KIND_TEXT && kind_of("row") == KIND_ROW && kind_of("bar") == KIND_BAR);
  CHECK(kind_of("chart") == KIND_NONE && kind_of(nullptr) == KIND_NONE);
  CHECK(dot_of("on") == DOT_ON && dot_of("warn") == DOT_WARN && dot_of("off") == DOT_OFF && dot_of("red") == DOT_NONE);
  CHECK(valid_id("pv") && valid_id("agents") && valid_id("a_b-1") && valid_id("0"));
  CHECK(!valid_id("") && !valid_id(nullptr) && !valid_id("-a") && !valid_id("A") && !valid_id("a b") && !valid_id("ä"));
  CHECK(valid_id("abcdefghijklmnopqrstuvwxyz012345") && !valid_id("abcdefghijklmnopqrstuvwxyz0123456"));

  // items
  Item it;
  CHECK(set_item(it, KIND_BAR, "Akku", "80 %", "ignored", "on", 250));
  CHECK(it.percent == 100 && it.dot == DOT_NONE && it.unit[0] == 0 && !strcmp(it.value, "80 %"));
  CHECK(set_item(it, KIND_BAR, "Akku", nullptr, nullptr, nullptr, -5) && it.percent == 0 && it.value[0] == 0);
  CHECK(set_item(it, KIND_ROW, "build", "4m", nullptr, "warn", 0) && it.dot == DOT_WARN);
  CHECK(set_item(it, KIND_VALUE, "PV", "3,2", "kW", nullptr, 0) && !strcmp(it.unit, "kW"));
  CHECK(!set_item(it, KIND_NONE, "x", nullptr, nullptr, nullptr, 0));

  // the store
  static Store<2, 3, 1> s;                               // zeroed: empty
  CHECK(s.count == 0 && s.find("pv") < 0);
  auto* p = s.begin("pv", "Solar");
  CHECK(p && s.count == 1 && !strcmp(p->title, "Solar"));
  CHECK(s.add_item(p, KIND_VALUE, "Jetzt", "3,2", "kW", nullptr, 0));
  CHECK(!s.add_item(p, KIND_NONE, "?", nullptr, nullptr, nullptr, 0) && p->items == 1);   // unknown kind: left out
  CHECK(s.add_item(p, KIND_TEXT, "a", nullptr, nullptr, nullptr, 0));
  CHECK(s.add_item(p, KIND_TEXT, "b", nullptr, nullptr, nullptr, 0));
  CHECK(!s.add_item(p, KIND_TEXT, "c", nullptr, nullptr, nullptr, 0) && p->items == 3);   // more than fit
  CHECK(s.add_button(p, "Details") && !s.add_button(p, "Noch einer") && p->buttons == 1);
  CHECK(!s.add_button(p, "") && p->buttons == 1);
  uint32_t v = s.version;
  CHECK(s.begin("Bad id", "x") == nullptr && s.count == 1 && s.version == v);
  auto* q = s.begin("heat", "Heizung");
  CHECK(q && s.count == 2);
  CHECK(s.begin("third", "x") == nullptr && s.count == 2);           // full: a new id is refused
  p = s.begin("pv", "Solar 2");                                      // ...but an existing one is replaced in place
  CHECK(p == &s.page[0] && p->items == 0 && p->buttons == 0 && !strcmp(p->title, "Solar 2") && s.count == 2);
  CHECK(s.version > v);
  CHECK(s.remove("pv") && s.count == 1 && !strcmp(s.page[0].id, "heat") && s.page[1].id[0] == 0);
  CHECK(!s.remove("pv"));
  s.clear();
  CHECK(s.count == 0 && s.page[0].id[0] == 0);
  CHECK(!s.add_item(nullptr, KIND_TEXT, "x", nullptr, nullptr, nullptr, 0));

  if (failures) { printf("%d failed\n", failures); return 1; }
  printf("screens: all passed\n");
  return 0;
}
