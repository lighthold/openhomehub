// The bots' wake-word models on the device: kept in the "model" flash partition, loaded into the engine at boot
// (wake_tflm.cpp), and changed while the device runs when the relay sends another list (relay/src/bots.ts).
//
// Partition layout (relay/src/wakeword.ts storeImage writes the same for the first flash; little endian):
//   0x0000, 0x1000  two copies of the directory, the valid one with the higher seq counts (a write that loses power
//                   leaves the other one): magic "DOWW", version 1, seq, slot size, entry count, CRC-32 of the entries,
//                   then one 160-byte entry per slot: used, cutoff (0..255), window, size, arena, id (16 hex digits),
//                   bot (OpenCode agent id), SHA-256 of the model
//   0x2000 + slot * 96 KB   the models
// A partition without a valid directory (the esp-sr srmodels.bin of older firmware) is an empty store: the relay then
// sends the default bot's model like any other.
//
// What the relay sends is checked before it is stored: the size, the SHA-256 (whose first 16 hex digits are the id),
// the ed25519 signature over openhomehub-wake-v1\nid=..\nbot=..\nsize=..\nsha256=..\ncutoff=..\nwindow=..\narena=..\n
// with the relay's wake key (WAKE_PUBKEY in ota_pubkey.h, built by build.sh, or the relay's identity key pinned at
// pairing: trust.h), and the model must load. A stored model
// is checked against its SHA-256 again at every boot.
#include "config.h"
#if !WAKE_ESPSR
#include "wake_store.h"
#include "wake_engine.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <sodium.h>
#include <vector>
#include "esp_heap_caps.h"
#include "trust.h"
#include "relay_client.h"

