// Our own ALAC (Apple Lossless) decoder, written clean-room for the AirPlay receiver: no code from Apple's ALAC
// release (macosforge/alac), FFmpeg (alac.c, alacdsp.c) or any other ALAC implementation was read or copied.
//
// Written from public format descriptions:
//   - MultimediaWiki, "Apple Lossless Audio Coding" (https://wiki.multimedia.cx/index.php/Apple_Lossless_Audio_Coding):
//     frame header fields and widths, verbatim frames, the per-channel predictor header (prediction type, quantisation,
//     rice modifier, coefficient count, 16-bit coefficients), the stereo un-mix formula (interlacing shift/leftweight),
//     the end-of-frame tag 7, and the extradata field order.
//   - Wikipedia, "Apple Lossless Audio Codec": linear prediction with Golomb-Rice coded residuals; bit depths.
//   - docs/airplay2/SPEC.md 4.3.4: the 24-byte ALACSpecificConfig ("magic cookie") an AirPlay receiver builds from
//     the stream format (frameLength, compatibleVersion, bitDepth, pb, mb, kb, numChannels, maxRun, maxFrameBytes,
//     avgBitRate, sampleRate; big-endian).
// Those pages do not spell out every bit-level rule (the adaptive Golomb-Rice parameter rule, zero runs, the
// sign-sign coefficient adaptation); those parts are written from general knowledge of the format and checked
// black-box: FFmpeg's ALAC encoder produces the test streams and the decoded PCM must equal the encoder's input bit
// for bit (airplay_host/test/test_alac.cpp). One caveat for the record: a web search made while collecting the
// sources returned a summary that quoted two lines of FFmpeg's alac.c (the Rice parameter and history update); no
// FFmpeg or Apple source file was opened.
//
// Scope: what AirPlay senders send. 16-bit (also 20- and 24-bit) mono or stereo, any sample rate, up to 16384 samples
// per frame: verbatim ("escape") frames, adaptive Golomb-Rice residuals with zero runs, the adaptive FIR predictor
// (prediction type 0), mid/side un-mixing and the shifted-out low bits. Everything else (32-bit, more than two
// channels, other prediction types, coupling or program-config elements) is refused with AlacStatus::Unsupported.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace ap {

class AudioDecoder;

enum class AlacStatus : uint8_t {
  Ok,
  BadConfig,      // the cookie is malformed (zero frame length, zero kb, ...)
  Unsupported,    // valid ALAC outside our scope (32-bit, >2 channels, prediction type != 0, CCE/PCE elements)
  Truncated,      // the packet ended before the end-of-frame tag
  Corrupt,        // impossible values (more samples than the frame holds, a zero run past the end, ...)
  OutputTooSmall  // the caller's buffer is shorter than the frame
};
const char* alac_status_text(AlacStatus s);

// ALACSpecificConfig, the 24-byte "magic cookie" (SPEC 4.3.4).
struct AlacConfig {
  uint32_t frameLength = 0;
  uint8_t compatibleVersion = 0;
  uint8_t bitDepth = 0;
  uint8_t pb = 0, mb = 0, kb = 0;   // Rice history multiplier, initial history, Rice parameter limit
  uint8_t numChannels = 0;
  uint16_t maxRun = 0;
  uint32_t maxFrameBytes = 0, avgBitRate = 0, sampleRate = 0;
};
bool alac_parse_cookie(const uint8_t* c, size_t len, AlacConfig& out);   // false if len < 24

class AlacDecoder {
 public:
  AlacStatus init(const AlacConfig& cfg);
  // One ALAC frame (one AirPlay packet) -> `frames` samples per channel, interleaved, sign-extended at the stream's bit
  // depth. `channels` is what the frame carried (1 for a single-channel element, 2 for a pair); `out` must hold
  // maxFrames * that many values. Safe on any input: never reads outside [in, in + len).
  AlacStatus decode(const uint8_t* in, size_t len, int32_t* out, size_t maxFrames, uint32_t& frames, int& channels);
  const AlacConfig& config() const { return cfg_; }
  struct Bits;   // internal bit reader

 private:
  AlacStatus element(Bits& b, int nch, int32_t* const* dst, uint32_t& n);
  AlacConfig cfg_;
  std::vector<int32_t> ch_[2];      // per-channel residuals, then (in place) predicted samples
  std::vector<uint32_t> low_;       // shifted-out low bits, interleaved
};

// The receiver's decoder (Platform-independent): stereo int16 out, mono spread to both sides, 20/24-bit streams as
// their top 16 bits. nullptr if the format is out of scope.
AudioDecoder* make_alac_decoder(uint32_t frameLength, int bitDepth, int sampleRate);

}  // namespace ap
