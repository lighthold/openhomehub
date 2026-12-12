// Test the shared ES8311/TAS2780 output frames and ES7210 reference path independently of the AEC algorithm.
#include <stdio.h>
#include "echo_reference.h"

static int checks = 0, failures = 0;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void frames() {
  int16_t tx[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  echo::put_frame<4>(tx, -183);
  echo::put_frame<4>(tx + 4, 32767);
  CHECK(tx[0] == -183 && tx[2] == -183 && tx[4] == 32767 && tx[6] == 32767);
  CHECK(tx[1] == 0 && tx[3] == 0 && tx[5] == 0 && tx[7] == 0);
  echo::put_frame<2>(tx, -32768);
  echo::put_frame<2>(tx + 2, 93);
  CHECK(tx[0] == -32768 && tx[1] == -32768 && tx[2] == 93 && tx[3] == 93 && tx[4] == 32767);

  const int16_t rx[] = {101, -11, 32767, 1, -32768, 7, 30000, 0, 5, -32768, 3, 0};
  int16_t pair[6] = {};
  CHECK(echo::extract(rx, 2, pair) == 11);
  CHECK(pair[0] == 101 && pair[1] == -11 && pair[2] == -32768 && pair[3] == 7);
  CHECK(echo::extract(rx + 8, 1, pair) == 32768);
  CHECK(pair[0] == 5 && pair[1] == -32768);
}

static void reference_gate() {
  using echo::Path;
  CHECK(echo::available(true, true, false, false, false));
  CHECK(echo::available(true, true, true, false, false));
  CHECK(!echo::available(true, false, true, false, false));
  CHECK(!echo::available(false, true, false, false, false));
  CHECK(!echo::available(true, true, true, true, false));
  CHECK(!echo::available(true, true, true, false, true));

  echo::PlaybackReference reference;
  CHECK(reference.update(0, true, false, 100, false) == Path::Quiet);
  CHECK(reference.update(10, true, true, 0, false) == Path::Missing);
  CHECK(reference.update(20, true, true, 7, false) == Path::Missing);
  CHECK(reference.update(30, true, true, 8, false) == Path::Cancel);
  CHECK(reference.update(529, true, false, 0, false) == Path::Cancel);
  CHECK(reference.update(530, true, false, 0, false) == Path::Quiet);
  CHECK(reference.update(540, true, true, 100, false) == Path::Cancel);
  CHECK(reference.update(1040, true, true, 0, false) == Path::Missing);
  CHECK(reference.update(1050, true, true, 100, false) == Path::Cancel);
  CHECK(reference.update(1060, true, true, 100, true) == Path::Clipped);
  CHECK(reference.update(1070, true, true, 0, false) == Path::Missing);
  CHECK(reference.update(1080, true, true, 100, false) == Path::Cancel);
  CHECK(reference.update(1090, false, true, 100, false) == Path::Quiet);
  CHECK(reference.update(1100, true, false, 0, false) == Path::Quiet);
  CHECK(reference.update(UINT32_MAX - 100, true, true, 16, false) == Path::Cancel);
  CHECK(reference.update(398, true, false, 0, false) == Path::Cancel);
  CHECK(reference.update(399, true, false, 0, false) == Path::Quiet);
}

int main() {
  frames();
  reference_gate();
  printf("echo reference: %d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
