// Host test of ../cpace.h and ../pair_proto.h: CPace against the test vectors of draft-irtf-cfrg-cpace-21 (B.3,
// ristretto255 with SHA-512); a pairing run against the relay's own code (vectors.ts, from relay/src/pairing.ts):
// the same share and tag byte for byte, keys that pass, and a wrong code, another address or identity, a changed
// token and a relay that guessed fail; the identity signature; codes, the setup page's relay address and the guard.
//   ./build.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pair_proto.h"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static char vals[32][2][300];
static int nvals = 0;
static const char* v(const char* k) {
  for (int i = 0; i < nvals; i++) if (!strcmp(vals[i][0], k)) return vals[i][1];
  printf("missing vector %s\n", k);
  exit(2);
}

static int hex_is(const uint8_t* b, size_t n, const char* want) {
  char h[200];
  pair_hex(b, n, h);
  return !strcmp(h, want);
}

static uint32_t seq[4], seqAt = 0;
static uint32_t fake_random(void) { return seq[seqAt++ % 4]; }

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  FILE* f = fopen(argv[1], "r");
  char line[600];
  while (f && fgets(line, sizeof line, f) && nvals < 32) {
    char* eq = strchr(line, '=');
    if (!eq) continue;
    *eq = 0;
    line[strcspn(eq + 1, "\n") + (eq + 1 - line)] = 0;
    snprintf(vals[nvals][0], sizeof vals[nvals][0], "%.299s", line);   // the precision bounds it for gcc's -Wformat-truncation
    snprintf(vals[nvals][1], sizeof vals[nvals][1], "%.299s", eq + 1);
    nvals++;
  }
  if (f) fclose(f);

  // CPace itself: the draft's vectors.
  {
    uint8_t ci[24], sid[16], ya[32], yb[32], g[32], Ya[32], Yb[32], Ka[32], Kb[32], isk[64], want[64];
    pair_unhex("0b415f696e69746961746f720b425f726573706f6e646572", ci, 24);
    pair_unhex("7e4b4791d6a8ef019b936c79fb7f2c57", sid, 16);
    pair_unhex("da3d23700a9e5699258aef94dc060dfda5ebb61f02a5ea77fad53f4ff0976d08", ya, 32);
    pair_unhex("d2316b454718c35362d83d69df6320f38578ed5984651435e2949762d900b80d", yb, 32);
    cpace_generator("Password", 8, ci, 24, sid, 16, g);
    CHECK(hex_is(g, 32, "222b6b195fe84b1652badb6f6a3ae3d24341e7306967f0b8115b40d5698c7e56"));
    CHECK(cpace_share(ya, g, Ya) && hex_is(Ya, 32, "d6bac480f2c386c394efc7c47adb9925dcd2630b64f240c50f8d0eec482b9157"));
    CHECK(cpace_share(yb, g, Yb) && hex_is(Yb, 32, "3ea7e0b19560d7c0b0f5734f63b955286dfa8232b5ebe63324e2d9e7433f7258"));
    CHECK(cpace_k(ya, Yb, Ka) && cpace_k(yb, Ya, Kb) && !memcmp(Ka, Kb, 32));
    CHECK(hex_is(Ka, 32, "80b69a8a76457ab6a4d7f887a4bf6b55a2f80ac19c333f917a05fc9887c8b40f"));
    cpace_isk(sid, 16, Ka, Ya, "ADa", Yb, "ADb", isk);
    pair_unhex("b69effbf61b51d56401c0f65601abe428de8206feaaf0e32198896dcae7b35cd2b38950a39dfd5d4a79164614c2984f7daa460b588c1e80c3fa2068af7900447", want, 64);
    CHECK(!memcmp(isk, want, 64));
    uint8_t zero[32] = {0}, junk[32];
    memset(junk, 0xff, 32);
    CHECK(!cpace_k(ya, zero, Ka));                                           // the identity: abort
    CHECK(!cpace_k(ya, junk, Ka));                                           // not a canonical encoding
    uint8_t l[5];
    CHECK(cpace_leb128(127, l) == 1 && l[0] == 0x7f);
    CHECK(cpace_leb128(128, l) == 2 && l[0] == 0x80 && l[1] == 0x01);
  }

  // A pairing run against the relay's code.
  const char *dn = v("dn"), *rn = v("rn"), *at = v("at"), *code = v("code"), *hw = v("hw");
  uint8_t id[32], y[32];
  CHECK(pair_unhex(v("id"), id, 32));
  pair_run r;
  CHECK(pair_context(&r, dn, rn, hw, at, id));
  char ciHex[257];
  pair_hex(r.ci, r.ciLen, ciHex);
  CHECK(!strcmp(ciHex, v("ci")));
  char Yb[65], tag[129];
  pair_unhex(v("yb"), y, 32);
  CHECK(pair_answer(&r, code, v("Ya"), y, Yb, tag));
  CHECK(!strcmp(Yb, v("Yb")));                                               // the same share as the relay's code makes
  CHECK(!strcmp(tag, v("device_tag")));                                      // and the tag the relay checks
  CHECK(pair_keys_ok(&r, v("token"), v("ota"), v("keys_tag")));
  CHECK(!pair_keys_ok(&r, "another-token-0123456789", v("ota"), v("keys_tag")));
  CHECK(!pair_keys_ok(&r, v("token"), "cd", v("keys_tag")));
  char changed[129];
  snprintf(changed, sizeof changed, "%s", v("keys_tag"));
  changed[0] = changed[0] == '0' ? '1' : '0';
  CHECK(!pair_keys_ok(&r, v("token"), v("ota"), changed));
  CHECK(!pair_keys_ok(&r, v("token"), v("ota"), "short"));
  CHECK(sodium_is_zero(y, 32));                                              // the scalar is wiped
  // Each of: another code, another address (a forwarder), another identity key, another device: other keys.
  const char* codes[] = { "042918", code, code, code };
  const char* ats[] = { at, "198.51.100.7:8787", at, at };
  const char* hws[] = { hw, hw, hw, "A1B2C3D4E5F7" };
  for (int i = 0; i < 4; i++) {
    uint8_t otherId[32];
    memcpy(otherId, id, 32);
    if (i == 2) otherId[5] ^= 1;
    pair_run o;
    pair_unhex(v("yb"), y, 32);
    CHECK(pair_context(&o, dn, rn, hws[i], ats[i], otherId));
    CHECK(pair_answer(&o, codes[i], v("Ya"), y, Yb, tag));
    CHECK(strcmp(tag, v("device_tag")) != 0);
    CHECK(!pair_keys_ok(&o, v("token"), v("ota"), v("keys_tag")));
  }
  // A share that is not a point, or the identity: the run fails.
  pair_unhex(v("yb"), y, 32);
  CHECK(!pair_answer(&r, code, "0000000000000000000000000000000000000000000000000000000000000000", y, Yb, tag));
  pair_unhex(v("yb"), y, 32);
  CHECK(!pair_answer(&r, code, "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", y, Yb, tag));
  // A relay that guessed 111111: the only key it can make from the device's answer is its own scalar times the
  // device's share, and that key does not match the device's tag. It is the same key whatever code the relay tries
  // afterwards, so the answer settles that one guess and nothing else.
  {
    pair_run d;
    uint8_t rogueY[32], YbBin[32], K[32], isk[64], mk[64], t[64], dt[64];
    CHECK(pair_context(&d, dn, rn, hw, at, id));
    pair_unhex(v("yb"), y, 32);
    CHECK(pair_answer(&d, code, v("rogue_Ya"), y, Yb, tag));
    pair_unhex(v("rogue_y"), rogueY, 32);
    pair_unhex(Yb, YbBin, 32);
    CHECK(cpace_k(rogueY, YbBin, K));
    cpace_isk(d.sid, 32, K, d.Ya, PAIR_AD_RELAY, YbBin, PAIR_AD_DEVICE, isk);
    cpace_mac_key(d.sid, 32, isk, mk);
    cpace_part parts[2] = { { YbBin, 32 }, { PAIR_AD_DEVICE, 6 } };
    cpace_tag(mk, parts, 2, t);
    pair_unhex(tag, dt, 64);
    CHECK(memcmp(t, dt, 64) != 0);
  }

  // The identity check with the pinned key.
  uint8_t pub[32];
  memcpy(pub, id, 32);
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

  // The guard: three failed runs, then a wait that doubles, up to 64 times a minute.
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
