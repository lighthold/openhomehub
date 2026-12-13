// Host test of ../ota_sig.h, the check the firmware runs: an image signed by relay/scripts/ota-sign.ts
// must pass, and every change (image, board, version, signature, key) must fail; with two keys (a generic image: the
// owner's and the project's) a signature by either passes and says which, one by a third key fails; and the version
// order a release must keep. build.sh makes the keys, the image and the signatures and passes them in:
//   test_ota_sig <image.bin> <sig> <sig by another key> <board> <version> <sig in the form from before the rename>
//                <the other key, hex> <sig by a third key>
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
static int run_keys(const char* sig, const uint8_t* const* keys, int n, const char* board, const char* version, int* which) {
  ota_sig_ctx c; ota_sig_begin(&c);
  ota_sig_update(&c, img, len);
  return ota_sig_finish_keys(&c, sig, keys, n, board, version, which);
}

int main(int argc, char** argv) {
  if (argc != 9) { fprintf(stderr, "usage: %s image sig other-sig board version legacy-sig other-pub third-sig\n", argv[0]); return 2; }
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

  // Two keys, as a generic image has them: the owner's (OTA_PUBKEY) and the project's (the other key).
  uint8_t project[32];
  for (int i = 0; i < 32; i++) { unsigned v; if (sscanf(argv[7] + 2 * i, "%2x", &v) != 1) return 2; project[i] = (uint8_t)v; }
  const uint8_t* both[2] = { OTA_PUBKEY, project };
  const uint8_t* ownerOnly[2] = { OTA_PUBKEY, NULL };
  const uint8_t* projectOnly[2] = { NULL, project };
  int which = 9;
  CHECK(run_keys(sig, both, 2, board, ver, &which) == OTA_SIG_OK && which == 0, "two keys: the owner's signature passes as the owner's");
  CHECK(run_keys(other, both, 2, board, ver, &which) == OTA_SIG_OK && which == 1, "two keys: the project's signature passes as the project's");
  CHECK(run_keys(argv[8], both, 2, board, ver, &which) == OTA_SIG_BAD && which == -1, "two keys: a third key's signature is refused");
  CHECK(run_keys(other, ownerOnly, 2, board, ver, &which) == OTA_SIG_BAD, "a self-built image (no project key): the project's signature is refused");
  CHECK(run_keys(other, projectOnly, 2, board, ver, &which) == OTA_SIG_OK && which == 1, "not paired yet: the project's signature passes");
  CHECK(run_keys(other, both, 2, board, "9.9", &which) == OTA_SIG_BAD, "the project's signature for another version: refused");
  CHECK(run_keys(other, both, 2, "orb", ver, &which) == OTA_SIG_BAD, "the project's signature for another board: refused");
  // A release must be newer than the running firmware (ota.cpp): the same order as the relay's logic.ts newer().
  CHECK(ota_version_newer("0.9.1", "0.9") && ota_version_newer("0.10", "0.9") && ota_version_newer("1.0", "0.99.9"), "newer versions");
  CHECK(!ota_version_newer("0.9", "0.9") && !ota_version_newer("0.9.0", "0.9") && !ota_version_newer("1", "1.0"), "the same version is not newer");
  CHECK(!ota_version_newer("0.8.9", "0.9") && !ota_version_newer("0.9", "0.10"), "an older version is not newer");
  CHECK(!ota_version_newer("1.0x", "0.9") && !ota_version_newer("", "0.9"), "not a version: never newer");
  CHECK(ota_version_newer("0.9", "0.9-dev.96bb1ca") && ota_version_newer("0.9", "0.8"), "upgrade previews and old installers");
  CHECK(!ota_version_newer("0.9", "0.10-dev.0000000") && !ota_version_newer("0.9-dev.abcdef0", "0.8"), "never downgrade or offer a preview");
  CHECK(!ota_version_newer("1", "0.9-dev.abcdef") && !ota_version_newer("1", "0.9-dev.123456g") &&
        !ota_version_newer("1", "0.9-dev.abcdef01") && !ota_version_newer("1", "4294967296.0"), "invalid running versions are refused");
  printf("%s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
