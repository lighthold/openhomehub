// Host test of ../pair_proto.h: the tags and the identity signature the relay makes (vectors.ts, from
// relay/src/pairing.ts) pass, and changed ones do not; codes, the setup page's relay address and the guard.
//   ./build.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pair_proto.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static char vals[16][2][200];
static int nvals = 0;
static const char* v(const char* k) {
  for (int i = 0; i < nvals; i++) if (!strcmp(vals[i][0], k)) return vals[i][1];
  printf("missing vector %s\n", k);
  exit(2);
}

static uint32_t seq[4], seqAt = 0;
static uint32_t fake_random(void) { return seq[seqAt++ % 4]; }

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  FILE* f = fopen(argv[1], "r");
  char line[400];
  while (f && fgets(line, sizeof line, f) && nvals < 16) {
    char* eq = strchr(line, '=');
    if (!eq) continue;
    *eq = 0;
    line[strcspn(eq + 1, "\n") + (eq + 1 - line)] = 0;
    snprintf(vals[nvals][0], 200, "%s", line);
    snprintf(vals[nvals][1], 200, "%s", eq + 1);
    nvals++;
  }
  if (f) fclose(f);

  const char *dn = v("dn"), *rn = v("rn"), *at = v("at"), *code = v("code");
  char m[512];
  // The relay's tag: right code and address pass; another code, another address or a changed tag do not.
  CHECK(pair_message(m, sizeof m, "relay", dn, rn, at, NULL) > 0);
  CHECK(pair_tag_ok(code, m, v("relay_tag")));
  CHECK(!pair_tag_ok("042918", m, v("relay_tag")));
  char changed[65];
  snprintf(changed, sizeof changed, "%s", v("relay_tag"));
  changed[0] = changed[0] == '0' ? '1' : '0';
  CHECK(!pair_tag_ok(code, m, changed));
  CHECK(!pair_tag_ok(code, m, "short"));
  char other[512];
  pair_message(other, sizeof other, "relay", dn, rn, "198.51.100.7:8787", NULL);   // a forwarder's address
  CHECK(!pair_tag_ok(code, other, v("relay_tag")));
  // The device's proof is what the relay expects.
  char tag[65];
  pair_message(m, sizeof m, "device", dn, rn, at, NULL);
  pair_tag(code, m, tag);
  CHECK(!strcmp(tag, v("device_tag")));
  // The keys message.
  const char* extra[] = { "token", v("token"), "id", v("id"), "ota", v("ota"), NULL };
  CHECK(pair_message(m, sizeof m, "keys", dn, rn, at, extra) > 0);
  CHECK(pair_tag_ok(code, m, v("keys_tag")));
  const char* tampered[] = { "token", "another-token-0123456789", "id", v("id"), "ota", v("ota"), NULL };
  pair_message(m, sizeof m, "keys", dn, rn, at, tampered);
  CHECK(!pair_tag_ok(code, m, v("keys_tag")));
  CHECK(pair_message(m, 40, "keys", dn, rn, at, extra) == 0);                // too small: refused, not cut

  // The identity check with the pinned key.
  uint8_t pub[32];
  CHECK(pair_unhex(v("id"), pub, 32));
  CHECK(pair_id_ok(pub, v("nonce"), at, v("id_sig")));
  CHECK(!pair_id_ok(pub, v("nonce"), "198.51.100.7:8787", v("id_sig")));
  CHECK(!pair_id_ok(pub, "00000000000000000000000000000000", at, v("id_sig")));
  uint8_t otherPub[32];
  memcpy(otherPub, pub, 32);
  otherPub[5] ^= 1;
  CHECK(!pair_id_ok(otherPub, v("nonce"), at, v("id_sig")));
  char fp[17];
  pair_fingerprint(pub, fp);
  CHECK(!strcmp(fp, v("fp")));

  // Codes: six digits, the biased top of the range skipped.
  char c[7];
  seq[0] = 4294000000u; seq[1] = 4294967295u; seq[2] = 42; seq[3] = 1;
  seqAt = 0;
  pair_code(c, fake_random);
  CHECK(!strcmp(c, "000042"));
  seq[0] = 999999; seqAt = 0;
  pair_code(c, fake_random);
  CHECK(!strcmp(c, "999999"));

  // The relay address from the setup page.
  char url[140];
  CHECK(pair_relay_url("192.0.2.10", url, sizeof url) && !strcmp(url, "ws://192.0.2.10:8787/ws"));
  CHECK(pair_relay_url(" 192.0.2.10:9000 ", url, sizeof url) && !strcmp(url, "ws://192.0.2.10:9000/ws"));
  CHECK(pair_relay_url("ws://192.0.2.10:8787/ws", url, sizeof url) && !strcmp(url, "ws://192.0.2.10:8787/ws"));
  CHECK(pair_relay_url("ws://relay-mac.example:8787/", url, sizeof url) && !strcmp(url, "ws://relay-mac.example:8787/ws"));
  CHECK(!pair_relay_url("wss://192.0.2.10/ws", url, sizeof url));
  CHECK(!pair_relay_url("http://192.0.2.10", url, sizeof url));
  CHECK(!pair_relay_url("192.0.2.10:0", url, sizeof url));
  CHECK(!pair_relay_url("192.0.2.10:99999", url, sizeof url));
  CHECK(!pair_relay_url("192.0.2.10:", url, sizeof url));
  CHECK(!pair_relay_url("ws://192.0.2.10:8787/other", url, sizeof url));
  CHECK(!pair_relay_url("<script>", url, sizeof url));
  CHECK(!pair_relay_url("", url, sizeof url));
  char host[64], path[32];
  uint16_t port = 0;
  CHECK(pair_split_url("ws://192.0.2.10:8787/ws", host, sizeof host, &port, path, sizeof path));
  CHECK(!strcmp(host, "192.0.2.10") && port == 8787 && !strcmp(path, "/ws"));
  CHECK(!pair_split_url("wss://192.0.2.10/ws", host, sizeof host, &port, path, sizeof path));

  // The guard: three wrong tags, then a wait that doubles, up to 64 times a minute.
  pair_guard g = {0, 0, 0};
  CHECK(pair_guard_failed(&g, 1000) == 0 && pair_guard_failed(&g, 1000) == 0);
  CHECK(pair_guard_failed(&g, 1000) == PAIR_FAIL_WAIT_MS);
  CHECK(pair_guard_waiting(&g, 1000 + PAIR_FAIL_WAIT_MS - 1));
  CHECK(!pair_guard_waiting(&g, 1000 + PAIR_FAIL_WAIT_MS));
  pair_guard_failed(&g, 0); pair_guard_failed(&g, 0);
  CHECK(pair_guard_failed(&g, 0) == 2 * PAIR_FAIL_WAIT_MS);
  for (int i = 0; i < 30; i++) pair_guard_failed(&g, 0);
  pair_guard_failed(&g, 0); pair_guard_failed(&g, 0);
  CHECK(pair_guard_failed(&g, 0) == 64u * PAIR_FAIL_WAIT_MS);
  g.waitUntil = 0xFFFFFF00u;                                                 // across the millis() wrap
  CHECK(pair_guard_waiting(&g, 0xFFFFFE00u));
  CHECK(!pair_guard_waiting(&g, 0x00000100u));

  if (failures) { printf("%d failed\n", failures); return 1; }
  printf("pair_proto: all checks passed\n");
  return 0;
}
