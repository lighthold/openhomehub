#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "rtp.h"
#include "crypto.h"
#include <string.h>

namespace ap {

static const AudioFormat kFormats[] = {
    {18, Codec::ALAC, 44100, 16, 2, 352},
    {19, Codec::ALAC, 44100, 24, 2, 352},
    {20, Codec::ALAC, 48000, 16, 2, 352},
    {21, Codec::ALAC, 48000, 24, 2, 352},
    {22, Codec::AAC, 44100, 16, 2, 1024},
    {23, Codec::AAC, 48000, 16, 2, 1024},
};

const AudioFormat* format_from_bit(int bit) {
  for (auto& f : kFormats) if (f.bit == bit) return &f;
  return nullptr;
}
const AudioFormat* format_from_mask(uint64_t mask) {
  for (int b = 0; b < 64; b++) if (mask >> b & 1) { const AudioFormat* f = format_from_bit(b); if (f) return f; }
  return nullptr;
}
const AudioFormat* format_from_ssrc(uint32_t ssrc) { return ssrc ? format_from_bit((int)(ssrc >> 24)) : nullptr; }

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t* p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

bool audio_decrypt(const uint8_t key[32], const uint8_t* hdr, const uint8_t* rest, size_t restLen, std::vector<uint8_t>& out) {
  if (restLen < 16 + 8) return false;   // filler packets may carry no audio
  size_t n = restLen - 24;
  uint8_t nonce[12] = {0};
  memcpy(nonce + 4, rest + restLen - 8, 8);
  out.resize(n);
  return aead_open(key, nonce, hdr + 4, 8, rest, n, rest + n, out.data());
}

void audio_encrypt(const uint8_t key[32], const uint8_t* hdr, const uint8_t* pt, size_t len, const uint8_t nonceTail[8],
                   std::vector<uint8_t>& out) {
  uint8_t nonce[12] = {0};
  memcpy(nonce + 4, nonceTail, 8);
  size_t at = out.size();
  out.resize(at + len + 16 + 8);
  aead_seal(key, nonce, hdr + 4, 8, pt, len, &out[at]);
  memcpy(&out[at + len + 16], nonceTail, 8);
}

bool rtp_parse(const uint8_t* p, size_t len, RtpHeader& h) {
  if (len < 12 + 16 + 8 + 1) return false;   // SPEC 4.2.1: smaller packets are invalid
  if ((p[0] & 0xC0) != 0x80) return false;
  h.marker = p[1] & 0x80;
  h.payloadType = p[1] & 0x7F;
  h.seq = (uint32_t)p[2] << 8 | p[3];
  h.timestamp = be32(p + 4);
  h.ssrc = be32(p + 8);
  return true;
}

bool buffered_parse(const uint8_t* p, size_t len, RtpHeader& h) {
  if (len < 12 + 24) return false;
  h.marker = false;
  h.payloadType = 0;
  h.seq = be32(p) & 0x7FFFFF;
  h.timestamp = be32(p + 4);
  h.ssrc = be32(p + 8);
  return true;
}

bool parse_time_announce(const uint8_t* p, size_t len, TimeAnnounce& out) {
  if (len < 28 || (p[1] & 0x7F) != 0x57) return false;   // 0xD7 with the marker bit
  out.rtpNow = be32(p + 4);
  out.networkTimeNs = be64(p + 8);
  out.rtpSent = be32(p + 16);
  out.clockId = be64(p + 20);
  return true;
}

const uint8_t* retransmit_inner(const uint8_t* p, size_t len, size_t& innerLen) {
  if (len < 4 + 12 || (p[1] & 0x7F) != 0x56) return nullptr;   // 0xD6
  innerLen = len - 4;
  return p + 4;
}

void build_retransmit_request(uint16_t counter, uint16_t firstSeq, uint16_t count, uint8_t out[8]) {
  out[0] = 0x80; out[1] = 0xD5;
  out[2] = counter >> 8; out[3] = counter & 0xFF;
  out[4] = firstSeq >> 8; out[5] = firstSeq & 0xFF;
  out[6] = count >> 8; out[7] = count & 0xFF;
}

}  // namespace ap
#endif
