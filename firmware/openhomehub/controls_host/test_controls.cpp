// Exercise the alarm commands with a storage stand-in that can fail before the list is committed.
#include <cassert>
#include <string>
#include "alarm_list.h"
#include "hub_config.h"

namespace {

std::string stored;
int writes = 0;

bool save(const char* text) {
  assert(*text);  // Preferences reports zero bytes on failure
  writes++;
  stored = text;
  return true;
}

bool fail(const char*) { return false; }

void capacity() {
  AlarmList list;
  const char* times[] = {"00:00", "01:15", "01:30", "01:45", "12:00", "12:01", "12:02", "23:59"};
  std::string label(40, 'x');
  for (const char* time : times) assert(!strcmp(list.apply("set", time, label.c_str(), save), "ok"));
  assert(stored.size() == 8 * 47);
  int before = writes;
  assert(!strcmp(list.apply("set", "00:01", "", save), "full"));
  assert(writes == before && list.used == 8);
  assert(!strcmp(list.apply("set", "01:15", "new", save), "ok"));
  AlarmList rebooted;
  rebooted.load(stored.c_str());
  assert(rebooted.used == 8 && !strcmp(rebooted.entries[1].label, "new"));
  assert(!strcmp(rebooted.apply("cancel", "01:15", "", save), "ok"));
  assert(rebooted.used == 7 && rebooted.find(75) == -1 && rebooted.find(90) == 1);
  assert(!strcmp(rebooted.apply("set", "00:01", "", save), "ok"));
}

void rollback() {
  AlarmList list;
  assert(!strcmp(list.apply("set", "06:30", "wake", save), "ok"));
  assert(stored == "06:30|wake\n");
  assert(!strcmp(list.apply("set", "07:00", "", fail), "failed"));
  assert(!strcmp(list.apply("set", "06:30", "edit", fail), "failed"));
  assert(!strcmp(list.apply("cancel", "06:30", "", fail), "failed"));
  assert(!strcmp(list.apply("cancel", "all", "", fail), "failed"));
  assert(list.used == 1 && list.entries[0].minute == 390 && !strcmp(list.entries[0].label, "wake"));
  assert(!strcmp(list.apply("cancel", "all", "", save), "ok"));
  assert(!list.used && stored == "\n");
  list.load(stored.c_str());
  assert(!list.used);
}

void validation() {
  AlarmList list;
  list.load("bad\n06:15|old\n06:15|duplicate\n23:59|late");
  assert(list.used == 2 && !strcmp(list.entries[0].label, "old"));
  int before = writes;
  for (const char* invalid : {"12:60", "24:00", "9:00", "x1:30", "00:00!"}) {
    assert(!strcmp(list.apply("set", invalid, "", save), "invalid"));
    assert(!strcmp(list.apply("cancel", invalid, "", save), "invalid"));
  }
  assert(!strcmp(list.apply("other", "00:00", "", save), "invalid"));
  assert(!strcmp(list.apply("set", "00:00", "bad\n09:00|extra", save), "invalid"));
  assert(writes == before && list.used == 2);
  std::string label(39, 'a');
  assert(!strcmp(list.apply("set", "00:00", (label + "ä").c_str(), save), "ok"));
  assert(list.entries[2].label == label);
}

}

void hub_commands() {
  hub::Target t{};
  assert(hub::parse_target("lamp-1 254 FFFFFFEFFFFFFFFF 65534", t));
  assert(t.node == 0xFFFFFFEFFFFFFFFFULL && t.endpoint == 65534 && t.fabricIndex == 254);
  for (auto bad : {"-lamp 1 1 1", "Lamp 1 1 1", "lamp 0 1 1", "lamp 255 1 1", "lamp 1 0 1",
                   "lamp 1 FFFFFFF000000000 1", "lamp 1 12345678901234567 1", "lamp 1 1 0",
                   "lamp 1 1 65535", "lamp 1 1 1 extra", "lamp 1 -1 1", "lamp 1 1", "lamp  1 1 1"})
    assert(!hub::parse_target(bad, t));
  assert(hub::valid_name(std::string(32, 'a').c_str()) && !hub::valid_name(std::string(33, 'a').c_str()));
  hub::Targets list{};
  for (int i = 0; i < 8; ++i) {
    auto name = "lamp-" + std::to_string(i);
    assert(hub::parse_target((name + " 1 ab 1").c_str(), t));
    assert(list.add(t) && !list.add(t) && list.find(name.c_str())->node == 0xab);
  }
  assert(hub::parse_target("other 1 cd 1", t) && !list.add(t));
  uint8_t bytes[254];
  assert(hub::decode("00fF", bytes, sizeof bytes) == 2 && bytes[0] == 0 && bytes[1] == 255);
  assert(hub::decode(std::string(508, 'A').c_str(), bytes, sizeof bytes) == 254);
  for (auto bad : {"", "a", "gg", "01 2", "000000"}) assert(!hub::decode(bad, bytes, 2));
}

int main() {
  hub_commands();
  puts("Hub commands passed: target validation, allowlist, dataset decoding");
  capacity();
  rollback();
  validation();
  puts("Alarm controls passed: capacity, rollback, validation");
}
