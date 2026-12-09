// Host test of preroll.h: the microphone ring a wake-word turn starts with, and where a model's score began to rise.
#include <stdio.h>
#include <vector>
#include "preroll.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static std::vector<int16_t> drain(const PreRollRing& r) {
  std::vector<int16_t> out;
  r.read([&](const int16_t* p, size_t n) { out.insert(out.end(), p, p + n); });
  return out;
}

int main() {
  int16_t storage[8];
  PreRollRing r;
  r.attach(storage, 8);
  CHECK(r.size() == 0 && drain(r).empty());
  int16_t a[] = {1, 2, 3};
  r.write(a, 3);
  CHECK((drain(r) == std::vector<int16_t>{1, 2, 3}));
  int16_t b[] = {4, 5, 6, 7, 8, 9, 10};             // wraps: the oldest two go
  r.write(b, 7);
  CHECK(r.size() == 8);
  CHECK((drain(r) == std::vector<int16_t>{3, 4, 5, 6, 7, 8, 9, 10}));
  int16_t many[20];
  for (int i = 0; i < 20; i++) many[i] = (int16_t)(100 + i);
  r.write(many, 20);                                // more than fits at once: only the newest 8
  CHECK((drain(r) == std::vector<int16_t>{112, 113, 114, 115, 116, 117, 118, 119}));
  for (int round = 0; round < 50; round++) {        // many small writes keep the order
    int16_t x = (int16_t)round;
    r.write(&x, 1);
  }
  CHECK((drain(r) == std::vector<int16_t>{42, 43, 44, 45, 46, 47, 48, 49}));
  r.clear();
  CHECK(r.size() == 0 && drain(r).empty());

  ScoreTrail s;
  CHECK(s.rise_runs(200) == 0);
  for (int i = 0; i < 70; i++) s.push(5);           // quiet, more runs than the trail keeps
  const uint8_t rise[] = {60, 120, 99, 180, 240, 250};   // half of 200 is 100: 120, (dip 99), 180, 240, 250
  for (uint8_t x : rise) s.push(x);
  CHECK(s.rise_runs(200) == 4);
  s.push(10); s.push(20);                           // two low runs: the stretch is over
  s.push(230);
  CHECK(s.rise_runs(200) == 0);
  s.clear();
  for (int i = 0; i < 80; i++) s.push(255);         // high all along: the whole trail
  CHECK(s.rise_runs(200) == ScoreTrail::kRawRuns - 1);

  if (failures) return 1;
  printf("preroll: all checks passed\n");
  return 0;
}
