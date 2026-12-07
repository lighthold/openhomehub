// The ALAC decoder configuration ("magic cookie") a receiver builds itself, because AirPlay senders never send it.
// Our own decoder (alac_decoder.h) reads it; the host tests also hand it to libavcodec for a cross-check.
#pragma once
#include <stdint.h>

namespace ap {

// SPEC 4.3.4: the 24-byte ALACSpecificConfig (big-endian) built from the stream format.
void alac_cookie(uint8_t out[24], uint32_t frameLength, uint8_t bitDepth, uint8_t channels, uint32_t sampleRate);

}  // namespace ap
