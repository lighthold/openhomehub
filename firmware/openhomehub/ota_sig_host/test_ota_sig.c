// Host test of ../ota_sig.h, the check the firmware and the updater run: an image signed by relay/scripts/ota-sign.ts
// must pass, and every change (image, board, version, signature, key) must fail. build.sh makes the key, the image and
// the signatures and passes them in:
//   test_ota_sig <image.bin> <sig> <sig by another key> <board> <version> <sig in the form from before the rename>
#include <stdlib.h>
#include "ota_pubkey.h"
#include "../ota_sig.h"

static int fails = 0;
#define CHECK(cond, what) do { if (cond) printf("ok   %s\n", what); else { printf("FAIL %s\n", what); fails++; } } while (0)

static uint8_t* img; static size_t len;
// Feeds the image in uneven chunks, as the HTTP stream does.
static int run(const uint8_t* p, size_t n, const char* sig, const char* board, const char* version) {
  ota_sig_ctx c; ota_sig_begin(&c);
  for (size_t o = 0; o < n;) { size_t k = (o * 7 + 1000) % 4096 + 1; if (k > n - o) k = n - o; ota_sig_update(&c, p + o, k); o += k; }
  return ota_sig_finish(&c, sig, OTA_PUBKEY, board, version);
}

int main(int argc, char** argv) {
  if (argc != 7) { fprintf(stderr, "usage: %s image sig other-sig board version legacy-sig\n", argv[0]); return 2; }
  FILE* f = fopen(argv[1], "rb"); if (!f) return 2;
  fseek(f, 0, SEEK_END); len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
  img = malloc(len); if (!img || fread(img, 1, len, f) != len) return 2; fclose(f);
  const char *sig = argv[2], *other = argv[3], *board = argv[4], *ver = argv[5], *legacy = argv[6];

  CHECK(run(img, len, sig, board, ver) == OTA_SIG_OK, "a signed image passes");
  CHECK(run(img, len, legacy, board, ver) == OTA_SIG_OK, "signed in the form from before the rename: passes");
  CHECK(run(img, len, legacy, "orb", ver) == OTA_SIG_BAD, "that form for another board: refused");
  CHECK(run(img, len, NULL, board, ver) == OTA_SIG_MISSING, "no signature: refused");
  CHECK(run(img, len, "", board, ver) == OTA_SIG_MISSING, "empty signature: refused");
  CHECK(run(img, len, "abcd", board, ver) == OTA_SIG_MALFORMED, "short signature: refused");
  char bad[129]; memcpy(bad, sig, 129); bad[5] = 'x';
  CHECK(run(img, len, bad, board, ver) == OTA_SIG_MALFORMED, "non-hex signature: refused");
  memcpy(bad, sig, 129); bad[20] = bad[20] == '0' ? '1' : '0';
  CHECK(run(img, len, bad, board, ver) == OTA_SIG_BAD, "a changed signature: refused");
  CHECK(run(img, len, other, board, ver) == OTA_SIG_BAD, "signed with another key: refused");
  CHECK(run(img, len, sig, "orb", ver) == OTA_SIG_BAD, "another board: refused");
  CHECK(run(img, len, sig, board, "9.9") == OTA_SIG_BAD, "another version: refused");
  CHECK(run(img, len, sig, board, "0.9\nboard=x") == OTA_SIG_BAD, "a version with a line break: refused");
  CHECK(run(img, len - 1, sig, board, ver) == OTA_SIG_BAD, "a shortened image: refused");
  for (size_t at = 0; at < len; at += len / 7 + 1) {
    img[at] ^= 0x01;
    int r = run(img, len, sig, board, ver);
    img[at] ^= 0x01;
    char what[64]; snprintf(what, sizeof what, "one bit flipped at byte %zu: refused", at);
    CHECK(r == OTA_SIG_BAD, what);
  }
  img[len - 1] ^= 0x80;
  CHECK(run(img, len, sig, board, ver) == OTA_SIG_BAD, "the last byte changed: refused");
  img[len - 1] ^= 0x80;
  CHECK(run(img, len, sig, board, ver) == OTA_SIG_OK, "the restored image passes again");
  printf("%s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
