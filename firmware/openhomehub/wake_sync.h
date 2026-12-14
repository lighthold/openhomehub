// A replacement uses a spare slot until the alternate directory is durable, so a failed update leaves the last detector live.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wake {
constexpr int kEntries = 16;
constexpr size_t kSector = 0x1000;

struct __attribute__((packed)) Entry {
  uint8_t used, cutoff, window, reserved;
  uint32_t size, arena;
  char id[17]; char bot[49]; char unused[42];
  uint8_t sha[32];
  uint8_t pad[8];
};
static_assert(sizeof(Entry) == 160, "entry layout is shared with relay/src/wakeword.ts");
struct __attribute__((packed)) Dir {
  uint32_t magic, version, seq, slotSize, count, crc;
  Entry e[kEntries];
};
static_assert(sizeof(Dir) <= kSector, "the directory fits one sector");

// The relay lists the predecessor first for firmware that would otherwise delete it before a download.
template<class Request>
void target(std::vector<Request>& requests, const Request& incoming) {
  for (auto& r : requests) {
    if (r.bot == incoming.bot) { r = incoming; return; }
  }
  requests.push_back(incoming);
}

template<class Request, class Stage, class Write, class Remove, class Fail>
void sync(Dir& live, Dir& next, bool* loaded, int slots, const std::vector<Request>& wants,
          Stage stage, Write write, Remove remove, Fail fail) {
  auto publish = [&]() {
    if (!write(next)) return false;
    for (int s = 0; s < slots; ++s) {
      if (loaded[s] && !next.e[s].used) remove(s);
      loaded[s] = next.e[s].used;
    }
    live = next;
    return true;
  };

  bool keep[kEntries] = {};
  for (const auto& w : wants) {
    int selected = -1;
    for (int s = 0; s < slots; ++s) {
      if (!loaded[s] || w.bot != live.e[s].bot) continue;
      if (selected < 0) selected = s;
      if (w.id == live.e[s].id) { selected = s; break; }
    }
    if (selected >= 0) keep[selected] = true;
  }
  next = live;
  bool changed = false;
  for (int s = 0; s < slots; ++s) {
    if (next.e[s].used && !keep[s]) { next.e[s] = {}; changed = true; }
  }
  if (changed && !publish()) {
    for (int s = 0; s < slots; ++s)
      if (live.e[s].used && !next.e[s].used) fail(live.e[s].id, "flash");
    return;
  }

  for (const auto& w : wants) {
    int old = -1, spare = -1;
    for (int s = 0; s < slots; ++s) {
      if (live.e[s].used && w.bot == live.e[s].bot) old = s;
      if (!live.e[s].used && spare < 0) spare = s;
    }
    if (old >= 0 && w.id == live.e[old].id) continue;
    if (spare < 0) { fail(w.id.c_str(), "no_slot"); continue; }
    next = live;
    if (const char* error = stage(w, spare, next.e[spare])) {
      fail(w.id.c_str(), error);
      continue;
    }
    if (old >= 0) next.e[old] = {};
    if (!publish()) {
      remove(spare);
      fail(w.id.c_str(), "flash");
    }
  }
}
}