namespace {
constexpr uint32_t kMagic = 0x57574F44;          // "DOWW"
constexpr uint32_t kSlotSize = 0x18000;          // 96 KB; relay/src/wakeword.ts WAKE_MAX
constexpr uint32_t kSlotsAt = 0x2000;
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

struct Want { String id, bot, sha, sig; uint32_t size, arena; uint8_t cutoff, window; };

const esp_partition_t* part = nullptr;
Dir dir;
int dirCopy = 0;                                 // the sector the current directory came from
int slots = 0;                                   // how many model slots the partition holds
bool loaded[kEntries] = {false};                 // the engine runs this slot's model
void (*wakeCb)() = nullptr;
volatile int lastSlot = -1;
std::vector<Want> wants;
bool pending = false;
std::vector<std::pair<String, String>> failed;   // the last sync's failures (id, why)

uint32_t dir_crc(const Dir& d) { return esp_rom_crc32_le(0, (const uint8_t*)d.e, sizeof d.e); }
bool dir_valid(const Dir& d) { return d.magic == kMagic && d.version == 1 && d.slotSize == kSlotSize && d.count == kEntries && d.crc == dir_crc(d); }

void hex(const uint8_t* b, size_t n, char* out) { for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", b[i]); }

bool dir_write(void (*lock)(bool)) {
  dir.seq++; dir.magic = kMagic; dir.version = 1; dir.slotSize = kSlotSize; dir.count = kEntries; dir.crc = dir_crc(dir);
  int to = dirCopy ^ 1;                          // the other copy: the current one stays valid until this one is
  if (lock) lock(true);
  bool ok = esp_partition_erase_range(part, to * kSector, kSector) == ESP_OK && esp_partition_write(part, to * kSector, &dir, sizeof dir) == ESP_OK;
  if (lock) lock(false);
  if (ok) dirCopy = to;
  return ok;
}

// Reads a slot into PSRAM and checks it against the entry's SHA-256. The caller owns the buffer.
uint8_t* read_slot(int s) {
  const Entry& en = dir.e[s];
  if (!en.used || !en.size || en.size > kSlotSize) return nullptr;
  uint8_t* buf = (uint8_t*)heap_caps_malloc(en.size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) return nullptr;
  uint8_t sha[32];
  if (esp_partition_read(part, kSlotsAt + s * kSlotSize, buf, en.size) != ESP_OK || crypto_hash_sha256(sha, buf, en.size) != 0 || memcmp(sha, en.sha, 32)) {
    heap_caps_free(buf); return nullptr;
  }
  return buf;
}

void engine_fired(int slot) { lastSlot = slot; if (wakeCb) wakeCb(); }

int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
bool unhex(const String& s, uint8_t* out, size_t n) {
  if (s.length() != 2 * n) return false;
  for (size_t i = 0; i < n; i++) { int h = hexval(s[2 * i]), l = hexval(s[2 * i + 1]); if (h < 0 || l < 0) return false; out[i] = (uint8_t)(h << 4 | l); }
  return true;
}

// Downloads one model into PSRAM and checks it. nullptr on failure (why in err).
uint8_t* fetch(const Want& w, const String& base, const String& token, const char*& err) {
  if (!w.size || w.size > kSlotSize) { err = "too_large"; return nullptr; }
  String url = base + "/ww/bin?id=" + w.id;
  WiFiClientSecure tls; WiFiClient plain;
  bool secure = url.startsWith("https://");
#if RELAY_TLS_VERIFY
  { size_t n; const uint8_t* ca = relay_ca_bundle(n); tls.setCACertBundle(ca, n); }
#else
  tls.setInsecure();
#endif
  HTTPClient http; http.setTimeout(15000);
  if (!http.begin(secure ? (WiFiClient&)tls : plain, url)) { err = "http"; return nullptr; }
  http.addHeader("Authorization", "Bearer " + token);
  const char* hdr[] = { "x-ww-sig" }; http.collectHeaders(hdr, 1);
  int code = http.GET();
  if (code != 200) { http.end(); err = code == 404 ? "not_found" : "http"; return nullptr; }
  String sig = http.header("x-ww-sig");
  uint8_t* buf = (uint8_t*)heap_caps_malloc(w.size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf) { http.end(); err = "no_memory"; return nullptr; }
  WiFiClient* s = http.getStreamPtr();
  size_t got = 0; uint32_t last = millis();
  while (got < w.size && millis() - last < 15000) {
    size_t n = s->available();
    if (!n) { if (!http.connected()) break; delay(2); continue; }
    got += s->readBytes(buf + got, min(n, (size_t)(w.size - got)));
    last = millis();
  }
  http.end();
  uint8_t sha[32], want[32], sg[64];
  char shaHex[65];
  if (got != w.size) err = "short";
  else if (crypto_hash_sha256(sha, buf, w.size) != 0 || !unhex(w.sha, want, 32) || memcmp(sha, want, 32)) err = "bad_sha";
  else if ((hex(sha, 32, shaHex), strncmp(shaHex, w.id.c_str(), 16))) err = "bad_id";
  else if (sig != w.sig || !unhex(sig, sg, 64) || !trust_wake_key()) err = "bad_sig";
  else {
    // A model signed by a relay from before the rename (first line desk-orb-wake-v1) is taken too.
    for (const char* first : {"openhomehub-wake-v1", "desk-orb-wake-v1"}) {
      char m[400];
      int n = snprintf(m, sizeof m, "%s\nid=%s\nbot=%s\nsize=%lu\nsha256=%s\ncutoff=%u\nwindow=%u\narena=%lu\n", first, w.id.c_str(), w.bot.c_str(),
                       (unsigned long)w.size, shaHex, w.cutoff, w.window, (unsigned long)w.arena);
      if (n > 0 && n < (int)sizeof m && crypto_sign_verify_detached(sg, (const unsigned char*)m, n, trust_wake_key()) == 0) return buf;
    }
    err = "bad_sig";
  }
  heap_caps_free(buf);
  return nullptr;
}
}  // namespace

bool wake_store_begin(void (*onWake)()) {
  wakeCb = onWake;
  part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model");
  if (!part) { Serial.println("[wake] no model partition"); return false; }
  slots = min((int)((part->size - kSlotsAt) / kSlotSize), kEntries);
  if (!wake_engine_begin(engine_fired)) { Serial.println("[wake] engine start failed"); return false; }
  Dir a, b;
  bool va = esp_partition_read(part, 0, &a, sizeof a) == ESP_OK && dir_valid(a);
  bool vb = esp_partition_read(part, kSector, &b, sizeof b) == ESP_OK && dir_valid(b);
  if (va && (!vb || a.seq >= b.seq)) { dir = a; dirCopy = 0; }
  else if (vb) { dir = b; dirCopy = 1; }
  else { memset(&dir, 0, sizeof dir); dirCopy = 1; Serial.println("[wake] empty model store (the relay sends the models)"); }
  for (int s = 0; s < slots; s++) {
    if (!dir.e[s].used) continue;
    uint8_t* buf = read_slot(s);
    const char* err = buf ? wake_engine_add(s, buf, dir.e[s].size, dir.e[s].cutoff, dir.e[s].window, dir.e[s].arena) : "bad_sha";
    loaded[s] = !err;
    Serial.printf("[wake] slot %d (%s): %s\n", s, dir.e[s].bot, err ? err : "loaded");
  }
  Serial.printf("[wake] %d of %d slots in use, partition %u KB\n", wake_engine_count(), slots, (unsigned)(part->size / 1024));
  return true;
}

const char* wake_store_last_bot() { int s = lastSlot; return s >= 0 && s < kEntries && dir.e[s].used ? dir.e[s].bot : ""; }

void wake_store_want(JsonArrayConst models) {
  wants.clear();
  for (JsonObjectConst m : models) {
    Want w{ String(m["id"] | ""), String(m["bot"] | ""), String(m["sha256"] | ""), String(m["sig"] | ""), m["size"] | 0u, m["arena"] | 0u,
            (uint8_t)(m["cutoff"] | 247), (uint8_t)(m["window"] | 5) };
    if (w.id.length() == 16 && w.bot.length() && w.bot.length() < sizeof(Entry::bot)) wants.push_back(w);
  }
  pending = part != nullptr;
}
bool wake_store_pending() { return pending; }

void wake_store_sync(const String& relayWsUrl, const String& token, void (*flashLock)(bool)) {
  pending = false; failed.clear();
  if (!part) return;
  auto wanted = [](const char* id) { for (auto& w : wants) if (w.id == id) return true; return false; };
  // 1. Drop what the relay no longer lists (a deleted bot, a renamed one's old model): at once, before downloading.
  bool changed = false;
  for (int s = 0; s < slots; s++) {
    if (!dir.e[s].used || wanted(dir.e[s].id)) continue;
    wake_engine_remove(s); loaded[s] = false;
    Serial.printf("[wake] slot %d (%s) dropped\n", s, dir.e[s].bot);
    memset(&dir.e[s], 0, sizeof(Entry)); changed = true;
  }
  if (changed && !dir_write(flashLock)) Serial.println("[wake] ERR directory write");
  // 2. Fetch what is missing.
  String base = relay_http_base(relayWsUrl);
  for (auto& w : wants) {
    bool have = false;
    for (int s = 0; s < slots; s++) if (dir.e[s].used && w.id == dir.e[s].id) have = true;
    if (have) continue;
    int s = -1;
    for (int i = 0; i < slots && s < 0; i++) if (!dir.e[i].used) s = i;
    if (s < 0) { failed.push_back({ w.id, "no_slot" }); continue; }
    const char* err = nullptr;
    uint8_t* buf = fetch(w, base, token, err);
    if (!buf) { Serial.printf("[wake] %s (%s): %s\n", w.id.c_str(), w.bot.c_str(), err); failed.push_back({ w.id, err }); continue; }
    // Written to flash first: the engine takes the buffer.
    flashLock(true);
    bool ok = esp_partition_erase_range(part, kSlotsAt + s * kSlotSize, kSlotSize) == ESP_OK && esp_partition_write(part, kSlotsAt + s * kSlotSize, buf, w.size) == ESP_OK;
    flashLock(false);
    if (!ok) { heap_caps_free(buf); failed.push_back({ w.id, "flash" }); continue; }
    Entry& en = dir.e[s];
    memset(&en, 0, sizeof en);
    en.used = 1; en.cutoff = w.cutoff; en.window = w.window; en.size = w.size; en.arena = w.arena;
    strlcpy(en.id, w.id.c_str(), sizeof en.id); strlcpy(en.bot, w.bot.c_str(), sizeof en.bot);
    unhex(w.sha, en.sha, 32);
    err = wake_engine_add(s, buf, w.size, w.cutoff, w.window, w.arena);
    if (err) { memset(&en, 0, sizeof en); failed.push_back({ w.id, err }); Serial.printf("[wake] %s (%s): %s\n", w.id.c_str(), w.bot.c_str(), err); continue; }
    loaded[s] = true;
    if (!dir_write(flashLock)) { wake_engine_remove(s); loaded[s] = false; memset(&en, 0, sizeof en); failed.push_back({ w.id, "flash" }); continue; }
    Serial.printf("[wake] slot %d: %s (%s) stored and loaded\n", s, w.id.c_str(), w.bot.c_str());
  }
}

static void loaded_ids(JsonArray a) { for (int s = 0; s < slots; s++) if (dir.e[s].used && loaded[s]) a.add(dir.e[s].id); }
void wake_store_hello(JsonObject ww) { ww["slots"] = slots; loaded_ids(ww["loaded"].to<JsonArray>()); }
void wake_store_result(JsonDocument& d) {
  d["t"] = "ww"; d["slots"] = slots;
  loaded_ids(d["loaded"].to<JsonArray>());
  JsonArray f = d["failed"].to<JsonArray>();
  for (auto& x : failed) { JsonObject o = f.add<JsonObject>(); o["id"] = x.first; o["err"] = x.second; }
}
void wake_store_pause()  { wake_engine_set_enabled(false); }
void wake_store_resume() { wake_engine_set_enabled(true); }

void wake_store_debug(const String& c) {
  if (c == "WAKE?") {
    for (int s = 0; s < slots; s++) if (dir.e[s].used) Serial.printf("[wake] slot %d %s %s %s\n", s, dir.e[s].id, dir.e[s].bot, loaded[s] ? "loaded" : "not loaded");
    wake_engine_print_stats();
  } else if (c == "WAKETEST ON") wake_engine_test_mode(true);
  else if (c == "WAKETEST OFF") wake_engine_test_mode(false);
  else if (c.startsWith("CUTOFF ")) {                // CUTOFF <slot> <0..1>, until the next boot
    int sp = c.indexOf(' ', 7);
    if (sp > 0) wake_engine_set_cutoff(c.substring(7, sp).toInt(), (uint8_t)constrain(lroundf(c.substring(sp + 1).toFloat() * 255), 0, 255));
  } else if (c.startsWith("ECHOGUARD ")) {           // ECHOGUARD <hold ms> <percent>, until the next boot
    int sp = c.indexOf(' ', 10);
    if (sp > 0) wake_engine_set_echo_guard((uint32_t)max(0L, c.substring(10, sp).toInt()), (int)c.substring(sp + 1).toInt());
    wake_engine_print_stats();
  }
}
#endif
