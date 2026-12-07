// Host tests only: FFmpeg's libavcodec (brew install ffmpeg) as the ALAC encoder of the test streams and the loopback
// test sender, and as a second decoder to cross-check ours (engine/alac_decoder.cpp) against. Never in the firmware
// or the host receiver.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace ap {

// libavcodec ALAC encoding of a whole stream, any bit depth (16 or 24) and 1 or 2 channels: `pcm` interleaved,
// sign-extended at that depth, `frames` per channel. Packets of `frameSize` samples (the last may be shorter); the
// 36-byte 'alac' atom libavcodec writes is returned in `cookie` (its last 24 bytes are the ALACSpecificConfig).
// Options: "min_prediction_order"/"max_prediction_order" pass through to the encoder. Empty on error.
std::vector<std::vector<uint8_t>> ff_alac_encode_stream(const int32_t* pcm, int frames, int channels, int bits,
                                                        int rate, int frameSize, std::vector<uint8_t>& cookie,
                                                        int minOrder = -1, int maxOrder = -1);

// libavcodec decode of one packet with a given cookie (24-byte ALACSpecificConfig): interleaved int32 out, at the
// stream's bit depth. -1 on error.
int ff_alac_decode_s32(const uint8_t* cookie24, const uint8_t* pkt, size_t len, std::vector<int32_t>& out,
                       int& channels);

// 16-bit stereo ALAC encoder: one packet per call. libavcodec's encoder works in 4096-sample frames and takes a
// shorter frame only as the last one of a stream, so each packet is encoded by a fresh encoder; the packet then
// carries its own sample count (the ALAC "has size" flag), which every decoder accepts.
class FfAlacEncoder {
 public:
  explicit FfAlacEncoder(int sampleRate) : rate_(sampleRate) {}
  // `frames` interleaved stereo frames -> one ALAC packet; empty on error.
  std::vector<uint8_t> encode(const int16_t* pcm, int frames);

 private:
  int rate_;
};

}  // namespace ap
