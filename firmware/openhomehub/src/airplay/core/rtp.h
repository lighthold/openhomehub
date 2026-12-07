// Audio packets (SPEC 4): realtime RTP over UDP (type 96), buffered length-prefixed packets over TCP (type 103),
// payload decryption, the SSRC/audioFormat format table, realtime control packets and retransmit requests.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <vector>

namespace ap {

enum class Codec : uint8_t { None, ALAC, AAC };

struct AudioFormat {
  int bit;          // index in the audio format table (SPEC 4.4)
  Codec codec;
  int rate;
  int bits;
  int channels;
  int framesPerPacket;   // 352 for ALAC (SPEC 4.3.4, QUESTIONS.md Q8 for buffered ALAC), 1024 for AAC-LC
};
const AudioFormat* format_from_bit(int bit);           // nullptr if we do not support it
const AudioFormat* format_from_mask(uint64_t mask);    // lowest supported bit of an audioFormat value
const AudioFormat* format_from_ssrc(uint32_t ssrc);    // top byte = bit index; nullptr for 0 (filler) or unknown

struct RtpHeader {
  bool marker = false;
  uint8_t payloadType = 0;
  uint32_t seq = 0;        // 16 bits (realtime) or 23 bits (buffered)
  uint32_t timestamp = 0;
  uint32_t ssrc = 0;
};

// Decrypts the payload of a packet whose 12-byte RTP header is at hdr and whose ciphertext || tag(16) ||
// nonce tail(8) follows (SPEC 4.1). AAD = header bytes 4..11. False on a bad tag or a too-short packet.
bool audio_decrypt(const uint8_t key[32], const uint8_t* hdr, const uint8_t* rest, size_t restLen, std::vector<uint8_t>& out);
// Encrypts (for tests and the loopback sender): appends ciphertext || tag || nonceTail to out.
void audio_encrypt(const uint8_t key[32], const uint8_t* hdr, const uint8_t* pt, size_t len, const uint8_t nonceTail[8],
                   std::vector<uint8_t>& out);

// Realtime data packet (UDP): parses the 12-byte header; payload starts at offset 12. False if too short.
bool rtp_parse(const uint8_t* p, size_t len, RtpHeader& h);
// Buffered packet: the 2-byte length is NOT included in p (p starts at the 0x80 word). Header at p[0..11].
bool buffered_parse(const uint8_t* p, size_t len, RtpHeader& h);
static const size_t kBufferedMinLen = 2 + 12 + 24;
static const size_t kBufferedMaxLen = 64 * 1024;

// Serial-number arithmetic (signed distance a - b).
inline int32_t seq16_diff(uint32_t a, uint32_t b) { return (int16_t)(uint16_t)(a - b); }
inline int32_t seq23_diff(uint32_t a, uint32_t b) {
  int32_t d = (int32_t)((a - b) & 0x7FFFFF);
  return d >= 0x400000 ? d - 0x800000 : d;
}
inline int32_t ts_diff(uint32_t a, uint32_t b) { return (int32_t)(a - b); }

// Realtime control packets (SPEC 4.2.2).
struct TimeAnnounce {
  uint32_t rtpNow;          // frame that should be at the output now
  uint64_t networkTimeNs;   // PTP time of rtpNow
  uint32_t rtpSent;         // frame of the packet being sent now
  uint64_t clockId;
};
bool parse_time_announce(const uint8_t* p, size_t len, TimeAnnounce& out);   // type 0xD7
// Retransmitted audio (0xD6): returns the inner packet (offset 4) or nullptr.
const uint8_t* retransmit_inner(const uint8_t* p, size_t len, size_t& innerLen);
// Retransmit request (0xD5) to the sender's control port.
void build_retransmit_request(uint16_t counter, uint16_t firstSeq, uint16_t count, uint8_t out[8]);

}  // namespace ap
