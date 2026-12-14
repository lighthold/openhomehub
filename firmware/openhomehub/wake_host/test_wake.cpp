// The fake engine and flash are independent, so each failure can be checked both live and after reboot.
#include "wake_sync.h"
#include "device_bench.h"
#include <cassert>
#include <cstdio>
#include <string>

struct Request { std::string bot, id; };
struct Store {
  wake::Dir live{}, disk{};
  bool loaded[3]{}, engine[3]{};
  std::string flash[3], error;
  int writes = 0, stages = 0;
  bool writable = true;

  void sync(std::vector<Request> list, const char* fault = nullptr) {
    std::vector<Request> wants;
    for (const auto& r : list) wake::target(wants, r);
    error.clear();
    wake::Dir next;
    wake::sync(live, next, loaded, 3, wants, [&](const Request& r, int s, wake::Entry& e) -> const char* {
      assert(!engine[s] && !disk.e[s].used);
      ++stages;
      flash[s] = r.id;
      if (fault) return fault;
      engine[s] = true;
      e.used = 1;
      strcpy(e.id, r.id.c_str());
      strcpy(e.bot, r.bot.c_str());
      return nullptr;
    }, [&](const wake::Dir& candidate) {
      ++writes;
      if (!writable) return false;
      disk = candidate;
      return true;
    }, [&](int s) {
      assert(engine[s]);
      engine[s] = false;
    }, [&](const char*, const char* why) { error = why; });
    for (int s = 0; s < 3; ++s) {
      assert(engine[s] == loaded[s]);
      assert(bool(live.e[s].used) == loaded[s]);
      if (loaded[s]) assert(flash[s] == live.e[s].id);
    }
    assert(!memcmp(&live, &disk, sizeof live));
  }

  void reboot() {
    live = disk;
    for (int s = 0; s < 3; ++s)
      engine[s] = loaded[s] = disk.e[s].used && flash[s] == disk.e[s].id;
  }
};

int main() {
  Request old{"a", "1"}, current{"a", "3"}, other{"b", "4"}, third{"c", "5"};
  Store base;
  base.sync({old});
  for (const char* reason : {"http", "bad_sha", "bad_sig", "flash", "bad_model", "no_memory"}) {
    Store s = base;
    s.sync({current}, reason);
    assert(s.error == reason && s.writes == 1 && s.engine[0]);
    s.reboot();
    assert(s.engine[0] && s.flash[0] == old.id);
  }
  Store s = base;
  s.writable = false;
  s.sync({old, current});
  assert(s.error == "flash" && s.engine[0] && !s.engine[1]);
  s.reboot();
  assert(s.engine[0] && !s.engine[1]);
  s.sync({});
  assert(s.error == "flash" && s.engine[0]);
  s.writable = true;
  s.sync({old, current});
  assert(!s.engine[0] && s.engine[1] && s.flash[1] == current.id);
  s.reboot();
  int writes = s.writes, stages = s.stages;
  s.sync({old, current});
  assert(s.writes == writes && s.stages == stages && s.engine[1]);
  s.sync({});
  s.reboot();
  assert(!s.engine[1]);

  s = base;
  s.flash[0].clear();
  s.reboot();
  assert(!s.engine[0]);
  s.sync({old});
  assert(s.engine[0] && s.stages == 2);
  s.sync({old, other, third});
  s.sync({current, other, third});
  assert(s.error == "no_slot" && s.engine[0] && s.flash[0] == old.id);
  s.sync({current, third}, "bad_sig");
  assert(s.error == "bad_sig" && s.engine[0] && !s.engine[1] && s.engine[2]);
  s.sync({current, third});
  s.disk.e[0] = base.disk.e[0];
  s.flash[0] = old.id;
  s.reboot();
  s.sync({current, third});
  assert(!s.engine[0] && s.engine[1] && s.engine[2]);

  BenchCounters c;
  c.state("thinking", 10);
  c.audio(15);
  c.state("idle", 20);
  c.state("speaking", 21);
  c.audio(25);
  assert(!c.turns);
  c.state("thinking", UINT32_MAX - 4);
  c.state("speaking", 8);
  c.audio(10);
  c.audio(99);
  assert(c.turns == 1 && c.firstAudioMax == 15);
  c.state("thinking", 100);
  c.state("speaking", 101);
  c.audio(102);
  assert(c.turns == 2 && c.firstAudioMax == 15);
  c.state("thinking", 110);
  c = {};
  c.state("speaking", 111);
  c.audio(115);
  assert(!c.turns && !c.firstAudioMax);
  puts("wake model transactions and benchmark timing passed");
}
